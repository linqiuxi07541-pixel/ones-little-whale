#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace podcast {
struct Channel {
    const char* name;
    const char* id;
    const char* category;
    const char* feed_url = nullptr;
};
inline constexpr Channel channels[] = {
    {"打开小耳朵", "ckso8a1mj2f8m098934qukxid", "科学与自然"},
    {"从前从前", "ckg2mhkljssl708756xu1zvcy", "故事与想象"},
    {"听故事学英文", "ckmhws7ybbkfv0822cjr5wbb4", "双语故事"},
    {"猪探长推理故事集", "cklw2tvilfnda0804tdm3oxho", "推理广播剧"},
    {"故事时光机", "cl3wthw8f02to01u37o1y0zdv", "文化与科学"},
    {"科学好好听", "cmdpx4cs200ax01xldg5ta89p", "科学故事"},
    {"听我细说从头", "cmd5y1h9h00a701wn4znr3lh5", "历史与文学"},
    {"儿童双语 on Air", "cknk1t0e9ax110816mx6erqrc", "生活英语"},
    {"儿童视界周刊", "85267443", "喜马拉雅双语新闻", "https://www.ximalaya.com/album/85267443.xml"},
};
inline constexpr int channel_count = sizeof(channels) / sizeof(channels[0]);
inline constexpr int page_size = 20;
struct Episode {
    std::string title, url, date;
};
inline bool Http(const std::string& s) {
    return (s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0) && s.size() < 1536 &&
           s.find_first_of("\r\n\t ") == std::string::npos;
}
inline void Utf8(std::string& s, unsigned n) {
    if (!n || n > 0x10ffff || (n >= 0xd800 && n <= 0xdfff))
        return;
    if (n < 128)
        s += char(n);
    else if (n < 2048) {
        s += char(0xc0 | (n >> 6));
        s += char(0x80 | (n & 63));
    } else if (n < 65536) {
        s += char(0xe0 | (n >> 12));
        s += char(0x80 | ((n >> 6) & 63));
        s += char(0x80 | (n & 63));
    } else {
        s += char(0xf0 | (n >> 18));
        s += char(0x80 | ((n >> 12) & 63));
        s += char(0x80 | ((n >> 6) & 63));
        s += char(0x80 | (n & 63));
    }
}
inline std::string Entities(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        size_t end = s.find(';', i + 1);
        if (end == std::string::npos || end - i > 12) {
            out += '&';
            continue;
        }
        std::string e = s.substr(i + 1, end - i - 1);
        if (e == "amp")
            out += '&';
        else if (e == "lt")
            out += '<';
        else if (e == "gt")
            out += '>';
        else if (e == "quot")
            out += '"';
        else if (e == "apos")
            out += '\'';
        else if (e.size() > 1 && e[0] == '#') {
            char* tail = nullptr;
            bool hex = e.size() > 2 && (e[1] == 'x' || e[1] == 'X');
            auto n = std::strtoul(e.c_str() + (hex ? 2 : 1), &tail, hex ? 16 : 10);
            if (!tail || *tail) {
                out += '&';
                continue;
            }
            Utf8(out, n);
        } else {
            out += '&';
            continue;
        }
        i = end;
    }
    return out;
}
inline std::string Attribute(const std::string& tag, const std::string& key) {
    size_t p = tag.find_first_of(" \t\r\n");
    while (p != std::string::npos && p < tag.size()) {
        p = tag.find_first_not_of(" \t\r\n/", p);
        if (p == std::string::npos)
            break;
        auto end = tag.find_first_of("= \t\r\n", p);
        if (end == std::string::npos)
            break;
        auto name = tag.substr(p, end - p);
        auto eq = tag.find_first_not_of(" \t\r\n", end);
        if (eq == std::string::npos || tag[eq] != '=')
            break;
        auto q = tag.find_first_not_of(" \t\r\n", eq + 1);
        if (q == std::string::npos || (tag[q] != '\'' && tag[q] != '"'))
            break;
        auto close = tag.find(tag[q], q + 1);
        if (close == std::string::npos)
            break;
        if (name == key)
            return Entities(tag.substr(q + 1, close - q - 1));
        p = close + 1;
    }
    return {};
}
// Streaming RSS tokenizer: descriptions are discarded, including very large CDATA.
// Memory is bounded by 21 episodes, a 2048-byte tag and a 768-byte title.
class Parser {
public:
    explicit Parser(int offset = 0) : skip_(std::max(0, offset)) { episodes.reserve(page_size); }
    std::vector<Episode> episodes;
    bool more = false, closed = false, failed = false;
    bool done() const { return more || closed || failed; }
    void Feed(const char* data, size_t n) {
        for (size_t i = 0; i < n && !done(); ++i)
            Char(data[i]);
    }

private:
    int skip_, seen_ = 0, mode_ = 0, brackets_ = 0;
    bool item_ = false, in_tag_ = false;
    char quote_ = 0;
    std::string tag_, capture_;
    Episode current_;
    void Text(char c) {
        if (!item_)
            return;
        auto* target = capture_ == "title"     ? &current_.title
                       : capture_ == "pubDate" ? &current_.date
                                               : nullptr;
        if (target && target->size() < (capture_ == "title" ? 768u : 80u))
            *target += c;
    }
    void Tag() {
        auto end = tag_.find_first_of(" \t\r\n/");
        std::string name = tag_.substr(0, end);
        if (tag_ == "item") {
            item_ = true;
            current_ = {};
            capture_.clear();
        } else if (tag_ == "/item") {
            if (item_ && !current_.title.empty() && Http(current_.url)) {
                if (seen_++ >= skip_) {
                    if (episodes.size() == page_size)
                        more = true;
                    else {
                        current_.title = Entities(current_.title);
                        episodes.push_back(std::move(current_));
                    }
                }
            }
            item_ = false;
            capture_.clear();
        } else if (tag_ == "/channel")
            closed = true;
        else if (item_ && (name == "title" || name == "pubDate"))
            capture_ = name;
        else if (item_ && (tag_ == "/title" || tag_ == "/pubDate"))
            capture_.clear();
        else if (item_ && name == "enclosure") {
            auto type = Attribute(tag_, "type");
            auto url = Attribute(tag_, "url");
            if (type == "audio/mpeg" || type == "audio/mp3" || type == "audio/x-m4a" ||
                type == "audio/mp4" || type == "audio/m4a" ||
                (type.empty() && url.find(".mp3") != std::string::npos))
                current_.url = url;
        }
    }
    void Char(char c) {
        if (mode_ == 1) {
            if (c == ']') {
                ++brackets_;
                return;
            }
            if (c == '>' && brackets_ >= 2) {
                for (int i = 2; i < brackets_; ++i)
                    Text(']');
                mode_ = 0;
                brackets_ = 0;
                return;
            }
            while (brackets_ > 0) {
                Text(']');
                --brackets_;
            }
            Text(c);
            return;
        }
        if (!in_tag_) {
            if (c == '<') {
                in_tag_ = true;
                tag_.clear();
                quote_ = 0;
            } else
                Text(c);
            return;
        }
        if (c == '>' && !quote_) {
            Tag();
            in_tag_ = false;
            return;
        }
        tag_ += c;
        if (tag_ == "![CDATA[") {
            mode_ = 1;
            brackets_ = 0;
            in_tag_ = false;
            return;
        }
        if ((c == '\'' || c == '"') && tag_.rfind("!--", 0) != 0) {
            if (!quote_)
                quote_ = c;
            else if (quote_ == c)
                quote_ = 0;
        }
        if (tag_.size() > 2048)
            failed = true;
    }
};
}  // namespace podcast
