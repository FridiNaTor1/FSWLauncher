#pragma once
// The squares of smoke, fire and dust for one picture. Making them is most of what an effect costs a picture, so the second core
// goes ahead with those of the effects that can be seen (runtime/ahead.h). What it hasn't come to is made when it is drawn.
#include <cstddef>
#include <memory>
#include <vector>

#include "fswth/effects/particles/CParticleMaterial.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroPlane.h"

namespace fswth {

class ParticleSheets {
public:
    // Of one render group. A sheet has them for all groups of its effect, in their order
    struct Group {
        const ParticleCorner *begin, *end;
    };
    using Emitters = ZeroList<CParticleEmitter *>::Node;

    static ParticleSheets &Get();
    // For the picture that begins, with the camera as it is. Until Ahead::Close no effect may change
    void Begin();
    // Stays until the next one is taken. nNumber: the effect's among those of the manager
    const Group *Take(const CParticleEffect &effect, uint32_t nNumber);
    void Draw(const Group &group, ZeroMaterial *pMaterial, const Emitters *pEmitters, int nEmitters);
    void Cleanup();

private:
    // Memory for one picture, in pieces that stay where they are
    class Room {
    public:
        void Reset() { _nPiece = _nUsed = 0; }
        void *Open(size_t nMost);
        void Close(const void *pEnd);

    private:
        struct Piece {
            std::unique_ptr<unsigned char[]> data;
            size_t size;
        };
        std::vector<Piece> _pieces;
        size_t _nPiece = 0, _nUsed = 0;
    };

    void GoAhead(uint32_t nNumber);
    bool IsSeen(const CParticleEffect &effect) const;
    static const Group *Make(const CParticleEffect &effect, const ParticleView &view, Room &room);

    // The other core's
    ParticleView _view;
    ZeroMatrix _toEye;
    ZeroPlane _planes[6];
    Room _room;
    std::vector<const Group *> _sheets;
    const ZeroList<CParticleEffect *>::Node *_pNode = nullptr;
    uint32_t _nNode = 0;

    Room _ownRoom;
    ZeroRenderDescriptor *_pDesc = nullptr;
};

}  // namespace fswth
