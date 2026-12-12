#pragma once
#include "pocket_game.h"
#include "pocket_ui.h"
namespace house_ui {
void Standby(radio::Display&, const pocket_game::State&, int64_t ms, int mood_hint = 0);
void Cover(radio::Display&, int feature, int outfit, int64_t ms);
void Menu(radio::Display&, const std::string& title, const std::vector<std::string>& items,
          int selected, int outfit = -1);
void Settings(radio::Display&, int selected, bool editing, int volume, int brightness);
void Album(radio::Display&, int outfit, int photo);
void Room(radio::Display&, int outfit, int pose);
void Accessory(radio::Display&, int type, int x, int y);
void Decor(radio::Display&, uint32_t furniture);
}  // namespace house_ui
