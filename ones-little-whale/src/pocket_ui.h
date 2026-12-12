#pragma once
#include <string>
#include <vector>
#include "st7789.h"
namespace pocket_ui {
void Circle(radio::Display& d, int x, int y, int r, uint16_t c);
constexpr uint16_t RGB(int r, int g, int b) {
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
}
constexpr auto ink = RGB(52, 62, 103), blue = RGB(82, 107, 155), lav = RGB(185, 203, 220),
               pale = RGB(233, 239, 245), cream = RGB(255, 253, 245), gold = RGB(217, 194, 142),
               pink = RGB(147, 85, 118), floor = RGB(203, 216, 229);
int Width(const std::string&, int size = 18);
void Text(radio::Display&, int x, int y, const std::string&, int size = 18, uint16_t color = ink,
          int right = 160);
void Center(radio::Display&, const std::string&, int y, int size = 18, uint16_t color = ink);
std::vector<std::string> Wrap(const std::string&, int width = 148, int size = 16);
void Box(radio::Display&, int x, int y, int w, int h, uint16_t bg = cream, uint16_t border = ink);
void Top(radio::Display&, const std::string&, const std::string& right = "");
void Foot(radio::Display&, const std::string&, bool arrows = false);
void Sprite(radio::Display&, int outfit, int pose, int x = 40, int y = 15, bool breath = false);
void SpriteScaled(radio::Display&, int outfit, int pose, int x, int y, int w, int h);
int Idle(int64_t ms);
void Heart(radio::Display&, int x, int y, uint16_t color = pink);
void Fish(radio::Display&, int x, int y);
void Room(radio::Display&, int outfit, int pose, uint32_t food, uint32_t affection,
          bool night = false, bool breath = false);
void List(radio::Display&, const std::string&, const std::vector<std::string>&);
void Info(radio::Display&, const std::string&, const std::vector<std::string>&, int page = 0);
void Hold(radio::Display&, int elapsed, bool settings = false);
}  // namespace pocket_ui
