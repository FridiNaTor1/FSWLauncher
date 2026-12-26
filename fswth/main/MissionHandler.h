#pragma once
#include "fswth/fwd.h"
#include "fswth/main/CApplicationContext.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class MissionHandler : public CApplicationContext {
public:
    MissionHandler(const MissionHandler &) = default;
    MissionHandler();
    virtual ~MissionHandler();
    static MissionHandler &Get();
    void Pause(bool bPause);
    bool IsPaused();
    virtual void Setup() override;
    virtual void Shutdown() override;
    virtual void Restart() override;
    virtual void Update() override;
    static void ConsoleSetup();
    static void ConsoleProcess(CRC);
    void ProcessRealtime();
    void ProcessGame();
    void Render();
    void Draw(float simStep);
    void DrawOver(float simStep);
    void DrawShared();
    void RenderMenus(ZeroCamera *pCamera);
    // A picture whose draws the second core still records when the next step is due (display::IsLate) is finished in that step, before
    // anything moves
    void FinishPicture();
    MissionHandler &operator=(const MissionHandler &) = default;

    bool _bPaused;
    int _nFrames;
    bool _bUnfinished = false;
};

void calcHiResMatrix(ZeroMatrix *lpMtx, float bottom, float top, float left, float right, float nearPlane,
        float farPlane, int32_t pos);

extern int g_nMoviePrevFrame;
// For tests: while the game moves on its camera is half turned round, up and far away, and back for the player and the
// picture. The state may only follow from the commands, as every player and every machine sees something else
extern bool g_bLookAway;
extern bool (*g_pDraws)(int step);  // for tests too: which steps have a picture, the state has to be the same
extern local_players::PerPlayer<bool> g_bDoNotUseCameraDT;

}  // namespace fswth
