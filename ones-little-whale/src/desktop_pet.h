#pragma once
#include <cstdint>
#include <string>
#include "st7789.h"
namespace desktop_pet {
void Init();
void Open();
void OpenBoarding();
bool Key(uint8_t key);  // false means return to desktop
void Return();
uint32_t Revision();
int TakeRequest();
int TakeSound();
bool SoundPending();
bool BOccupied();
void PauseUi(bool paused);
int Outfit();
bool AtHome();
void Draw(radio::Display& lcd, int64_t ms);
void Tick();
std::string Status();
std::string SaveDescription();
std::string ExportWords();
std::string ImportWords(const std::string& json);
void QueueKey(uint8_t key);
}  // namespace desktop_pet
