#pragma once
#include "platform/input_frame.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace fsw::vita {
// QoL (owner 2026-12-17): the handheld's touch panels stand in for the PS2 buttons it lacks.
//   - R2 (GPS) and L2 (Report): the GPS and REPORT icons in the front screen's top corners, shown only where the HUD
//     takes them (ui/vita_touch.h).
//   - L3 (the movement cursor's Facing toggle): a tap anywhere on the rear panel, only in move mode.
//   - R3 (reorient, the same order as a Cross tap): not on the handheld.
// Both are switchable in Options > Touch controls (fsw.ini [controls] touch_icons / rear_facing), on by default.
struct TouchOptions {
    bool icons = true;
    bool rearFacing = true;
};
inline TouchOptions touchOptions;

// A contact on a panel: its id (stable while the finger stays) and its position in the panel's own units, 0..1.
struct Contact {
    int id = 0;
    float x = 0, y = 0;
};
struct Panel {
    static constexpr unsigned kMax = 8;  // SCE_TOUCH_MAX_REPORT
    std::array<Contact, kMax> contact{};
    unsigned count = 0;
    void add(int id, float x, float y) {
        if (count < kMax) contact[count++] = {id, x, y};
    }
};
struct Touches {
    Panel front, rear;
};

// The rear panel's tap. The whole panel counts (notes/VITA.md "Touch controls"): no half to find blind, either
// hand's fingers reach it. What makes it safe to hold the console is what counts as a tap, not where:
//   - only a finger that went down while the tap means something (`armed`, move mode) and lifts while it still does;
//   - down and up within kTapMs, moving less than kTapTravel of the panel;
//   - alone: a finger that went down while another fresh (shorter than kTapMs) finger was down spoils both (a grip
//     shift touches with several fingers at once). Fingers that rest on the panel are never fresh, so they do not.
class RearTap {
public:
    static constexpr uint32_t kTapMs = 300;
    static constexpr float kTapTravel = 0.06f;

    // One poll at `nowMs`: the panel's contacts. True when a tap ended in this poll.
    bool update(const Panel& rear, uint32_t nowMs, bool armed) {
        bool tapped = false;
        // lifted fingers
        for (unsigned i = 0; i < count_;) {
            Finger& f = fingers_[i];
            bool still = false;
            for (unsigned c = 0; c < rear.count; ++c) still |= rear.contact[c].id == f.id;
            if (still) {
                ++i;
                continue;
            }
            if (f.armed && armed && !f.spoiled && nowMs - f.downMs <= kTapMs) tapped = true;
            fingers_[i] = fingers_[--count_];
        }
        for (unsigned c = 0; c < rear.count; ++c) {
            const Contact& t = rear.contact[c];
            Finger* f = find(t.id);
            if (!f) {
                if (count_ == fingers_.size()) continue;
                f = &fingers_[count_++];
                *f = {t.id, t.x, t.y, nowMs, armed, false};
                for (unsigned o = 0; o + 1 < count_; ++o)
                    if (nowMs - fingers_[o].downMs <= kTapMs) fingers_[o].spoiled = f->spoiled = true;
            }
            const float dx = t.x - f->x0, dy = t.y - f->y0;
            if (dx * dx + dy * dy > kTapTravel * kTapTravel) f->spoiled = true;
        }
        return tapped;
    }
    void reset() { count_ = 0; }

private:
    struct Finger {
        int id;
        float x0, y0;
        uint32_t downMs;
        bool armed, spoiled;
    };
    Finger* find(int id) {
        for (unsigned i = 0; i < count_; ++i)
            if (fingers_[i].id == id) return &fingers_[i];
        return nullptr;
    }
    std::array<Finger, Panel::kMax> fingers_{};
    unsigned count_ = 0;
};

// A button on the front screen. Its size and place are the same in both games: 52 pixels (about 6 mm on the
// handheld's screen), 6 pixels from the edges, in the corners outside the 4:3 HUD.
struct TouchIcon {
    static constexpr float kScreenW = 960, kScreenH = 544;
    static constexpr float kRadius = 26, kMargin = 6;
    bool shown = false;
    bool pressed = false;  // a finger holds it (or a quick tap's highlight still shows)
    bool lit = false;      // its state is on
    uint16_t bit = 0;
    float x = 0, y = 0, r = 0;  // screen pixels
};

// A finger that goes down on an icon holds its button until it lifts, as the pad's button would; the icon lights
// while pressed and for a moment after a quick tap.
template <size_t N>
class TouchIcons {
public:
    static constexpr float kHitScale = 1.25f;  // a finger may land a little outside the drawn disc
    static constexpr uint32_t kFlashMs = 150;  // a quick tap's highlight

