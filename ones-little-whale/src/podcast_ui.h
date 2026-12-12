#pragma once
#include "pocket_ui.h"
#include "podcast_feed.h"
namespace podcast {
// The small display has no colour emoji font. Keep the spoken programme title,
// omitting decorative non-BMP emoji rather than showing empty squares.
inline std::string ScreenTitle(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = text[i];
        size_t n = c < 128            ? 1
                   : (c & 224) == 192 ? 2
                   : (c & 240) == 224 ? 3
                   : (c & 248) == 240 ? 4
                                      : 1;
        if (i + n > text.size())
            break;
        if (n < 4 && text.compare(i, 3, "\xef\xb8\x8f") != 0 &&
            text.compare(i, 3, "\xe2\x80\x8d") != 0)
            out.append(text, i, n);
        i += n;
    }
    return out;
}
inline void Draw(radio::Display& lcd, int view, int channel, int offset, int index, int count,
                 bool busy, bool cached, const std::string& episode, int state, int64_t ms,
                 size_t pcm_bytes = 0) {
    using namespace pocket_ui;

    if (view == 0) {
        lcd.FillScreen(pale);
        Top(lcd, "小鲸电台",
            std::to_string(channel + 1) + "/" + std::to_string(podcast::channel_count));
        auto rows = Wrap(podcast::channels[channel].name, 148, 18);
        for (size_t i = 0; i < rows.size(); ++i)
            Center(lcd, rows[i], 30 + i * 23, 18);
        Center(lcd, podcast::channels[channel].category, 82, 16);
        Foot(lcd, "A进入 B返回", true);
    } else if (view == 2) {
        List(lcd, "收听选项", {"更新最新节目", "查看往期节目", "调整音量", "返回频道列表"});
    } else {
        lcd.FillScreen(cream);
        Top(lcd, "节目 " + std::to_string(offset + index + 1),
            busy     ? "更新中"
            : cached ? "缓存"
                     : "已更新");
        std::string title = busy    ? "正在获取节目，请稍等"
                            : count ? episode
                                    : "节目单获取失败，按 B 后按 A 重试";
        auto rows = Wrap(ScreenTitle(title), 148, 16);
        int pages = std::max(1, (int(rows.size()) + 2) / 3);
        int first = ((ms / 4500) % pages) * 3;
        for (int i = 0; i < 3 && first + i < int(rows.size()); ++i)
            Text(lcd, 6, 27 + i * 20, rows[first + i], 16);
        const char* status = "C/D 上下集";
        switch (state) {
            case 1:
                status = "正在连接";
                break;
            case 2:
                status = "正在缓冲";
                break;
            case 3:
                status = "正在播放";
                break;
            case 4:
                status = "A 从头播放";
                break;
            case 6:
                status = "连接失败 A重试";
                break;
            default:
                break;
        }
        Center(
            lcd,
            state == 2 ? std::string("缓冲 ") + std::to_string(pcm_bytes / 48000) + "秒" : status,
            90, 14, blue);
        Foot(lcd, "A播放/停 B返回", true);
    }
}
}  // namespace podcast
