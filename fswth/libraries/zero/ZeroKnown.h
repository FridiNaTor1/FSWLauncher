#pragma once
#include <cstdint>

namespace fswth {

// On whatever draws are made from that are kept for later pictures (XBKnownDraws): textures, materials, buffers. When it
// changes, is written over or goes, the draws made until then are not taken again.
class KnownMark {
public:
    KnownMark() = default;
    KnownMark(const KnownMark &) {}
    KnownMark &operator=(const KnownMark &) { return Change(), *this; }
    ~KnownMark() { Change(); }
    void Set(bool bStands = false) { _bSet = true, _bStands |= bStands; }
    void Change() {
        if (!_bSet)
            return;
        _bSet = _bStands = false;
        _nChanges += _nChanges < OFTEN;
        Forget();
    }
    // What changes again and again isn't worth it: each time all would be made anew
    bool ChangesOften() const { return _nChanges == OFTEN; }
    bool IsSet() const { return _bSet; }
    bool Stands() const { return _bStands; }  // what stands still has draws of its own of it (StandingScene)
    // Whoever kept draws made from it forgets just these: then it can go
    void Leave() { _bSet = false; }
    static void Forget();
    static uint32_t Version() { return s_nVersion; }

private:
    static constexpr uint8_t OFTEN = 4;
    bool _bSet = false, _bStands = false;
    uint8_t _nChanges = 0;
    inline static uint32_t s_nVersion = 1;
};

// The same on the meshes of what stands still (StandingScene). They go more often, with whatever breaks: then only these things
// are looked at again, and all draws stay known.
class StandingMark {
public:
    StandingMark() = default;
    StandingMark(const StandingMark &) {}
    StandingMark &operator=(const StandingMark &) { return Change(), *this; }
    ~StandingMark() { Change(); }
    void Set() { _bSet = true; }
    void Change() {
        s_nVersion += _bSet;
        _bSet = _bMeasured = false;
    }
    static uint32_t Version() { return s_nVersion; }
    // The level's boxes and walls were made of this mesh, and it is the same still (occlusion::AddLevel)
    void SetMeasured() { _bMeasured = true; }
    bool IsMeasured() const { return _bMeasured; }

private:
    bool _bSet = false, _bMeasured = false;
    inline static uint32_t s_nVersion = 1;
};

}  // namespace fswth
