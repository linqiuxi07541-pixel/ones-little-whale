#pragma once
#include <cstdint>
#include <ctime>
#include <string>
#include "st7789.h"

namespace pixel_ui {
constexpr uint16_t Color(int r, int g, int b) {
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
}
constexpr auto kSky = Color(182, 207, 241), kWhite = Color(255, 253, 244),
               kNavy = Color(37, 52, 84), kBlue = Color(82, 101, 163),
               kLilac = Color(132, 150, 204), kPale = Color(217, 228, 250),
               kGold = Color(230, 191, 117);
int Text(radio::Display& lcd, int x, int y, const std::string& value, uint16_t color = kNavy,
         int right = 158, int bottom = 128, bool wrap = false);
void Home(radio::Display& lcd, const tm& local, bool valid, const std::string& city,
          const std::string& condition, bool weather_valid, double temperature, int signal,
          bool unread, int selected, int64_t ms);
void Voice(radio::Display& lcd, const std::string& status, const std::string& chat,
           const std::string& activation, const std::string& emotion, int state, int64_t ms);
void Notice(radio::Display& lcd, int64_t ms);
void InboxFrame(radio::Display& lcd, int current, int total);
void Radio(radio::Display& lcd, int current, int count, const std::string& name, const char* status,
           bool playing, int64_t ms);
void Settings(radio::Display& lcd, bool ap_enabled);
void BadgePlaceholder(radio::Display& lcd, int64_t ms);
void Volume(radio::Display& lcd, int volume);
}  // namespace pixel_ui
