#pragma once
// ControllerReconnectManager (C:/FSW/FSW/Main/MissionHandler.cpp's neighbour, SLES_531.14 0x176a28..0x1772a8): when
// the controller the game reads is gone for 0.2 s, a full-screen panel asks for it back ("Please reconnect controller
// N.", menu.warnings.Controller.out0..3) and, in a single-player mission, the pause menu opens.
//   ctor 0x176a28            displaying 0, suppressed 0, port -1, the attached mask, pause enabled (+2) 1, timer 0
//   SetSupressed 0x176aa8    +0 (CScript::StartMovie / MovieDone, the level load, saving; also bonus playback and menu waits)
//   IsReallySupressed 0x176ab8  a mission movie behind any menu but OutroMovieMenu is not suppressed; the movie
//                            itself is. Check bonus overlays, then +0 and the active message box flag 0x100.
//   ControllerVerify 0x176c40   Input::SetGamepadChangeHandler's callback: the attached mask (+4)
//   Update 0x176ca0          after 0.2 s unsuppressed: the UI device's port; attached -> stop the message, timer 0,
//                            port -1; else start it (StartDisplayingMessage 0x177220: SetupPauseMenu(true) in a
//                            mission with +2 set, not online, no menu up) and remember the port
//   Render 0x176de0          the panel (four EasyScreenPolys) and the text in OCRAEXT12 with a black outline
// MissionHandler::Process 0x172d80 runs Update / Render with no menu up, ProcessMenu 0x173698 with one (so the panel
// stays over the pause menu); CNetManager's wait for a peer clears +2.
// Port: the keyboard is also port 0's pad, so port 0 counts as gone only when its controller was unplugged while the
// player was on it (fsw::pad::controllerLost; set through SetLostQuery by the desktop / Android runtime; the Vita's
// built-in controls never go). Split screen also watches player 2's port (the PAL game reads one device).
#include <cstdint>

namespace fsw::render { class DisplayList; struct FrameLayout; }

class ControllerReconnectManager {
public:
    static ControllerReconnectManager* Get();
    using LostQuery = bool (*)(int port);
    static void SetLostQuery(LostQuery query);

    void SetSupressed(bool on) { m_suppressed = on; }
    bool IsSupressed() const { return m_suppressed; }
    bool IsReallySupressed() const;
    void SetPauseEnabled(bool on) { m_pause = on; }  // +2
    void Update(float dt);
    void Render(fsw::render::DisplayList& list, const fsw::render::FrameLayout& layout) const;
    bool Displaying() const { return m_displaying; }
    int Port() const { return m_port; }
    void Reset();

private:
    void StartDisplayingMessage();
    void StopDisplayingMessage() { m_displaying = false; }
    bool m_suppressed = false;  // +0
    bool m_displaying = false;  // +1
    bool m_pause = true;        // +2
    int m_port = -1;            // +8
    float m_timer = 0;          // +0xc
};
