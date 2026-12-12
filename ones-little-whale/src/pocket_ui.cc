#include "pocket_ui.h"
#include <algorithm>
#include <iterator>
#include "pocket_assets.h"
namespace pocket_ui {
uint32_t Next(const char*& p) {
    uint8_t a = *p++;
    if (a < 128)
        return a;
    int n = (a & 224) == 192 ? 1 : (a & 240) == 224 ? 2 : (a & 248) == 240 ? 3 : 0;
    uint32_t c = a & (n == 1 ? 31 : n == 2 ? 15 : 7);
    if (!n)
        return '?';
    while (n--) {
        if ((*p & 192) != 128)
            return '?';
        c = (c << 6) | (uint8_t(*p++) & 63);
    }
    return c;
}
const pocket_assets::Glyph* Glyph(uint32_t code, int size) {
    auto& a = pocket_assets::glyphs;
    auto it = std::lower_bound(
        std::begin(a), std::end(a), std::pair<int, uint32_t>{size, code},
        [](auto& g, auto k) { return std::pair<int, uint32_t>{g.size, g.code} < k; });
    return it != std::end(a) && it->code == code && it->size == size ? it : nullptr;
}
int Width(const std::string& s, int size) {
    int w = 0;
    auto p = s.c_str();
    while (*p) {
        auto c = Next(p);
        auto g = Glyph(c, size);
        w += g ? g->width : size;
    }
    return w;
}
void Text(radio::Display& d, int x, int y, const std::string& s, int size, uint16_t color,
          int right) {
    auto p = s.c_str();
    while (*p) {
        auto c = Next(p);
        auto g = Glyph(c, size);
        int w = g ? g->width : size;
        if (x + w > right)
            break;
        if (g) {
            for (int yy = 0; yy < g->height; yy++)
                for (int xx = 0; xx < w; xx++) {
                    const int index = yy * w + xx;
                    int a =
                        (pocket_assets::glyph_alpha[g->offset + index / 4] >> (2 * (index % 4))) &
                        3;
                    if (!a)
                        continue;
                    if (a == 3)
                        d.DrawPixel(x + xx, y + yy, color);
                    else {
                        auto bg = d.ReadPixel(x + xx, y + yy);
                        int r = (((color >> 11) * a) + ((bg >> 11) * (3 - a))) / 3;
                        int g = ((((color >> 5) & 63) * a) + (((bg >> 5) & 63) * (3 - a))) / 3;
                        int b = (((color & 31) * a) + ((bg & 31) * (3 - a))) / 3;
                        d.DrawPixel(x + xx, y + yy, (r << 11) | (g << 5) | b);
                    }
                }
        } else if (c >= 0x4e00 && c < 0xa000) {
            for (int yy = 0; yy < 19; yy++)
                for (int xx = 0; xx < 16; xx++)
                    if (pocket_assets::cjk16[c - 0x4e00][yy] & (1u << xx))
                        d.DrawPixel(x + xx + (w - 16) / 2, y + yy, color);
        } else {
            d.FillRect(x + 2, y + 3, w - 4, 1, color);
            d.FillRect(x + 2, y + 3, 1, 12, color);
            d.FillRect(x + w - 3, y + 3, 1, 12, color);
            d.FillRect(x + 2, y + 14, w - 4, 1, color);
        }
        x += w;
    }
}
void Center(radio::Display& d, const std::string& s, int y, int size, uint16_t color) {
    Text(d, std::max(0, (160 - Width(s, size)) / 2), y, s, size, color);
}
std::vector<std::string> Wrap(const std::string& s, int max, int size) {
    std::vector<std::string> out;
    std::string line;
    auto p = s.c_str();
    int w = 0;
    while (*p) {
        auto start = p;
        auto c = Next(p);
        std::string ch(start, p - start);
        if (c == '\n') {
            out.push_back(line);
            line.clear();
            w = 0;
            continue;
        }
        int cw = Width(ch, size);
        if (w + cw > max && !line.empty()) {
            out.push_back(line);
            line.clear();
            w = 0;
        }
        line += ch;
        w += cw;
    }
    if (!line.empty())
        out.push_back(line);
    return out;
}
void Box(radio::Display& d, int x, int y, int w, int h, uint16_t bg, uint16_t border) {
    d.FillRect(x, y, w, h, border);
    d.FillRect(x + 1, y + 1, w - 2, h - 2, bg);
}
void Top(radio::Display& d, const std::string& title, const std::string& right) {
    d.FillRect(0, 0, 160, 28, pale);
    Text(d, 7, 4, title, 16, ink, right.empty() ? 158 : 153 - Width(right, 12));
    if (!right.empty())
        Text(d, 153 - Width(right, 12), 7, right, 12, blue);
    d.FillRect(8, 26, 144, 1, lav);
}
void Arrow(radio::Display& d, int x, int y, bool right) {
    for (int i = 0; i < 5; i++) {
        d.FillRect(x + (right ? i : 4 - i), y + i, 2, 1, ink);
        d.FillRect(x + (right ? i : 4 - i), y + 8 - i, 2, 1, ink);
    }
}
void Foot(radio::Display& d, const std::string& s, bool arrows) {
    d.FillRect(0, 114, 160, 14, RGB(244, 245, 250));
    Center(d, s, 115, 12);
    if (arrows) {
        Arrow(d, 2, 117, false);
        Arrow(d, 153, 117, true);
    }
}
void Sprite(radio::Display& d, int outfit, int pose, int x, int y, bool breath) {
    outfit = std::clamp(outfit, 0, 2);
    pose = std::clamp(pose, 0, 11);
    int frame = outfit * 12 + pose;
    auto src = pocket_assets::sprites_rle + pocket_assets::sprite_offsets[frame];
    auto end = pocket_assets::sprites_rle + pocket_assets::sprite_offsets[frame + 1];
    int h = breath ? 95 : 96;
    int offset = 0;
    while (src < end) {
        int count = *src++, color = *src++;
        if (!color) {
            offset += count;
            continue;
        }
        while (count) {
            int row = offset / 80, column = offset % 80;
            int n = std::min(count, 80 - column);
            if (row < h)
                d.FillRect(x + column, y + row + (breath ? 1 : 0), n, 1,
                           pocket_assets::palette[color]);
            offset += n;
            count -= n;
        }
    }
}
void SpriteScaled(radio::Display& d, int outfit, int pose, int x, int y, int w, int h) {
    int frame = std::clamp(outfit, 0, 2) * 12 + std::clamp(pose, 0, 11);
    auto src = pocket_assets::sprites_rle + pocket_assets::sprite_offsets[frame];
    auto end = pocket_assets::sprites_rle + pocket_assets::sprite_offsets[frame + 1];
    int offset = 0;
    while (src < end) {
        int count = *src++, color = *src++;
        while (count) {
            int row = offset / 80, col = offset % 80, n = std::min(count, 80 - col);
            int x0 = col * w / 80, x1 = (col + n) * w / 80, y0 = row * h / 96,
                y1 = (row + 1) * h / 96;
            if (color && x1 > x0 && y1 > y0)
                d.FillRect(x + x0, y + y0, x1 - x0, y1 - y0, pocket_assets::palette[color]);
            offset += n;
            count -= n;
        }
    }
}
int Idle(int64_t ms) {
    int t = ms % 23000;
    if (t > 18500 && t < 19250)
        return 10;
    t = ms % 5300;
    return (t > 4660 && t < 4820) || (t > 4980 && t < 5070) ? 1 : 0;
}
void Heart(radio::Display& d, int x, int y, uint16_t c) {
    const char* rows[] = {"0110110", "1111111", "1111111", "0111110", "0011100", "0001000"};
    for (int j = 0; j < 6; j++)
        for (int i = 0; i < 7; i++)
            if (rows[j][i] == '1')
                d.DrawPixel(x + i, y + j, c);
}
void Fish(radio::Display& d, int x, int y) {
    for (int j = 0; j < 8; j++) {
        int z = std::min(j, 7 - j);
        d.FillRect(x + 4 - z, y + j, 7 + 2 * z, 1, gold);
        d.FillRect(x - 3, y + j, 1 + std::abs(j - 4) / 2, 1, gold);
    }
    d.DrawPixel(x + 10, y + 2, ink);
}
void Circle(radio::Display& d, int x, int y, int r, uint16_t c) {
    for (int j = -r; j <= r; j++)
        for (int i = -r; i <= r; i++)
            if (i * i + j * j <= r * r)
                d.DrawPixel(x + i, y + j, c);
}
void Room(radio::Display& d, int outfit, int pose, uint32_t food, uint32_t affection, bool night,
          bool breath) {
    d.FillScreen(night ? RGB(100, 116, 154) : pale);
    d.FillRect(0, 88, 160, 22, night ? RGB(83, 103, 142) : floor);
    d.FillRect(0, 88, 160, 1, RGB(164, 181, 206));
    d.FillRect(0, 101, 160, 1, RGB(169, 186, 208));
    for (int x : {9, 43, 117, 151})
        d.FillRect(x, 102, 1, 8, RGB(169, 186, 208));
    Box(d, 5, 27, 28, 39, cream, lav);
    d.FillRect(8, 30, 22, 32, night ? RGB(52, 72, 109) : RGB(213, 230, 244));
    d.FillRect(18, 30, 2, 32, cream);
    d.FillRect(8, 44, 22, 2, cream);
    d.FillRect(3, 25, 4, 32, lav);
    d.FillRect(30, 25, 4, 32, lav);
    d.FillRect(10, 34, 5, 2, cream);
    d.FillRect(23, 51, 5, 2, cream);
    Circle(d, 139, 35, 10, cream);
    d.FillRect(139, 29, 1, 7, blue);
    d.FillRect(139, 35, 6, 1, blue);
    Box(d, 127, 85, 24, 5, cream, lav);
    d.FillRect(130, 90, 3, 18, lav);
    d.FillRect(146, 90, 3, 18, lav);
    d.FillRect(135, 77, 9, 8, gold);
    d.FillRect(138, 66, 2, 12, blue);
    d.FillRect(133, 68, 6, 4, lav);
    d.FillRect(140, 64, 6, 5, blue);
    for (int j = -3; j <= 3; j++)
        d.FillRect(50 + std::abs(j) * 3, 107 + j, 60 - std::abs(j) * 6, 1, RGB(156, 172, 202));
    Sprite(d, outfit, pose, 40, 15, breath);
    d.FillRect(0, 0, 160, 16, ink);
    Fish(d, 8, 4);
    Text(d, 27, -1, std::to_string(food), 18, cream, 116);
    for (int i = 0; i < 3; i++)
        Heart(d, 119 + i * 12, 5, i <= int(affection / 15) ? pink : RGB(122, 134, 160));
}
void List(radio::Display& d, const std::string& title, const std::vector<std::string>& items) {
    d.FillScreen(pale);
    Top(d, title);
    for (size_t i = 0; i < std::min<size_t>(4, items.size()); i++) {
        int y = 31 + i * 20;
        Box(d, 6, y, 148, 19, cream, pale);
        Text(d, 12, y + 1, std::string(1, 'A' + i), 13, blue);
        Text(d, 34, y + 1, items[i], 14, ink, 153);
    }
    Foot(d, "ABCD选择 长按B返回");
}
void Info(radio::Display& d, const std::string& title, const std::vector<std::string>& lines,
          int page) {
    d.FillScreen(cream);
    Top(d, title);
    std::vector<std::string> all;
    for (auto& s : lines) {
        auto a = Wrap(s);
        all.insert(all.end(), a.begin(), a.end());
    }
    int n = std::max(1, (int(all.size()) + 2) / 3);
    page = std::clamp(page, 0, n - 1);
    for (int i = 0; i < 3 && page * 3 + i < int(all.size()); i++)
        Text(d, 7, 33 + i * 25, all[page * 3 + i], 16);
    Foot(d, n > 1 ? "A确认 B返回 C/D翻页" : "A确认 B返回");
}
void Hold(radio::Display& d, int elapsed, bool settings) {
    Foot(d, settings ? "按住D 打开设置" : "按住B 返回");
    d.FillRect(0, 126, std::min(160, elapsed * 160 / (settings ? 1200 : 800)), 2, pink);
}
}  // namespace pocket_ui
