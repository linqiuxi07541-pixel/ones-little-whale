#pragma once
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#include "st7789.h"

// Board-local inbox. Networking and persistence stay off the UI/audio tasks.
class DesktopInbox {
public:
    static constexpr size_t kPageBytes = 144 * 78 / 8;
    using Page = std::array<uint8_t, kPageBytes>;
    std::atomic<bool> online{false}, unread{false}, announce{false};
    std::atomic<bool> tone_pending{false};
    std::atomic<int> message_id{0}, page_count{0}, errors{0};
    void Run();
    void Open();
    void Turn(int delta);
    void Draw(radio::Display& lcd);
    std::string Emotion();

private:
    std::mutex mutex_;
    std::vector<Page> pages_;
    std::string emotion_ = "neutral";
    int page_ = 0;
    bool Accept(const std::string& json, bool persist);
};
