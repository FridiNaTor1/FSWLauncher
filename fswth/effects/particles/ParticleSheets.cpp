#include "fswth/effects/particles/ParticleSheets.h"

#include <algorithm>
#include <cstring>

#include "engine/once.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/runtime/ahead.h"
#include "fswth/runtime/picture.h"
#include "render/gpu.h"

namespace fswth {

ParticleSheets &ParticleSheets::Get() {
    return fsw::Once([]() -> auto & {
        static ParticleSheets sheets;
        return sheets;
    });
}

void *ParticleSheets::Room::Open(size_t nMost) {
    static constexpr size_t PIECE = 64 * 1024;
    for (; _nPiece < _pieces.size() && _nUsed + nMost > _pieces[_nPiece].size; _nPiece++)
        _nUsed = 0;
    if (_nPiece == _pieces.size()) {
        const size_t size = std::max(PIECE, nMost);
        _pieces.push_back({std::make_unique_for_overwrite<unsigned char[]>(size), size});
        _nUsed = 0;
    }
    return _pieces[_nPiece].data.get() + _nUsed;
}

void ParticleSheets::Room::Close(const void *pEnd) {
    static constexpr size_t ALIGN = 16;
    _nUsed = static_cast<size_t>(static_cast<const unsigned char *>(pEnd) - _pieces[_nPiece].data.get() + ALIGN - 1) & ~(ALIGN - 1);
}

void ParticleSheets::Begin() {
    CParticleManager &manager = CParticleManager::Get();
    const auto count = static_cast<uint32_t>(manager._kEffects.GetCount() + manager._kPhysicalEffects.GetCount());
    if (!picture::g_Options.ahead || !count || fsw::gpu::Get().Following())
        return;
    Ahead::Get().Close();
    const ZeroVideo &video = *ZeroVideo::GetVideo();
    _view = ParticleView::Now();
    _toEye = video._mViewMatrix;
    std::copy_n(video._pCamera->viewVolume, std::size(_planes), _planes);
    _room.Reset();
    _sheets.assign(count, nullptr);
    _pNode = manager._kEffects.GetCount() ? manager._kEffects.GetFirst() : manager._kPhysicalEffects.GetFirst();
    _nNode = 0;
    Ahead::Get().Open(Ahead::SHEETS, [](void *self, uint32_t n) { static_cast<ParticleSheets *>(self)->GoAhead(n); }, this, count);
}

void ParticleSheets::GoAhead(uint32_t nNumber) {
    for (; _nNode < nNumber; _nNode++)
        if (!(_pNode = _pNode->next))
            _pNode = CParticleManager::Get()._kPhysicalEffects.GetFirst();
    const CParticleEffect &effect = *_pNode->info;
    if (IsSeen(effect))
        _sheets[nNumber] = Make(effect, _view, _room);
}

// As CParticleEffect::Render finds it. That one's picture has a near plane of its own: an effect which only it sees is made there
bool ParticleSheets::IsSeen(const CParticleEffect &effect) const {
    if (!effect._kRenderEmitters.GetCount())
        return false;
    ZeroMatrix matrix = effect._WorldMtx;
    const ZeroVector3 centre = effect.GetSpherePosition();
    matrix.posit___.Set(centre.x, centre.y, centre.z, 1.0f);
    matrix = matrix * _toEye;
    const ZeroSphere &box = effect._LocalMtx;
    return box.LeftTest(matrix, _planes) >= 0 && box.RightTest(matrix, _planes) >= 0 && box.BottomTest(matrix, _planes) >= 0 &&
           box.TopTest(matrix, _planes) >= 0 && box.FrontTest(matrix, _planes) >= 0 && box.RearTest(matrix, _planes) >= 0;
}

const ParticleSheets::Group *ParticleSheets::Make(const CParticleEffect &effect, const ParticleView &view, Room &room) {
    size_t count = 0;
    for (const auto *group = effect._pRenderGroups; group; group = group->_pNext)
        count++;
    auto *const groups = static_cast<Group *>(room.Open(count * sizeof(Group)));
    room.Close(groups + count);
    Group *made = groups;
    const Emitters *emitter = effect._kRenderEmitters.GetFirst();
    for (const auto *group = effect._pRenderGroups; group; group = group->_pNext, made++) {
        int most = 0;
        const Emitters *next = emitter;
        for (int i = 0; i < group->_nEmitters; i++, next = next->next)
            most += next->info->GetParticleCount();
        auto *const begin = static_cast<ParticleCorner *>(
                room.Open(static_cast<size_t>(most) * CParticleRenderer::MOST_CORNERS * sizeof(ParticleCorner)));
        ParticleCorner *end = begin;
        for (; emitter != next; emitter = emitter->next)
            end = group->_pRenderer->AddQuads(*emitter->info, effect._WorldMtx, view, end);
        room.Close(end);
        *made = {begin, end};
    }
    return groups;
}

const ParticleSheets::Group *ParticleSheets::Take(const CParticleEffect &effect, uint32_t nNumber) {
    const ParticleView view = ParticleView::Now();
    if (Ahead::Get().Take(Ahead::SHEETS, nNumber) && _sheets[nNumber] && !std::memcmp(&view, &_view, sizeof view))
        return _sheets[nNumber];
    _ownRoom.Reset();
    return Make(effect, view, _ownRoom);
}

void ParticleSheets::Draw(const Group &group, ZeroMaterial *pMaterial, const Emitters *pEmitters, int nEmitters) {
    if (group.begin == group.end || !pMaterial)
        return;
    ZeroVideo &video = *ZeroVideo::GetVideo();
    if (!_pDesc) {
        _pDesc = new ZeroRenderDescriptor();
        _pDesc->format = ParticleCorner::FORMAT;
        _pDesc->_Codec = ParticleCorner::CODEC;
        _pDesc->primitive = ZERO_PRIMITIVE_QUADLIST;
        _pDesc->cookie = video.CreateCookie();
    }
    static_cast<XBRenderCookie *>(_pDesc->cookie)->Lend(*_pDesc, group.begin, static_cast<int>(group.end - group.begin));
    if (fsw::gpu::Get().Following()) {
        XBRenderCookie &cookie = XBRenderCookie::BeginElements(*_pDesc, 4);
        for (; nEmitters-- > 0; pEmitters = pEmitters->next)
            for (const CParticle *particle = pEmitters->info->_pFirstParticle; particle; particle = particle->_pNext)
                cookie.AddElement(pEmitters->info, static_cast<uint32_t>(particle->_lIndex));
    }
    video.Render(*_pDesc, pMaterial);
}

void ParticleSheets::Cleanup() {
    delete _pDesc;
    _pDesc = nullptr;
}

}  // namespace fswth