    // One poll at `nowMs` with the icons where they are now. Returns the held buttons' bits.
    uint16_t update(const std::array<TouchIcon, N>& placed, const Panel& front, uint32_t nowMs) {
        uint16_t bits = 0;
        for (size_t i = 0; i < N; ++i) {
            TouchIcon& icon = icons_[i];
            const bool was = finger_[i] >= 0;
            icon = placed[i];
            int holder = -1;
            for (unsigned c = 0; icon.shown && c < front.count; ++c) {
                const Contact& t = front.contact[c];
                if (t.id != finger_[i] && seen(t.id)) continue;  // only a finger that went down here
                const float dx = t.x * TouchIcon::kScreenW - icon.x, dy = t.y * TouchIcon::kScreenH - icon.y;
                // a held finger keeps the icon while it stays near (twice the radius); a new one must land on it
                const float reach = icon.r * (t.id == finger_[i] ? 2.0f : kHitScale);
                if (dx * dx + dy * dy <= reach * reach) {
                    holder = t.id;
                    break;
                }
            }
            finger_[i] = holder;
            if (was && holder < 0) releasedMs_[i] = nowMs, flash_[i] = true;
            if (!icon.shown || (flash_[i] && nowMs - releasedMs_[i] > kFlashMs)) flash_[i] = false;
            icon.pressed = holder >= 0 || flash_[i];
            if (holder >= 0) bits |= icon.bit;
        }
        seenCount_ = 0;
        for (unsigned c = 0; c < front.count; ++c) seen_[seenCount_++] = front.contact[c].id;
        return bits;
    }
    void reset() {
        finger_ = none();
        flash_ = {};
        seenCount_ = 0;
        for (TouchIcon& icon : icons_) icon.pressed = false;
    }
    const std::array<TouchIcon, N>& icons() const { return icons_; }

private:
    static std::array<int, N> none() {
        std::array<int, N> out;
        out.fill(-1);
        return out;
    }
    bool seen(int id) const {
        for (unsigned i = 0; i < seenCount_; ++i)
            if (seen_[i] == id) return true;
        return false;
    }
    std::array<TouchIcon, N> icons_{};
    std::array<int, N> finger_ = none();       // the contact holding each icon
    std::array<uint32_t, N> releasedMs_{};     // its last release (the tap highlight)
    std::array<bool, N> flash_{};
    std::array<int, Panel::kMax> seen_{};      // last poll's contacts (new ones may press)
    unsigned seenCount_ = 0;
};

// A rear tap as a button's press and release
class RearButton {
public:
    static constexpr int kPulseFrames = 2;  // it is held for this many polls
    bool update(const Panel& rear, uint32_t nowMs, bool armed) {
        if (tap_.update(rear, nowMs, armed)) pulse_ = kPulseFrames;
        if (!armed) pulse_ = 0;
        return pulse_ > 0 && pulse_--;
    }
    void reset() { tap_.reset(), pulse_ = 0; }

private:
    RearTap tap_;
    int pulse_ = 0;
};

// Where the handheld puts a pad button that it does not have: the rear panel (L3), the GPS icon (R2), the REPORT
// icon (L2); None for the others (and for a stand-in the player switched off).
enum class TouchPlace { None, Rear, Gps, Report };
inline TouchPlace touchPlace(uint16_t bit, const TouchOptions& options = touchOptions) {
    switch (bit) {
    case input::kL3: return options.rearFacing ? TouchPlace::Rear : TouchPlace::None;
    case input::kR2: return options.icons ? TouchPlace::Gps : TouchPlace::None;
    case input::kL2: return options.icons ? TouchPlace::Report : TouchPlace::None;
    default: return TouchPlace::None;
    }
}

// The Vita's English name of a pad button (input_frame.h bits) as the text's button tokens use it ("press the GPS
// icon"): its own L / R / Start / Select and the touch stand-ins; null for the face buttons, D-pad and sticks (the
// PlayStation names).
inline const char* buttonName(uint16_t bit, const TouchOptions& options = touchOptions) {
    switch (touchPlace(bit, options)) {
    case TouchPlace::Rear: return "the rear touchpad";
    case TouchPlace::Gps: return "the GPS icon";
    case TouchPlace::Report: return "the Report icon";
    case TouchPlace::None: break;
    }
    switch (bit) {
    case input::kL1: return "L";
    case input::kR1: return "R";
    case input::kStart: return "Start";
    case input::kSelect: return "Select";
    default: return nullptr;
    }
}
// dev (a trace's fsw.ini [trace] touch): scripted contacts for the Vita3K checks, through the same mapping as the
// panels. Entries `<VBlank> <f|r> <x> <y> [<frames>]` separated by ';': a finger from that VBlank (the route's
// numbering, moved like the route by its Mission anchor) for <frames> VBlanks (default 4); front x / y in screen
// pixels (960 x 544), rear in 0..1 of the panel.
struct TouchScript {
    struct Entry {
        uint32_t from, frames;
        bool rear;
        float x, y;
    };
    std::vector<Entry> entries;
    int32_t shift = 0;

    bool parse(const std::string& text) {
        entries.clear();
        size_t pos = 0;
        while (pos <= text.size()) {
            size_t end = text.find(';', pos);
            if (end == std::string::npos) end = text.size();
            const std::string item = text.substr(pos, end - pos);
            pos = end + 1;
            unsigned from = 0, frames = 4;
            char panel = 0;
            float x = 0, y = 0;
            const int n = std::sscanf(item.c_str(), " %u %c %f %f %u", &from, &panel, &x, &y, &frames);
            if (n == EOF || (n <= 0 && item.find_first_not_of(" \t") == std::string::npos)) continue;
            if (n < 4 || (panel != 'f' && panel != 'r') || !frames) return false;
            const bool rear = panel == 'r';
            if (!rear) x /= 960.0f, y /= 544.0f;
            entries.push_back({from, frames, rear, x, y});
        }
        return true;
    }
    Touches at(uint32_t vblank) const {
        Touches t;
        for (size_t i = 0; i < entries.size(); ++i) {
            const Entry& e = entries[i];
            const int64_t start = int64_t(e.from) + shift;
            if (int64_t(vblank) < start || int64_t(vblank) >= start + e.frames) continue;
            (e.rear ? t.rear : t.front).add(int(100 + i), e.x, e.y);
        }
        return t;
    }
};
}
