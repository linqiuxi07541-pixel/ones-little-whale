#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "pet_game.h"
#include "pet_words.h"
#include "pocket_extra53.h"
#include "pocket_ui.h"
#include "pocket_vocab54.h"
#include "pocket_words.h"

namespace vocab_bank {
constexpr size_t kUploadLimit = 256 * 1024;
static_assert(std::size(pocket_vocab54::items) <= pet_game::kWordCapacity);

// The six fields normally point directly to flash. Only edited rows own a
// compact NUL-separated character buffer. Moving the row keeps pointers valid.
struct Text {
    const char* data = "";
    Text() = default;
    Text(const char* s) : data(s ? s : "") {}
    const char* c_str() const { return data; }
    bool empty() const { return !*data; }
    operator std::string() const { return data; }
    bool operator==(Text other) const { return strcmp(data, other.data) == 0; }
    bool operator!=(Text other) const { return !(*this == other); }
};
struct FreeText {
    void operator()(char* p) const { heap_caps_free(p); }
};
struct Word {
    uint32_t id = 0;
    Text en, zh, topic, ex, eg, tr;
    uint8_t mask = 8;
    uint8_t custom_fields = 0;
    int16_t memory = -1;
    std::unique_ptr<char[], FreeText> owned;
};
struct GroupStats {
    int total = 0, seen = 0, passed = 0;
};
using Stats = std::array<GroupStats, 5>;
inline bool InGroup(const Word& w, int group) {
    return group == 0 || (w.mask & (1u << (group - 1)));
}
inline uint32_t Id(const char* en, const char* zh) {
    // Exactly the legacy FNV-1a of "en|zh", without a temporary string.
    uint32_t h = 2166136261u;
    for (const char* p : {en, "|", zh})
        while (*p)
            h = (h ^ static_cast<uint8_t>(*p++)) * 16777619u;
    return h ? h : 1;
}
inline const pocket_vocab54::Entry* Lookup(const char* en) {
    const auto& all = pocket_vocab54::items;
    auto it = std::lower_bound(std::begin(all), std::end(all), en,
                               [](const auto& w, const char* s) { return strcmp(w.en, s) < 0; });
    return it != std::end(all) && !strcmp(it->en, en) ? it : nullptr;
}
inline Word LibraryWord(const char* en, const char* zh, const char* topic = "") {
    Word w;
    w.id = Id(en, zh);
    w.en = en;
    w.zh = zh;
    w.topic = topic;
    auto* row = Lookup(en);
    if (!row || strcmp(row->zh, zh))
        return w;
    w.mask = row->mask ? row->mask : 8;
    w.en = row->en;
    w.zh = row->zh;
    w.ex = row->ex;
    w.eg = row->eg;
    w.tr = row->tr;
    if (w.ex.empty() || w.eg.empty() || w.tr.empty()) {
        auto enrich = [&](const auto& items) {
            for (const auto& e : items) {
                if (w.en == e.en && w.zh == e.zh) {
                    if (w.ex.empty())
                        w.ex = e.ex;
                    if (w.eg.empty())
                        w.eg = e.eg;
                    if (w.tr.empty())
                        w.tr = e.tr;
                    return true;
                }
            }
            return false;
        };
        if (!enrich(pocket_words::items))
            enrich(pocket_extra53::items);
    }
    return w;
}
inline std::vector<uint16_t> SortedIds(const std::vector<Word>& words) {
    std::vector<uint16_t> order(words.size());
    std::iota(order.begin(), order.end(), 0);
    // Use a non-recursive sort on the HTTP and app tasks' small stacks.
    auto less = [&](auto i, auto j) { return words[i].id < words[j].id; };
    std::make_heap(order.begin(), order.end(), less);
    std::sort_heap(order.begin(), order.end(), less);
    return order;
}
inline int Find(const std::vector<Word>& words, const std::vector<uint16_t>& order, uint32_t id) {
    auto found = std::lower_bound(order.begin(), order.end(), id,
                                  [&](auto i, auto key) { return words[i].id < key; });
    return found != order.end() && words[*found].id == id ? *found : -1;
}
inline void LoadStarter(std::vector<Word>& words) {
    words.clear();
    words.reserve(std::size(pocket_vocab54::items));
    for (auto& w : pet_words::items)
        words.push_back(LibraryWord(w.en, w.zh, w.topic));
    for (const auto& w : pocket_words::items)
        if (std::none_of(words.begin(), words.end(), [&](const Word& e) { return e.en == w.en; }))
            words.push_back(LibraryWord(w.en, w.zh, "extra"));
}
// Expand only exact previous official sets. A custom set of the same size,
// even with just one changed translation, remains independent.
inline void Extend(std::vector<Word>& words, bool built_in) {
    constexpr auto base = std::size(pet_words::items), mid = std::size(pocket_words::items);
    constexpr auto classic = mid + std::size(pocket_extra53::items);
    if (!built_in) {
        if (words.size() != base && words.size() != mid && words.size() != classic)
            return;
        auto ids = SortedIds(words);
        auto matches = [&](const auto& pack) {
            return std::all_of(std::begin(pack), std::end(pack), [&](const auto& e) {
                int i = Find(words, ids, Id(e.en, e.zh));
                return i >= 0 && words[i].en == e.en && words[i].zh == e.zh;
            });
        };
        if (!matches(pet_words::items) || (words.size() >= mid && !matches(pocket_words::items)) ||
            (words.size() == classic && !matches(pocket_extra53::items)))
            return;
    }
    words.reserve(std::size(pocket_vocab54::items));
    if (words.size() == base)
        for (const auto& e : pocket_words::items)
            if (std::none_of(words.begin(), words.end(),
                             [&](const Word& w) { return w.en == e.en; }))
                words.push_back(LibraryWord(e.en, e.zh, "extra"));
    if (words.size() == mid)
        for (const auto& e : pocket_extra53::items)
            words.push_back(LibraryWord(e.en, e.zh, "extra"));
    const auto legacy = SortedIds(words);
    for (const auto& row : pocket_vocab54::items)
        if (Find(words, legacy, Id(row.en, row.zh)) < 0)
            words.push_back(LibraryWord(row.en, row.zh));
}

inline bool ReadRow(cJSON* item, std::vector<Word>& words) {
    auto field = [&](const char* key, size_t limit) {
        auto* v = cJSON_GetObjectItemCaseSensitive(item, key);
        return cJSON_IsString(v) && strlen(v->valuestring) <= limit
                   ? static_cast<const char*>(v->valuestring)
                   : "";
    };
    const char* en = field("en", 24);
    const char* zh = field("zh", 48);
    std::string_view key(en);
    if (key.size() < 2 || !*zh ||
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyz -'") != key.npos ||
        key.find_first_of("abcdefghijklmnopqrstuvwxyz") == key.npos || strpbrk(zh, "\r\n\t") ||
        pocket_ui::Width(zh, 18) > 120)
        return false;
    Word w = LibraryWord(en, zh);
    // Copy only data owned by this JSON row. Built-in explanations stay in flash.
    const char* input[] = {w.en.c_str() == en ? en : "",
                           w.zh.c_str() == zh ? zh : "",
                           field("topic", 24),
                           field("ex", 240),
                           field("eg", 160),
                           field("tr", 240)};
    Text* target[] = {&w.en, &w.zh, &w.topic, &w.ex, &w.eg, &w.tr};
    size_t size = 0;
    for (size_t i = 0; i < std::size(input); ++i) {
        if (i >= 2 && *target[i] == input[i])
            input[i] = "";
        if (*input[i])
            size += strlen(input[i]) + 1;
    }
    if (size) {
        w.owned.reset(
            static_cast<char*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
        if (!w.owned)
            return false;
        char* p = w.owned.get();
        for (size_t i = 0; i < std::size(input); ++i) {
            if (!*input[i])
                continue;
            size_t n = strlen(input[i]) + 1;
            memcpy(p, input[i], n);
            *target[i] = p;
            w.custom_fields |= 1u << i;
            p += n;
        }
    }
    words.push_back(std::move(w));
    return true;
}

// A full cJSON tree for 3,000 words can consume more RAM than the board has.
// Decode one object at a time, releasing its tree before reading the next row.
inline bool Parse(const std::string& json, std::vector<Word>& words) {
    words.clear();
    if (json.empty() || json.size() > kUploadLimit)
        return false;
    // The permitted shape is object -> words array -> flat word object.
    // Bound JSON parser recursion before handing it any untrusted values.
    int depth = 0;
    bool quoted = false, escaped = false;
    for (char c : json) {
        if (quoted) {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == '"')
                quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == '{' || c == '[') {
            if (++depth > 3)
                return false;
        } else if (c == '}' || c == ']') {
            if (--depth < 0)
                return false;
        }
    }
    if (quoted || depth)
        return false;
    const char* p = json.data();
    const char* end = p + json.size();
    auto ws = [&]() {
        while (p < end && (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t'))
            ++p;
    };
    auto take = [&](char c) {
        ws();
        if (p == end || *p != c)
            return false;
        ++p;
        return true;
    };
    auto read = [&]() {
        const char* stop = p;
        ws();
        auto* value = cJSON_ParseWithLengthOpts(p, std::min<size_t>(end - p, 8192), &stop, false);
        if (value)
            p = stop;
        return std::unique_ptr<cJSON, decltype(&cJSON_Delete)>(value, cJSON_Delete);
    };
    if (json.size() >= 3 && !memcmp(p, "\xef\xbb\xbf", 3))
        p += 3;
    if (!take('{'))
        return false;
    bool have_words = false;
    do {
        auto key = read();
        if (!cJSON_IsString(key.get()) || !take(':'))
            return false;
        if (strcmp(key->valuestring, "words")) {
            if (!read())
                return false;
            continue;
        }
        if (have_words || !take('['))
            return false;
        have_words = true;
        words.reserve(std::min<size_t>(pet_game::kWordCapacity, std::count(p, end, '{')));
        do {
            if (words.size() == pet_game::kWordCapacity)
                return false;
            auto obj = read();
            if (!cJSON_IsObject(obj.get()) || !ReadRow(obj.get(), words))
                return false;
        } while (take(','));
        if (!take(']'))
            return false;
    } while (take(','));
    if (!take('}'))
        return false;
    ws();
    if (p != end || words.size() < 6)
        return false;
    auto order = SortedIds(words);
    for (size_t j = 1; j < order.size(); ++j)
        if (words[order[j - 1]].id == words[order[j]].id)
            return false;
    auto less = [&](int i, int j) { return strcmp(words[i].en.c_str(), words[j].en.c_str()) < 0; };
    std::make_heap(order.begin(), order.end(), less);
    std::sort_heap(order.begin(), order.end(), less);
    std::array<Text, 4> meanings{};
    int count = 0;
    for (size_t j = 0; j < order.size(); ++j) {
        const auto& w = words[order[j]];
        if (j && words[order[j - 1]].en == w.en)
            return false;
        if (count < 4 &&
            std::find(meanings.begin(), meanings.begin() + count, w.zh) == meanings.begin() + count)
            meanings[count++] = w.zh;
    }
    return count == 4;
}
// Serialize the editable fields only. Library examples are restored by the
// exact en+zh pair on import; locally modified fields survive round trips.
inline size_t Serialize(const std::vector<Word>& words, std::string* out = nullptr) {
    size_t bytes = 0;
    auto emit = [&](std::string_view s) {
        bytes += s.size();
        if (out)
            out->append(s.data(), s.size());
    };
    auto quote = [&](const char* s) {
        emit("\"");
        const char* begin = s;
        for (; *s; ++s) {
            auto c = static_cast<uint8_t>(*s);
            if (c >= 32 && c != '"' && c != '\\')
                continue;
            emit(std::string_view(begin, s - begin));
            if (c < 32) {
                constexpr char hex[] = "0123456789abcdef";
                char code[] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 15]};
                emit(std::string_view(code, sizeof(code)));
            } else {
                emit("\\");
                emit(std::string_view(s, 1));
            }
            begin = s + 1;
        }
        emit(std::string_view(begin, s - begin));
        emit("\"");
    };
    emit("{\"words\":[");
    bool first = true;
    for (auto& w : words) {
        if (!first)
            emit(",");
        first = false;
        emit("{\"en\":");
        quote(w.en.c_str());
        emit(",\"zh\":");
        quote(w.zh.c_str());
        if (!w.topic.empty()) {
            emit(",\"topic\":");
            quote(w.topic.c_str());
        }
        if (w.custom_fields & 8) {
            emit(",\"ex\":");
            quote(w.ex.c_str());
        }
        if (w.custom_fields & 16) {
            emit(",\"eg\":");
            quote(w.eg.c_str());
        }
        if (w.custom_fields & 32) {
            emit(",\"tr\":");
            quote(w.tr.c_str());
        }
        emit("}");
    }
    emit("]}");
    return bytes;
}
}  // namespace vocab_bank
