#include "desktop_inbox.h"
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "cJSON.h"
#include "desktop_pixel_ui.h"
#include "desktop_runtime.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "mbedtls/base64.h"
#include "pocket_ui.h"
#include "settings.h"
#if __has_include("inbox_config.private.h")
#include "inbox_config.private.h"
#define DESKTOP_INBOX_ENABLED 1
#endif

namespace {
constexpr size_t kMaxBody = 18000;
#ifdef DESKTOP_INBOX_ENABLED
std::string DiscoverInbox() {
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0)
        return {};
    int broadcast = 1;
    timeval timeout = {0, 600000};
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast));
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    char nonce[17];
    snprintf(nonce, sizeof(nonce), "%08lx%08lx", static_cast<unsigned long>(esp_random()),
             static_cast<unsigned long>(esp_random()));
    std::string query = std::string("ONES_INBOX_DISCOVER_V1 ") + nonce;
    std::string expected = std::string("ONES_INBOX_HERE_V1 ") + nonce;
    sockaddr_in dest = {};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(8943);
    dest.sin_addr.s_addr = INADDR_BROADCAST;
    std::string url;
    if (sendto(sock, query.data(), query.size(), 0, reinterpret_cast<sockaddr*>(&dest),
               sizeof(dest)) >= 0) {
        int64_t deadline = esp_timer_get_time() + 600000;
        for (int i = 0; i < 16 && esp_timer_get_time() < deadline; ++i) {
            char data[80];
            sockaddr_in peer = {};
            socklen_t size = sizeof(peer);
            int n =
                recvfrom(sock, data, sizeof(data), 0, reinterpret_cast<sockaddr*>(&peer), &size);
            if (n < 0)
                break;
            if (peer.sin_port != htons(8943) || n != static_cast<int>(expected.size()) ||
                memcmp(data, expected.data(), expected.size()) != 0)
                continue;
            char ip[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip))) {
                // UDP supplies an address only. TLS still authenticates the pinned server.
                url = std::string("https://") + ip + ":8942/device/sync";
                ESP_LOGI("OneSInbox", "Discovered inbox at %s", ip);
            }
            break;
        }
    }
    close(sock);
    return url;
}
#endif
bool Save(const std::string& json) {
    FILE* f = fopen("/data/inbox.tmp", "wb");
    if (!f)
        return false;
    bool ok = fwrite(json.data(), 1, json.size(), f) == json.size();
    if (fflush(f) != 0)
        ok = false;
    if (fclose(f) != 0)
        ok = false;
    if (!ok) {
        unlink("/data/inbox.tmp");
        return false;
    }
    // Keep the previous committed file until the replacement is committed.
    unlink("/data/inbox.old");
    rename("/data/inbox.json", "/data/inbox.old");
    if (rename("/data/inbox.tmp", "/data/inbox.json") != 0) {
        rename("/data/inbox.old", "/data/inbox.json");
        return false;
    }
    return true;
}
std::string Load(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return {};
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    if (size <= 0 || size > kMaxBody) {
        fclose(f);
        return {};
    }
    std::string data(size, '\0');
    bool ok = fread(data.data(), 1, size, f) == static_cast<size_t>(size);
    fclose(f);
    return ok ? data : std::string{};
}
}  // namespace

bool DesktopInbox::Accept(const std::string& json, bool persist) {
    auto root = cJSON_Parse(json.c_str());
    if (!root)
        return false;
    auto item = cJSON_GetObjectItemCaseSensitive(root, "message");
    if (cJSON_IsNull(item)) {
        cJSON_Delete(root);
        return true;
    }
    auto id = cJSON_GetObjectItemCaseSensitive(item, "id");
    auto emotion = cJSON_GetObjectItemCaseSensitive(item, "emotion");
    auto pages = cJSON_GetObjectItemCaseSensitive(item, "pages");
    int count = cJSON_GetArraySize(pages);
    bool valid = cJSON_IsNumber(id) && std::isfinite(id->valuedouble) && id->valuedouble >= 1 &&
                 id->valuedouble <= INT32_MAX && id->valuedouble == floor(id->valuedouble) &&
                 cJSON_IsString(emotion) && cJSON_IsArray(pages) && count >= 1 && count <= 8;
    if (valid) {
        std::string e = emotion->valuestring;
        valid = e == "neutral" || e == "happy" || e == "thinking" || e == "sad";
    }
    std::vector<Page> decoded;
    if (valid) {
        decoded.resize(count);
        for (int i = 0; i < count; ++i) {
            auto p = cJSON_GetArrayItem(pages, i);
            size_t written = 0;
            if (!cJSON_IsString(p) || strlen(p->valuestring) != 1872 ||
                mbedtls_base64_decode(decoded[i].data(), kPageBytes, &written,
                                      reinterpret_cast<const unsigned char*>(p->valuestring),
                                      1872) != 0 ||
                written != kPageBytes) {
                valid = false;
                break;
            }
        }
    }
    if (valid && id->valueint > message_id.load() && (!persist || desktop_page.load() != 5)) {
        // Acknowledge only after the complete, validated message is durable.
        if (persist && !Save(json))
            valid = false;
        if (valid) {
            std::lock_guard<std::mutex> lock(mutex_);
            pages_ = std::move(decoded);
            emotion_ = emotion->valuestring;
            page_ = 0;
            message_id = id->valueint;
            page_count = count;
            Settings saved("desk_inbox", false);
            unread = saved.GetInt("read_id", 0) < id->valueint;
            announce = unread.load();
            // Only a newly received message rings; loading the saved inbox does not.
            if (persist && unread.load())
                tone_pending = true;
            DesktopRuntime::instance->dirty = true;
        }
    }
    cJSON_Delete(root);
    return valid;
}

