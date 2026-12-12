#include <array>
#include <cstdio>
#include <cstring>
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "radio_player.h"

namespace radio {
namespace {
std::string CachePath(int channel) { return "/data/podcast-" + std::to_string(channel) + ".json"; }
bool ReadText(cJSON* item, const char* key, std::string& value, size_t limit) {
    auto* p = cJSON_GetObjectItemCaseSensitive(item, key);
    if (!cJSON_IsString(p) || !p->valuestring)
        return false;
    value = p->valuestring;
    return value.size() <= limit;
}
}  // namespace
bool RadioPlayer::ReadCatalog(int channel, int offset, std::vector<podcast::Episode>& out,
                              bool& more) {
    auto path = CachePath(channel);
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    if (size <= 0 || size > 64 * 1024) {
        fclose(f);
        return false;
    }
    std::string bytes(size, '\0');
    bool ok = fread(bytes.data(), 1, size, f) == size;
    fclose(f);
    if (!ok)
        return false;
    auto* root = cJSON_Parse(bytes.c_str());
    if (!root)
        return false;
    auto* page = cJSON_GetObjectItemCaseSensitive(root, "offset");
    auto* array = cJSON_GetObjectItemCaseSensitive(root, "episodes");
    ok = cJSON_IsNumber(page) && page->valueint == offset && cJSON_IsArray(array) &&
         cJSON_GetArraySize(array) > 0 && cJSON_GetArraySize(array) <= podcast::page_size;
    if (ok) {
        cJSON* row;
        cJSON_ArrayForEach (row, array) {
            podcast::Episode e;
            if (!ReadText(row, "title", e.title, 768) || !ReadText(row, "url", e.url, 1535) ||
                !ReadText(row, "date", e.date, 80) || e.title.empty() || !podcast::Http(e.url)) {
                ok = false;
                break;
            }
            out.push_back(std::move(e));
        }
        more = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "more"));
    }
    cJSON_Delete(root);
    if (!ok)
        out.clear();
    return ok;
}
void RadioPlayer::SaveCatalog(int channel, int offset, const std::vector<podcast::Episode>& entries,
                              bool more) {
    auto* root = cJSON_CreateObject();
    if (!root)
        return;
    cJSON_AddNumberToObject(root, "offset", offset);
    cJSON_AddBoolToObject(root, "more", more);
    auto* array = cJSON_AddArrayToObject(root, "episodes");
    for (const auto& e : entries) {
        auto* row = cJSON_CreateObject();
        cJSON_AddStringToObject(row, "title", e.title.c_str());
        cJSON_AddStringToObject(row, "url", e.url.c_str());
        cJSON_AddStringToObject(row, "date", e.date.c_str());
        cJSON_AddItemToArray(array, row);
    }
    char* json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json)
        return;
    auto path = CachePath(channel), temp = path + ".tmp";
    FILE* f = fopen(temp.c_str(), "wb");
    if (f) {
        char stream_buffer[512];
        setvbuf(f, stream_buffer, _IOFBF, sizeof(stream_buffer));
        const size_t size = strlen(json);
        bool ok = true;
        for (size_t i = 0; i < size; i += 512) {
            size_t n = std::min<size_t>(512, size - i);
            if (fwrite(json + i, 1, n, f) != n) {
                ok = false;
                break;
            }
        }
        if (fclose(f) != 0)
            ok = false;
        if (ok)
            rename(temp.c_str(), path.c_str());
        remove(temp.c_str());
    }
    cJSON_free(json);
}
void RadioPlayer::FetchCatalog(uint32_t request) {
    Trace(10);
    int channel, offset;
    {
        std::lock_guard<std::mutex> lock(catalog_mutex_);
        channel = channel_index_;
        offset = page_offset_;
    }
    podcast::Parser parser(offset);
    const auto& source = podcast::channels[channel];
    std::string url = source.feed_url
                          ? source.feed_url
                          : std::string("https://feed.firstory.me/rss/user/") + source.id;
    esp_http_client_config_t config{};
    config.url = url.c_str();
    config.addr_type = HTTP_ADDR_TYPE_INET;
    config.timeout_ms = 10000;
    config.buffer_size = 4096;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    Trace(11);
    auto client = esp_http_client_init(&config);
    bool ok = false;
    if (client) {
        esp_http_client_set_header(client, "Accept-Encoding", "identity");
        esp_http_client_set_header(client, "User-Agent", "OneS-Podcast/4.0");
        esp_http_client_set_header(client, "Accept", "application/rss+xml,application/xml,*/*");
        for (int redirects = 0; redirects < 5 && running_ && catalog_request_ == request;
             ++redirects) {
            Trace(12);
            if (esp_http_client_open(client, 0) != ESP_OK)
                break;
            Trace(13);
            esp_http_client_fetch_headers(client);
            int status = esp_http_client_get_status_code(client);
            if (status == 301 || status == 302 || status == 307 || status == 308) {
                auto result = esp_http_client_set_redirection(client);
                esp_http_client_close(client);
                if (result == ESP_OK)
                    continue;
                break;
            }
            if (status == 200) {
                std::vector<char> chunk(2048);
                Trace(14);
                size_t total = 0;
                auto start = esp_timer_get_time();
                while (running_ && catalog_request_ == request && total < 16 * 1024 * 1024 &&
                       esp_timer_get_time() - start < 90000000 && !parser.done()) {
                    int n = esp_http_client_read(client, chunk.data(), chunk.size());
                    if (n <= 0)
                        break;
                    total += n;
                    parser.Feed(chunk.data(), n);
                    Trace(15);
                }
                ok = !parser.failed && (parser.more || parser.closed) && !parser.episodes.empty();
            }
            esp_http_client_close(client);
            break;
        }
        esp_http_client_cleanup(client);
    }
    if (!running_ || catalog_request_ != request)
        return;
    bool cached = false, more = parser.more;
    std::vector<podcast::Episode> entries = std::move(parser.episodes);
    Trace(16);
    if (ok)
        SaveCatalog(channel, offset, entries, more);
    else {
        entries.clear();
        cached = ReadCatalog(channel, offset, entries, more);
    }
    std::lock_guard<std::mutex> lock(catalog_mutex_);
    if (!running_ || catalog_request_ != request)
        return;
    episodes_ = std::move(entries);
    station_index_ = 0;
    catalog_more_ = more;
    catalog_error_ = !ok;
    catalog_cached_ = cached;
    catalog_busy_ = false;
    Trace(17);
}
}  // namespace radio
