#include "platform/typing.h"

#include <algorithm>

namespace fsw::input {

bool PrintingKey(int s) {
    // (SDL scancodes = USB HID usages: 40 Return, 41 Escape, 43 Tab and 88 the keypad's Enter are none)
    return (s >= 4 && s <= 39) || s == 42 || (s >= 44 && s <= 56) || (s >= 84 && s <= 87) || (s >= 89 && s <= 100) ||
           s == 103 || (s >= 133 && s <= 152);
}

void Typing::wipe() {
    std::fill(m_text.begin(), m_text.end(), U'\0');  // (it may have been a password)
    m_text.clear();
}

void Typing::field(uint32_t id, const KbmState& held) {
    if (id == m_field) return;
    if (m_field)
        for (int s = 0; s < 512; ++s)
            if (held.key(s) && PrintingKey(s)) m_closers.setKey(s, true);
    m_openers = id ? held : KbmState{};
    m_field = id;
    wipe();
}

void Typing::down(int scancode, bool repeat) {
    m_last = scancode;
    if (!repeat) up(scancode);
    if (active() && scancode == 42 && !m_openers.key(scancode)) m_text += kBackspace;
}

void Typing::up(int scancode) {
    m_openers.setKey(scancode, false);
    m_closers.setKey(scancode, false);
}

void Typing::focusLost() { m_openers = m_closers = {}; }

void Typing::append(std::string_view utf8, size_t limit) {
    for (size_t i = 0; i < utf8.size() && limit; --limit) {
        const auto lead = uint8_t(utf8[i++]);
        const int more = lead < 0x80 ? 0 : (lead & 0xe0) == 0xc0 ? 1 : (lead & 0xf0) == 0xe0 ? 2 : (lead & 0xf8) == 0xf0 ? 3 : -1;
        if (more < 0) continue;
        char32_t c = more ? lead & (0x3f >> more) : lead;
        int n = 0;
        for (; n < more && i < utf8.size() && (uint8_t(utf8[i]) & 0xc0) == 0x80; ++n) c = c << 6 | (uint8_t(utf8[i++]) & 0x3f);
        if (n < more) continue;
        if (c == U'\n' || c == U'\r') return;
        if (c >= U' ' && c != 0x7f) m_text += c;
    }
}

void Typing::text(std::string_view utf8) {
    if (active() && !m_openers.key(m_last)) append(utf8, 256);
}

void Typing::paste(std::string_view utf8) {
    if (active()) append(utf8, 256);
}

void Typing::hide(KbmState& keys) const {
    for (int s = 0; s < 512; ++s)
        if (m_closers.key(s) || (active() && PrintingKey(s))) keys.setKey(s, false);
}

std::u32string Typing::take() {
    auto text = m_text;
    wipe();
    return text;
}

}  // namespace fsw::input