void DesktopInbox::Open() {
    std::lock_guard<std::mutex> lock(mutex_);
    page_ = 0;
    unread = false;
    announce = false;
}
void DesktopInbox::Turn(int delta) {
    std::lock_guard<std::mutex> lock(mutex_);
    page_ = std::clamp(page_ + delta, 0, std::max(0, static_cast<int>(pages_.size()) - 1));
}
std::string DesktopInbox::Emotion() {
    std::lock_guard<std::mutex> lock(mutex_);
    return emotion_;
}

void DesktopInbox::Draw(radio::Display& lcd) {
    std::lock_guard<std::mutex> lock(mutex_);
    pixel_ui::InboxFrame(lcd, pages_.empty() ? 0 : page_ + 1, static_cast<int>(pages_.size()));
    pocket_ui::Top(
        lcd, "Dot 来信",
        std::to_string(pages_.empty() ? 0 : page_ + 1) + "/" + std::to_string(pages_.size()));
    pocket_ui::Foot(lcd, "C/D 翻页", true);
    if (!pages_.empty()) {
        const auto& p = pages_[page_];
        for (int y = 0; y < 78; ++y)
            for (int x = 0; x < 144; ++x)
                if (p[y * 18 + x / 8] & (0x80 >> (x % 8)))
                    lcd.DrawPixel(8 + x, 25 + y, pixel_ui::kNavy);
    }
}

void DesktopInbox::Run() {
#ifdef DESKTOP_INBOX_ENABLED
    if (!Accept(Load("/data/inbox.json"), false))
        Accept(Load("/data/inbox.old"), false);
    int saved_read = 0;
    std::string inbox_url = kInboxUrl;
    int failed_attempts = 3;
    {
        Settings saved("desk_inbox", false);
        saved_read = saved.GetInt("read_id", 0);
    }
    for (;;) {
        int id = message_id.load();
        bool read = id > 0 && !unread.load();
        if (read && saved_read < id) {
            Settings saved("desk_inbox", true);
            saved.SetInt("read_id", id);
            saved_read = id;
        }
        if (desktop_network.load() && time(nullptr) > 1700000000 &&
            heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) > 20000) {
            if (failed_attempts >= 3) {
                auto discovered = DiscoverInbox();
                if (!discovered.empty())
                    inbox_url = std::move(discovered);
                failed_attempts = 0;
            }
            // Keep the displayed message stable until the reader closes it.
            bool acknowledge_read = read && desktop_page.load() != 5;
            char body[80];
            snprintf(body, sizeof(body), "{\"received_id\":%d,\"read\":%s}", id,
                     acknowledge_read ? "true" : "false");
            struct Response {
                std::string body;
                bool overflow = false;
            } response;
            esp_http_client_config_t cfg = {};
            cfg.url = inbox_url.c_str();
            cfg.cert_pem = kInboxCertificate;
            cfg.common_name = kInboxServerName;
            cfg.timeout_ms = 4000;
            cfg.method = HTTP_METHOD_POST;
            cfg.disable_auto_redirect = true;
            cfg.buffer_size = 1024;
            cfg.user_data = &response;
            cfg.event_handler = [](esp_http_client_event_t* e) -> esp_err_t {
                if (e->event_id == HTTP_EVENT_ON_DATA && e->data_len > 0) {
                    auto r = static_cast<Response*>(e->user_data);
                    if (r->body.size() + e->data_len > kMaxBody) {
                        r->overflow = true;
                        return ESP_FAIL;
                    }
                    r->body.append(static_cast<const char*>(e->data), e->data_len);
                }
                return ESP_OK;
            };
            auto client = esp_http_client_init(&cfg);
            bool ok = false;
            if (client) {
                esp_http_client_set_header(client, "Content-Type", "application/json");
                std::string authorization = std::string("Bearer ") + kInboxToken;
                esp_http_client_set_header(client, "Authorization", authorization.c_str());
                esp_http_client_set_post_field(client, body, strlen(body));
                auto err = esp_http_client_perform(client);
                ok = err == ESP_OK && esp_http_client_get_status_code(client) == 200 &&
                     !response.overflow;
                esp_http_client_cleanup(client);
                if (ok)
                    ok = Accept(response.body, true);
            }
            if (!ok) {
                ++errors;
                ++failed_attempts;
            } else {
                failed_attempts = 0;
            }
            if (online.exchange(ok) != ok)
                DesktopRuntime::instance->dirty = true;
        } else {
            online = false;
            failed_attempts = 3;
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
#else
    vTaskDelete(nullptr);
#endif
}
