#include "desktop_pixel_ui.h"
#include <algorithm>
#include <cstdio>
#include <iterator>
#include "desktop_assets.h"
#include "desktop_calendar.h"
#include "desktop_face.h"
#include "pet_glyphs.h"

namespace pixel_ui {
namespace {
uint32_t Next(const char*& p) {
    const auto first = static_cast<uint8_t>(*p++);
    if (first < 128)
        return first;
    const int count = (first & 0xe0) == 0xc0   ? 1
                      : (first & 0xf0) == 0xe0 ? 2
                      : (first & 0xf8) == 0xf0 ? 3
                                               : 0;
    if (!count)
        return 0xfffd;
    uint32_t value = first & (count == 1 ? 31 : count == 2 ? 15 : 7);
    for (int i = 0; i < count; ++i) {
        if ((static_cast<uint8_t>(*p) & 0xc0) != 0x80)
            return 0xfffd;
        value = (value << 6) | (static_cast<uint8_t>(*p++) & 63);
    }
    return value;
}
const DeskGlyph* Glyph(uint32_t code) {
    auto it = std::lower_bound(std::begin(desk_glyphs), std::end(desk_glyphs), code,
                               [](const DeskGlyph& g, uint32_t c) { return g.code < c; });
    if (it != std::end(desk_glyphs) && it->code == code)
        return it;
    auto extra = std::lower_bound(std::begin(pet_glyphs), std::end(pet_glyphs), code,
                                  [](const DeskGlyph& g, uint32_t c) { return g.code < c; });
    return extra != std::end(pet_glyphs) && extra->code == code ? extra : nullptr;
}
int Width(const std::string& s) {
    int result = 0;
    const char* p = s.c_str();
    while (*p) {
        const auto g = Glyph(Next(p));
        result += g ? g->width : 7;
    }
    return result;
}
void Box(radio::Display& lcd, int x, int y, int w, int h, uint16_t bg, uint16_t edge = kNavy) {
    lcd.FillRect(x, y, w, h, edge);
    lcd.FillRect(x + 1, y + 1, w - 2, h - 2, bg);
}
std::string Clock() {
    const time_t now = time(nullptr);
    tm t = {};
    localtime_r(&now, &t);
    char b[16];
    if (t.tm_year + 1900 < 2024)
        return "--:--";
    snprintf(b, sizeof(b), "%02d:%02d", t.tm_hour, t.tm_min);
    return b;
}
void Head(radio::Display& lcd, const std::string& title, const std::string& right) {
    lcd.FillRect(0, 0, 160, 18, kNavy);
    const int x = std::max(110, 154 - Width(right));
    Text(lcd, 6, 3, title, kWhite, x - 5, 17);
    Text(lcd, x, 3, right, kWhite, 157, 17);
    lcd.FillRect(0, 18, 160, 1, kWhite);
}
void Footer(radio::Display& lcd, const char* s) {
    lcd.FillRect(0, 113, 160, 15, kNavy);
    lcd.FillRect(0, 112, 160, 1, kWhite);
    Text(lcd, 6, 115, s, kWhite);
}
void Digits(radio::Display& lcd, int x, int y, const std::string& s, int scale,
            uint16_t color = kWhite) {
    constexpr uint8_t rows[][5] = {{7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7},
                                   {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7},
                                   {7, 4, 7, 5, 7}, {7, 1, 2, 2, 2}, {7, 5, 7, 5, 7},
                                   {7, 5, 7, 1, 7}, {0, 1, 0, 1, 0}, {0, 0, 7, 0, 0}};
    for (char ch : s) {
        int i = ch == ':' ? 10 : ch == '-' ? 11 : ch - '0';
        if (i < 0 || i > 11)
            continue;
        int width = i == 10 ? 1 : 3;
        for (int yy = 0; yy < 5; ++yy)
            for (int xx = 0; xx < width; ++xx)
                if (rows[i][yy] & (1 << (width - 1 - xx)))
                    lcd.FillRect(x + xx * scale, y + yy * scale, scale, scale, color);
        x += (width + 1) * scale;
    }
}
// Original 16px UI icons; index order matches existing desktop selection.
constexpr uint16_t icons[][16] = {{0x0ff0, 0x300c, 0x4002, 0x4422, 0x8001, 0x8241, 0x8181, 0x87e1,
                                   0x8181, 0x8241, 0x8001, 0x4002, 0x4002, 0x300c, 0x0ff0, 0x0000},
                                  {0x1ff8, 0x2004, 0x4442, 0x4002, 0x4382, 0x4002, 0x3ffc, 0x0240,
                                   0x1ff8, 0x2184, 0x43c2, 0x47e2, 0x3ffc, 0x0000, 0x0000, 0x0000},
                                  {0x0010, 0x0020, 0x0040, 0x7ffe, 0x8001, 0xbc7d, 0xa445, 0xbc7d,
                                   0x8001, 0xaabd, 0xaaa5, 0x803d, 0x7ffe, 0x0000, 0x0000, 0x0000},
                                  {0x0780, 0x0480, 0x3870, 0x2010, 0xe79c, 0x8484, 0x8484, 0xe79c,
                                   0x2010, 0x3870, 0x0480, 0x0780, 0x0000, 0x0000, 0x0000, 0x0000},
                                  {0xffff, 0x8001, 0xc003, 0xa005, 0x9009, 0x8811, 0x8421, 0x83c1,
                                   0x8421, 0x8811, 0x9009, 0xa005, 0xffff, 0x0000, 0x0000, 0x0000}};
void Icon(radio::Display& lcd, int x, int y, int index, uint16_t color, int scale = 1) {
    for (int yy = 0; yy < 16; ++yy)
        for (int xx = 0; xx < 16; ++xx)
            if (icons[index][yy] & (0x8000 >> xx))
                lcd.FillRect(x + xx * scale, y + yy * scale, scale, scale, color);
}
void Cloud(radio::Display& lcd, int x, int y) {
    lcd.FillRect(x + 7, y, 12, 3, kWhite);
    lcd.FillRect(x + 3, y + 3, 23, 3, kWhite);
    lcd.FillRect(x, y + 6, 30, 5, kWhite);
    lcd.FillRect(x + 2, y + 11, 26, 2, kLilac);
}
void Brick(radio::Display& lcd, int x, int y, int w = 16, int h = 8) {
    lcd.FillRect(x, y, w, h, kBlue);
    lcd.FillRect(x, y, w, 1, kPale);
    lcd.FillRect(x, y + 1, 1, h - 1, kLilac);
    lcd.FillRect(x + w - 1, y, 1, h, kNavy);
    lcd.FillRect(x, y + h - 1, w, 1, kNavy);
}
void Pipe(radio::Display& lcd, int x, int y, int h) {
    Box(lcd, x + 2, y + 5, 18, h - 5, kBlue);
    lcd.FillRect(x + 5, y + 6, 3, h - 7, kLilac);
    Box(lcd, x, y, 22, 7, kBlue);
    lcd.FillRect(x + 3, y + 2, 15, 2, kPale);
}
void Coin(radio::Display& lcd, int x, int y) {
    lcd.FillRect(x + 2, y, 5, 1, kNavy);
    lcd.FillRect(x, y + 2, 9, 9, kNavy);
    lcd.FillRect(x + 2, y + 11, 5, 1, kNavy);
    lcd.FillRect(x + 2, y + 1, 5, 10, kGold);
    lcd.FillRect(x + 3, y + 3, 2, 6, kWhite);
}
void TinyMaid(radio::Display& lcd, int x, int y) {
    auto r = [&](int a, int b, int w, int h, uint16_t color) {
        lcd.FillRect(x + a, y + b, w, h, color);
    };
    r(5, 3, 15, 18, kNavy);
    r(2, 9, 21, 14, kNavy);
    r(0, 19, 7, 5, kNavy);
    r(18, 19, 7, 5, kNavy);
    r(4, 7, 17, 15, kBlue);
    r(2, 17, 4, 5, kLilac);
    r(19, 17, 4, 5, kLilac);
    r(7, 10, 12, 10, Color(245, 220, 217));
    r(6, 7, 13, 5, kBlue);
    r(7, 11, 3, 3, kBlue);
    r(16, 11, 3, 2, kBlue);
    r(9, 14, 2, 3, kNavy);
    r(16, 14, 2, 3, kNavy);
    r(10, 14, 1, 1, kWhite);
    r(17, 14, 1, 1, kWhite);
    r(12, 19, 3, 1, kNavy);
    r(3, 5, 19, 3, kWhite);
    for (int i = 0; i < 4; i++)
        r(4 + i * 5, 2 + (i == 0 || i == 3 ? 1 : 0), 3, 4, kWhite);
    r(7, 22, 12, 7, kNavy);
    r(4, 25, 18, 4, kNavy);
    r(10, 22, 6, 6, kWhite);
    r(8, 27, 10, 2, kWhite);
    r(10, 22, 2, 2, kBlue);
    r(14, 22, 2, 2, kBlue);
    r(6, 29, 5, 1, kNavy);
    r(16, 29, 5, 1, kNavy);
}
void PortraitFrame(radio::Display& lcd) {
    // Accommodate the original 80x60 sprite's +/-1 breath and listening sway.
    lcd.FillRect(37, 23, 86, 54, kNavy);
    lcd.FillRect(39, 18, 82, 64, kNavy);
    lcd.FillRect(38, 24, 84, 52, 0xffff);
    lcd.FillRect(40, 19, 80, 62, 0xffff);
}
}  // namespace

int Text(radio::Display& lcd, int x, int y, const std::string& s, uint16_t color, int right,
         int bottom, bool wrap) {
    const int start = x;
    const char* p = s.c_str();
    while (*p) {
        auto code = Next(p);
        if (code == '\n') {
            x = start;
            y += 14;
            continue;
        }
        auto g = Glyph(code);
        const int width = g ? g->width : 7;
        if (x + width > right) {
            if (!wrap)
                break;
            x = start;
            y += 14;
        }
        if (y + 13 > bottom)
            break;
        if (g) {
            for (int yy = 0; yy < 13; yy++)
                for (int xx = 0; xx < width; xx++)
                    if (g->rows[yy] & (1 << (width - 1 - xx)))
                        lcd.DrawPixel(x + xx, y + yy, color);
        } else {
            Box(lcd, x, y + 2, 6, 9, kSky, color);
        }
        x += width;
    }
    return x;
}

void Home(radio::Display& lcd, const tm& local, bool valid, const std::string& city,
          const std::string& condition, bool weather_valid, double temperature, int signal,
          bool unread, int selected, int64_t ms) {
    lcd.FillScreen(kSky);
    char b[64];
    if (valid)
        snprintf(b, sizeof(b), "%d月%d日", local.tm_mon + 1, local.tm_mday);
    else
        snprintf(b, sizeof(b), "等待校时");
    // Keep the existing lunar-date information without crowding the scene.
    Head(lcd, valid && (ms / 8000) % 2 ? desktop_calendar::LunarText(local) : b,
         signal ? "在线" : "离线");
    if (valid)
        snprintf(b, sizeof(b), "%02d:%02d", local.tm_hour, local.tm_min);
    else
        snprintf(b, sizeof(b), "--:--");
    Digits(lcd, 7, 23, b, 3, kNavy);
    if (unread)
        Icon(lcd, 79, 25, 4, kNavy);
    else
        Coin(lcd, 82, 25);
    if ((ms / 4000) % 2 && !city.empty()) {
        Text(lcd, 103, 24, city, kNavy, 158, 38);
    } else if (weather_valid) {
        snprintf(b, sizeof(b), "%.0f度", temperature);
        std::string label = condition + b;
        if (Width(label) > 54)
            label = condition.substr(0, 3) + b;
        Text(lcd, 103, 24, label, kNavy, 158, 38);
    } else
        Text(lcd, 106, 24, "--度", kNavy, 158, 38);
    Cloud(lcd, 101, 49);
    Cloud(lcd, 7, 48);
    lcd.FillRect(1, 78, 34, 17, kLilac);
    lcd.FillRect(7, 70, 23, 25, kLilac);
    lcd.FillRect(12, 64, 12, 31, kLilac);
    Pipe(lcd, 132, 62, 32);
    for (int i = 0; i < 5; i++) {
        int x = 3 + 31 * i, y = i == selected ? 75 : 79;
        Box(lcd, x, y, 28, 19, i == selected ? kWhite : kBlue);
        lcd.FillRect(x + 2, y + 2, 24, 1, i == selected ? kGold : kLilac);
        const int icon[] = {0, 1, 2, 0, 3};
        Icon(lcd, x + 6, y + 2, icon[i], i == selected ? kNavy : kWhite);
    }
    TinyMaid(lcd, 5 + 31 * selected, 43);
    lcd.FillRect(0, 96, 160, 15, kPale);
    const char* labels[] = {"宠物", "小智", "电台", "吧唧", "设置"};
    for (int i = 0; i < 5; i++)
        Text(lcd, 4 + 31 * i, 98, labels[i]);
    for (int x = 0; x < 160; x += 16)
        Brick(lcd, x, 110, 16, 3);
    Footer(lcd, unread ? "A进入 B来信* C/D选" : "A进入 B来信 C/D选");
}
void Voice(radio::Display& lcd, const std::string& status, const std::string& chat,
           const std::string& activation, const std::string& emotion, int state, int64_t ms) {
    lcd.FillScreen(kSky);
    Head(lcd, status.empty() ? "小智" : status, Clock());
    if (!activation.empty()) {
        Text(lcd, 24, 29, "设备验证码");
        Box(lcd, 8, 47, 144, 36, kNavy, kWhite);
        if (activation.size() <= 6)
            Digits(lcd, 20, 54, activation, 5);
        else
            Text(lcd, 16, 58, activation, kWhite, 145, 81);
        Text(lcd, 16, 95, "请在小智网页绑定");
    } else {
        Cloud(lcd, 3, 26);
        Cloud(lcd, 126, 28);
        PortraitFrame(lcd);
        desktop_face::Draw(lcd, emotion, state, ms);
        for (int x = 0; x < 32; x += 16)
            Brick(lcd, x, 73);
        for (int x = 128; x < 160; x += 16)
            Brick(lcd, x, 73);
        // Two 13px text lines remain available, same as before the redesign.
        Box(lcd, 4, 82, 152, 30, kNavy, kWhite);
        Text(lcd, 8, 84, chat.empty() ? "你好，我在听。" : chat, kWhite, 152, 111, true);
    }
    Footer(lcd, "A对话       B返回");
}
void Notice(radio::Display& lcd, int64_t ms) {
    lcd.FillScreen(kSky);
    Head(lcd, "Dot 新消息", Clock());
    Cloud(lcd, 6, 28);
    Cloud(lcd, 118, 25);
    Box(lcd, 60, 45, 40, 35, kBlue);
    lcd.FillRect(63, 48, 34, 2, kPale);
    for (int x : {64, 94})
        for (int y : {51, 74})
            lcd.FillRect(x, y, 2, 2, kWhite);
    constexpr uint8_t question[] = {7, 1, 3, 2, 0, 2};
    for (int yy = 0; yy < 6; yy++)
        for (int xx = 0; xx < 3; xx++)
            if (question[yy] & (1 << (2 - xx)))
                lcd.FillRect(76 + xx * 3, 53 + yy * 3, 3, 3, kWhite);
    Icon(lcd, 64, 21 + ((ms / 640) % 2), 4, kNavy, 2);
    TinyMaid(lcd, 24, 51);
    Pipe(lcd, 122, 54, 28);
    for (int row = 0; row < 2; row++)
        for (int x = -8 * row; x < 160; x += 16)
            Brick(lcd, x, 81 + row * 8);
    lcd.FillRect(0, 97, 160, 15, kPale);
    Text(lcd, 26, 98, "有你的新消息");
    Footer(lcd, "A查看       B返回");
}
void InboxFrame(radio::Display& lcd, int current, int total) {
    lcd.FillScreen(kNavy);
    char b[20];
    snprintf(b, sizeof(b), "%d/%d", current, total);
    Head(lcd, "Dot 来信", b);
    Box(lcd, 4, 22, 152, 86, kWhite, kLilac);
    if (!total)
        Text(lcd, 28, 50, "还没有新消息");
    Footer(lcd, "C/D翻页     B返回");
}
void Radio(radio::Display& lcd, int current, int count, const std::string& name, const char* status,
           bool playing, int64_t ms) {
    lcd.FillScreen(kSky);
    char b[24];
    snprintf(b, sizeof(b), "%02d/%02d", current, count);
    Head(lcd, "网络收音机", b);
    Cloud(lcd, 107, 24);
    Box(lcd, 9, 29, 142, 66, kNavy, kWhite);
    Icon(lcd, 17, 36, 2, kPale, 2);
    Text(lcd, 54, 32, name, kWhite, 147, 59, true);
    Text(lcd, 15, 62, status, kPale, 148, 76);
    // A small activity indicator, not a claimed audio spectrum.
    for (int i = 0; i < 13; i++) {
        int height = playing ? 1 + (i * 7 + ms / 1000) % 3 : 1;
        for (int j = 0; j < height; j++)
            Brick(lcd, 17 + i * 10, 89 - j * 4, 8, 3);
    }
    Text(lcd, 10, 98, "C/D切台");
    Footer(lcd, "A播放/暂停  B返回");
}
void Settings(radio::Display& lcd, bool ap_enabled) {
    lcd.FillScreen(kSky);
    Head(lcd, "手机设置", ap_enabled ? "已开启" : "未开启");
    Text(lcd, 9, 23, "连接设备热点");
    Box(lcd, 7, 40, 146, 20, kNavy, kWhite);
    Text(lcd, 13, 44, "AlphaPi-Desk", kWhite);
    Text(lcd, 9, 63, "密码 alphapi88");
    Text(lcd, 9, 80, "192.168.4.1");
    Text(lcd, 9, 97, "网络 天气 图片");
    Footer(lcd, "A开启热点  B返回");
}
void BadgePlaceholder(radio::Display& lcd, int64_t ms) {
    lcd.FillScreen(kSky);
    Head(lcd, "我的电子吧唧", Clock());
    Cloud(lcd, 2, 31);
    Cloud(lcd, 128, 39);
    PortraitFrame(lcd);
    desktop_face::Draw(lcd, "happy", kDeviceStateIdle, ms);
    for (int x = 0; x < 160; x += 16)
        Brick(lcd, x, 84);
    Text(lcd, 19, 96, "手机打开设置上传");
    Footer(lcd, "A开启热点  B返回");
}
void Volume(radio::Display& lcd, int volume) {
    volume = std::clamp(volume, 0, 100);
    Box(lcd, 24, 31, 112, 48, kNavy, kWhite);
    char b[24];
    snprintf(b, sizeof(b), "音量 %d%%", volume);
    Text(lcd, 39, 38, b, kWhite);
    const int count = (volume + 9) / 10;
    for (int i = 0; i < 10; i++)
        Box(lcd, 31 + i * 10, 61, 8, 10, i < count ? kWhite : kBlue, kLilac);
}
}  // namespace pixel_ui
