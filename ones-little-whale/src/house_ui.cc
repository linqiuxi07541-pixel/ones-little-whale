#include "house_ui.h"
#include <cstdio>
#include <ctime>
namespace house_ui {
using namespace pocket_ui;
namespace {
void Round(radio::Display& d, int x, int y, int w, int h, uint16_t color) {
    d.FillRect(x + 2, y, w - 4, h, color);
    d.FillRect(x, y + 2, w, h - 4, color);
}
void Base(radio::Display& d) {
    d.FillScreen(pale);
    d.FillRect(0, 99, 160, 15, pocket_ui::floor);
    d.FillRect(0, 99, 160, 1, lav);
    for (int x : {23, 87, 147})
        d.FillRect(x, 101, 1, 10, lav);
}
void Window(radio::Display& d, int x = 8, int y = 35, int w = 54, int h = 39) {
    Box(d, x, y, w, h, RGB(244, 248, 247), lav);
    d.FillRect(x + w / 2, y + 2, 1, h - 4, RGB(212, 226, 233));
    d.FillRect(x + 2, y + h / 2, w - 4, 1, RGB(212, 226, 233));
    d.FillRect(x - 2, y + h, w + 4, 3, RGB(176, 199, 217));
}
struct Mood {
    const char* name;
    const char* quotes[3];
    int pose, alt;
};
const Mood moods[] = {
    {"开心", {"今天也有\n小幸运", "开心\n想分你\n一半", "小小步，\n也算数"}, 0, 7},
    {"饿饿", {"肚子在敲\n小鼓啦", "给我\n一口嘛", "小鱼\n会来吗"}, 2, 3},
    {"无聊", {"尾巴都\n发呆啦", "陪我玩\n一小会", "今天\n玩什么呀"}, 0, 6},
    {"困困", {"把梦留\n一点给你", "月亮\n替我值班", "困成\n小饭团"}, 8, 9},
    {"饱饱", {"胃里装满\n小幸福", "留点甜\n给明天", "慢慢来\n也很好"}, 5, 4},
    {"好奇", {"云会不会\n游泳", "今天\n发现什么", "为什么\n是个宝藏"}, 0, 6},
    {"想洗澡", {"想变\n香香的", "给尾巴\n洗个澡", "今天玩成\n小花猫"}, 2, 0},
    {"得意", {"刚学会\n一个词", "一点一点\n会发光", "昨天难的\n今天会啦"}, 5, 7},
    {"睡着啦", {"呼呼……", "梦见\n一片大海", "枕头\n软软的"}, 9, 9},
    {"不舒服", {"有点难受\n照顾我嘛", "喂饱洗净\n再照顾我", "今天想要\n多休息"}, 8, 9},
    {"想你了", {"我们好久\n没一起玩", "陪我坐坐\n好不好", "想和你\n说说话"}, 8, 6},
    {"闹情绪", {"我有点\n不开心", "喂饭洗澡\n陪陪我嘛", "想被你\n好好照顾"}, 10, 8},
    {"要离开", {"关系告急\n快照顾我", "喂饭洗澡\n陪我玩玩", "我在等你\n挽回关系"}, 8, 10},
    {"托管中", {"安心上学\n我会等你", "慢慢来\n不着急", "等你回来\n再一起玩"}, 0, 1},
    {"出游中", {"带点惊喜\n回来给你", "去看看\n新的风景", "旅途\n正在继续"}, 7, 0},
    {"有礼物", {"猜猜我\n带了什么", "出游菜单\n收下礼物", "一点惊喜\n送给你"}, 7, 5}};
}  // namespace
void Standby(radio::Display& d, const pocket_game::State& s, int64_t ms, int hint) {
    Base(d);
    Window(d);
    Decor(d, s.progress.furniture);
    d.FillRect(8, 27, 144, 1, lav);
    auto utc = time(nullptr);
    char clock[12] = "--:--";
    struct tm t{};
    if (utc >= pet_game::kValidTime) {
#ifdef _WIN32
        localtime_s(&t, &utc);
#else
        localtime_r(&utc, &t);
#endif
        snprintf(clock, sizeof(clock), "%02d:%02d", t.tm_hour, t.tm_min);
    }
    Text(d, 7, 2, clock, 20);
    Round(d, 108, 5, 46, 19, RGB(220, 228, 240));
    Text(d, 113, 7, "LV" + std::to_string(s.progress.level), 12);
    const auto& l = s.life;
    int relation = pet_life::Relation(l);
    int m = l.boarding               ? 13
            : l.trip_end             ? 14
            : l.gift                 ? 15
            : relation == 3          ? 12
            : l.illness              ? 9
            : l.sleeping             ? 8
            : s.old.hunger < 25      ? 1
            : l.energy < 25          ? 3
            : l.clean < 30           ? 6
            : relation == 2          ? 11
            : relation == 1          ? 10
            : l.joy < 35             ? 2
            : hint == 7              ? 7
            : hint == 4              ? 4
            : (ms / 120000) % 3 == 2 ? 5
                                     : 0;
    if (l.ended) {
        Box(d, 22, 43, 39, 64, cream, blue);
        d.FillRect(51, 73, 3, 3, gold);
        Text(d, 87, 40, "她离开了", 14);
        Text(d, 87, 66, "留下回忆", 14);
        Text(d, 87, 84, "重新相遇", 14);
    } else {
        auto& mood = moods[m];
        int cycle = ms % 9000;
        int pose = cycle > 6200 && cycle < 7150             ? mood.alt
                   : cycle > 2900 && cycle < 3060 && m != 8 ? 1
                                                            : mood.pose;
        SpriteScaled(d, s.old.outfit, pose, 6, 27, 72, 86);
        Accessory(d, s.progress.accessory, 46, 48);
        Round(d, 91, 36, 64, 20, m == 1 ? RGB(240, 225, 222) : RGB(215, 223, 238));
        Text(d, 123 - Width(mood.name, 13) / 2, 38, mood.name, 13);
        Round(d, 87, 61, 71, 51, cream);
        for (int i = 0; i < 5; i++)
            d.FillRect(82 + i, 78 - i, 6 - i, 1 + i * 2, cream);
        auto lines = Wrap(mood.quotes[(ms / 12000) % 3], 56, 14);
        int y = 62 + (48 - (int(lines.size()) * 16 - 2)) / 2;
        for (auto& line : lines) {
            Text(d, 94, y, line, 14, ink, 157);
            y += 16;
        }
    }
    Foot(d, l.ended      ? "A新的旅程 B功能"
            : l.boarding ? "按 A 接我回家   B 功能"
                         : "A互动   B功能");
    if (utc < pet_game::kValidTime)
        Text(d, 8, 20, "待校时", 12, blue);
}
void Cover(radio::Display& d, int feature, int outfit, int64_t ms) {
    static const char* names[] = {"记单词", "电台", "相册", "衣柜", "成长"};
    feature = std::clamp(feature, 0, 4);
    Base(d);
    Top(d, names[feature], std::to_string(feature + 1) + "/5");
    int pose = Idle(ms);
    if (feature == 0) {
        Box(d, 9, 36, 104, 53, RGB(73, 102, 110), RGB(119, 146, 158));
        Text(d, 22, 46, "apple", 20, cream);
        Text(d, 22, 71, "每天学一点", 12, cream);
        d.FillRect(6, 89, 111, 4, RGB(168, 182, 202));
        d.FillRect(19, 93, 2, 15, lav);
        d.FillRect(103, 93, 2, 15, lav);
        d.FillRect(25, 86, 18, 2, cream);
        SpriteScaled(d, outfit, pose, 100, 38, 59, 71);
    } else if (feature == 1) {
        Window(d, 12, 34, 36, 26);
        for (int i = 0; i < 22; i++)
            d.DrawPixel(88 + i / 2, 55 - i, blue);
        Round(d, 13, 58, 96, 45, RGB(155, 169, 204));
        Round(d, 19, 64, 52, 33, RGB(225, 230, 242));
        for (int x = 24; x < 68; x += 5)
            d.FillRect(x, 68, 1, 25, RGB(164, 181, 207));
        Round(d, 77, 65, 24, 10, cream);
        Circle(d, 88, 88, 8, cream);
        d.FillRect(88, 82, 1, 5, blue);
        SpriteScaled(d, outfit, pose == 1 ? 1 : 8, 100, 41, 59, 71);
    } else if (feature == 2) {
        d.FillRect(10, 38, 139, 1, lav);
        for (int x : {21, 67, 113})
            d.FillRect(x, 35, 5, 9, RGB(179, 190, 211));
        Box(d, 18, 44, 48, 53, cream, lav);
        d.FillRect(24, 49, 36, 34, RGB(219, 231, 238));
        SpriteScaled(d, 0, 5, 27, 48, 32, 38);
        Box(d, 69, 44, 46, 49, cream, lav);
        d.FillRect(74, 49, 35, 32, RGB(229, 224, 241));
        SpriteScaled(d, 1, 10, 77, 46, 30, 36);
        SpriteScaled(d, outfit, pose, 103, 44, 56, 67);
    } else if (feature == 3) {
        Box(d, 13, 34, 92, 71, RGB(238, 237, 245), RGB(158, 167, 196));
        d.FillRect(23, 47, 71, 1, lav);
        int n = 0;
        for (int x : {27, 53, 77}) {
            auto color = n++ == 0 ? blue : n == 2 ? lav : cream;
            d.FillRect(x + 3, 51, 6, 8, color);
            d.FillRect(x, 58, 15, 28, color);
            d.FillRect(x - 4, 59, 23, 7, color);
        }
        SpriteScaled(d, outfit, pose == 1 ? 1 : 10, 98, 37, 61, 74);
    } else {
        Window(d, 12, 33, 49, 37);
        d.FillRect(19, 91, 74, 6, lav);
        Box(d, 43, 76, 28, 16, RGB(176, 165, 198), RGB(176, 165, 198));
        d.FillRect(56, 56, 2, 21, RGB(119, 150, 155));
        Circle(d, 50, 62, 6, RGB(148, 181, 169));
        Circle(d, 64, 57, 7, RGB(165, 197, 175));
        Circle(d, 72, 50, 7, gold);
        SpriteScaled(d, outfit, pose == 1 ? 1 : 7, 98, 38, 60, 73);
    }
    Foot(d, "C‹ A进入 B返回 ›D");
}
void Menu(radio::Display& d, const std::string& title, const std::vector<std::string>& items,
          int selected, int outfit) {
    Base(d);
    Top(d, title);
    bool actor = outfit >= 0 && items.size() <= 4;
    if (actor) {
        Window(d, 9, 37, 50, 34);
        SpriteScaled(d, outfit, 5, 0, 32, 68, 81);
    }
    int start = selected / 4 * 4;
    for (int i = start; i < std::min<int>(start + 4, items.size()); ++i) {
        int y = 33 + (i - start) * 19;
        int x = actor ? 79 : 7;
        if (i == selected)
            Round(d, x, y, 154 - x, 19, RGB(216, 225, 239));
        Text(d, x + 5, y + 1, (i == selected ? "› " : "  ") + items[i], 14, ink, 154);
    }
    Foot(d, "C‹ A确认 B返回 ›D");
}
void Settings(radio::Display& d, int selected, bool editing, int volume, int brightness) {
    d.FillScreen(cream);
    Top(d, editing ? (selected == 0 ? "调整音量" : "调整亮度") : "悄悄设置");
    if (editing) {
        Center(d, "C减小      D增大", 36, 13, blue);
        Center(d, std::to_string(selected == 0 ? volume : brightness) + "%", 65, 26);
        Foot(d, "A保存 B取消");
    } else {
        Menu(d, "悄悄设置", {"音量", "亮度", "网络与词包", "设备信息"}, selected);
        Text(d, 142 - Width(std::to_string(volume) + "%", 13), 35, std::to_string(volume) + "%", 13,
             blue);
        Text(d, 142 - Width(std::to_string(brightness) + "%", 13), 54,
             std::to_string(brightness) + "%", 13, blue);
    }
}
void Album(radio::Display& d, int outfit, int photo) {
    Base(d);
    Top(d, "相册", std::to_string(photo + 1) + "/3");
    Box(d, 14, 33, 74, 77, cream, lav);
    d.FillRect(20, 39, 62, 59, RGB(207, 223, 236));
    SpriteScaled(d, outfit, photo == 0 ? 7 : photo == 1 ? 10 : 9, 25, 37, 52, 62);
    Text(d, 100, 51, photo == 0 ? "初见" : photo == 1 ? "出游" : "晚安", 15);
    Text(d, 94, 76, "小日子", 12, blue);
    Foot(d, "C‹ B返回 ›D");
}
void Accessory(radio::Display& d, int type, int x, int y) {
    if (!type)
        return;
    uint16_t c = type == 1 ? cream : type == 2 ? gold : RGB(224, 168, 187);
    Circle(d, x, y, 3, blue);
    Circle(d, x, y, 2, c);
    if (type == 3) {
        for (int i = -3; i <= 3; i += 3) {
            Circle(d, x + i, y, 2, c);
            Circle(d, x, y + i, 2, c);
        }
        d.DrawPixel(x, y, gold);
    } else {
        d.FillRect(x - 4, y, 9, 1, c);
        if (type == 2)
            d.FillRect(x, y - 4, 1, 9, c);
    }
}
void Decor(radio::Display& d, uint32_t flags) {
    if (flags & 1) {
        d.FillRect(139, 70, 2, 26, blue);
        d.FillRect(130, 95, 20, 3, lav);
        for (int i = 0; i < 10; ++i)
            d.FillRect(128 + i / 3, 62 + i, 24 - i * 2 / 3, 1, gold);
    }
    if (flags & 2) {
        Box(d, 8, 94, 27, 13, RGB(185, 173, 210), cream);
        Heart(d, 17, 98, cream);
    }
    if (flags & 4) {
        d.FillRect(66, 64, 2, 15, blue);
        Circle(d, 67, 60, 4, pink);
        Circle(d, 62, 64, 3, gold);
        Box(d, 60, 78, 14, 10, RGB(186, 159, 175), cream);
    }
}
void Room(radio::Display& d, int outfit, int pose) {
    Base(d);
    Window(d);
    SpriteScaled(d, outfit, pose, 43, 28, 72, 86);
}
}  // namespace house_ui
