#pragma once
// A picture recorded by two threads (runtime/picture.h, `two_lists`). Most of the game's time for a picture goes into the passes over
// the things that were submitted. These are one job for the second core: it has a video of its own for it, set as the game's one
// is, and a list of its own (gpu::Device::Split). Beside it the game's thread goes through the same passes and draws what draws
// itself (the sky, smoke, leaves, water, marks), and then its interface. The game stands still until both are through, or until the
// game's thread is and a step is due (GoOn).
//
// - Each draws what is in the buckets of its video (Split shares them out), and both set all states.
// - The picture is cut into turns. In each come first the draws of the second one, then those of the game's thread; both say
//   themselves where the next turn begins, and there are as many for both.
// - What is known from earlier pictures (XBKnownDraws) and what stands (StandingScene) is for the second one meanwhile.
// - If nobody has begun the job by the time somebody waits for it, the game's thread does it, with the same video and into the same
//   list. So the picture doesn't hang on who does it, nor on when.
#include <vector>

#include "fswth/fwd.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/runtime/beside.h"
#include "fswth/runtime/drawn_beside.h"

namespace fswth {

class XBTwoLists {
public:
    static XBTwoLists &Get() {
        static XBTwoLists *s_pLists = new XBTwoLists;  // never goes: a thing with a mark can go later than anything else
        return *s_pLists;
    }
    // Whoever draws a picture allows it, and calls Join before the game goes on, or GoOn
    void Allow(bool bAllowed) { _bAllowed = bAllowed; }
    bool CanSplit() const;
    // From here on two draw: `work` is what the second one does. Whether there is a second core for it or not, it is done with the
    // second video, and all that is drawn until Join is in the order of the turns. Then follows `after`
    void Split(XBVideo &Video, void (*pWork)(void *), void (*pAfter)(void *), void *pData);
    // What `work` draws with the second video is seen by nobody: what is left of it is what is known of its draws. The buckets are empty
    void DrawUnseen(XBVideo &Video, void (*pWork)(void *), void *pData);
    // The calling one's next turn begins
    static void NextTurn();
    // Both are through, and the picture is whole. Without a Split: nothing
    void Join();
    static bool IsSplit() { return s_bSplit; }
    // The next step begins while the second one is still busy; Join comes before anything is drawn again. What goes in the game goes at
    // once from here on, for the game may ask after it: then that one has to be through as well
    void GoOn() { _bGoesOn = drawn_beside::g_bOn = s_bSplit; }
    // It is no use to wait for it
    bool IsThrough() { return !s_bSplit || _bDone || !_bOffered || _Beside.IsThrough(); }
    // Before the game's thread changes what the second one may look at: from here on that one is through
    static void Settle() {
        if (s_bSplit)
            Get().SettleNow();
    }
    // Something goes for good while two draw. False: now
    bool GoesLater(ZeroUnknown &Thing);
    void SettleNow();
    // With --check-draws and in a debug build: what the second one reads of the game is noted before it begins, and read again where
    // it is settled or joined. What was changed in between, by somebody who didn't call drawn_beside::Settle first, is told and is a
    // fault. (Then every picture is finished as late as it may be)
    bool ChecksReads() const;
    bool Report() const;  // false: there was one

private:
    struct Read {
        ZeroObject *pObject;
        const ZeroMesh *pMesh;
        int nPrim;
        uint32_t nPlace, nState, nMaterial;
    };

    void Finish();
    void Work();
    void KeepLights();
    void NoteReads();
    static Read Look(ZeroObject &Object, const ZeroMesh *pMesh, int nPrim);
    void CheckReads();

    inline static bool s_bSplit = false;  // changes only while the second one has nothing to do
    Beside _Beside;
    XBVideo *_pFirst = nullptr, *_pSecond = nullptr;
    void (*_pWork)(void *) = nullptr, (*_pAfter)(void *) = nullptr;
    void *_pData = nullptr;
    bool _bAllowed = false, _bOffered = false, _bDone = false, _bGoesOn = false;
    std::vector<ZeroUnknown *> _Going;
    std::vector<const ZeroPointLight *> _LightsWere;
    std::vector<ZeroPointLight> _Lights;  // the second one's own: in the next step they burn on, move or go out
    std::vector<Read> _Reads;
    struct {
        uint32_t pictures = 0, alone = 0, early = 0, checked = 0, changed = 0;
        double waited = 0;  // milliseconds
    } _Count;
};

}  // namespace fswth
