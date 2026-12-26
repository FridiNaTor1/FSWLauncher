#pragma once
// QoL: typing on a keyboard into a menu's text field (ui/ui_kbm.h). Pure code (no SDL): pad.h feeds it the key and
// text events, which come from the system with its keyboard layout, dead keys and input methods.
//
// While a field is open the keys that print something, Space and Backspace belong to it: they are not in the input
// frame, so they are no shortcuts, no keyboard pad and in no recording. A key that was down when the field opened types
// nothing until it is pressed again, and one still down when it closes does nothing until it is let go.
#include <cstdint>
#include <string>
#include <string_view>

#include "platform/input_frame.h"

namespace fsw::input {

bool PrintingKey(int scancode);  // letters, digits, signs, the keypad's, Space and Backspace

class Typing {
public:
    static constexpr char32_t kBackspace = U'\b';

    // The field that takes the text (0: none), before a frame's events. `held`: the keys down now.
    void field(uint32_t id, const KbmState& held);
    bool active() const { return m_field != 0; }

    void down(int scancode, bool repeat);
    void up(int scancode);
    void text(std::string_view utf8);   // what the system made of the last key
    void paste(std::string_view utf8);  // the first line, control characters left out
    void focusLost();

    void hide(KbmState& keys) const;    // takes the field's keys out of a frame
    std::u32string take();              // the text since the last call, kBackspace among it

private:
    void append(std::string_view utf8, size_t limit);
    void wipe();
    uint32_t m_field = 0;
    int m_last = 0;
    KbmState m_openers, m_closers;  // keys only
    std::u32string m_text;
};

}  // namespace fsw::input
