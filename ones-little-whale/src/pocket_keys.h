#pragma once
#include <cstdint>
// One shared edge detector for every page. Physical masks: A4 B8 C2 D1.
class PocketKeys {
    uint8_t held_ = 0;
    bool blocked_ = false, fired_ = false;
    uint64_t origin_ = 0;
    int64_t since_ = 0;

public:
    uint8_t Update(uint8_t mask, int64_t now, uint64_t generation, bool allow_long = true,
                   bool b_occupied = true, bool settings_allowed = true) {
        uint8_t result = 0;
        if (mask != held_) {
            if (!mask) {
                if (!blocked_ && !fired_ && origin_ == generation)
                    result =
                        allow_long && held_ == 1 && settings_allowed && now - since_ >= 1200 ? 32
                        : allow_long && held_ == 8 && b_occupied && now - since_ >= 800 ? 16
                                                                                        : held_;
                held_ = 0;
                blocked_ = fired_ = false;
            } else if (!held_) {
                held_ = mask;
                since_ = now;
                origin_ = generation;
                blocked_ = (mask & (mask - 1)) != 0;
                fired_ = false;
            } else {
                held_ = mask;
                blocked_ = true;
            }
        }
        if (held_ && origin_ != generation)
            blocked_ = true;
        int threshold = held_ == 1 && settings_allowed ? 1200 : held_ == 8 && b_occupied ? 800 : 0;
        if (allow_long && threshold && !blocked_ && !fired_ && now - since_ >= threshold) {
            fired_ = true;
            result = held_ == 1 ? 32 : 16;
        }
        return result;
    }
    int Progress(int64_t now, bool b_occupied = true, bool settings_allowed = true) const {
        const bool eligible = (held_ == 8 && b_occupied) || (held_ == 1 && settings_allowed);
        return eligible && !blocked_ && !fired_ && now - since_ >= 200 ? int(now - since_) : 0;
    }
    bool HoldingSettings() const { return held_ == 1 && !blocked_; }
    int HeldKey() const { return held_; }
};
