#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <span>
#include <typeinfo>
#include <utility>

#include "engine/platform/log.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/small_blocks.h"
#include "render/gpu.h"

namespace fswth {

using Second = fsw::gpu::Device::Second;

// The water and the clouds of smoke in a box read what the ones before them have drawn
static constexpr size_t OWN_BUCKETS[] = {9, 10};

bool drawn_beside::g_bOn;

void drawn_beside::SettleNow() {
    XBTwoLists::Get().SettleNow();
}

bool GoesLater(ZeroUnknown &Thing) {
    return XBTwoLists::IsSplit() && XBTwoLists::Get().GoesLater(Thing);
}

void XBTwoLists::SettleNow() {
    if (Second::IsThis())
        return;
    _Count.early += !_bDone;
    CheckReads();
    Finish();
    drawn_beside::g_bOn = false;
}

bool XBTwoLists::GoesLater(ZeroUnknown &Thing) {
    if (Second::IsThis())
        return false;
    if (_bGoesOn) {
        SettleNow();
        return false;
    }
    _Going.push_back(&Thing);
    return true;
}

bool XBTwoLists::CanSplit() const {
    return _bAllowed && !s_bSplit && picture::g_Options.twoLists && !fsw::gpu::Get().Following() && local_players::Count() == 1;
}

// What is in them. (A video doesn't copy it)
static void Swap(ZeroBucket &a, ZeroBucket &b) {
    std::swap(a._Keys._pArray, b._Keys._pArray);
    std::swap(a._Keys._Count, b._Keys._Count);
    std::swap(a._Keys._Capacity, b._Keys._Capacity);
    std::swap(a._nCame, b._nCame);
}

void XBTwoLists::Split(XBVideo &Video, void (*pWork)(void *), void (*pAfter)(void *), void *pData) {
    if (!_pSecond)
        _pSecond = XBVideo::MakeSecond();
    XBKnownDraws &known = XBKnownDraws::Get();
    known.Leave(Video);
    XBVideo &second = *_pSecond;
    second = Video;
    second.KeepMoment();
    std::copy_n(Video._Lighting.begin(), Video._nMostLighting + 1, second._Lighting.begin());
    KeepLights();
    for (size_t i = 0; i < Video._Buckets.size(); i++) {
        ZeroBucket &from = Video._Buckets[i], &to = second._Buckets[i];
        if (std::ranges::count(OWN_BUCKETS, i))
            continue;
        Swap(from, to);
        if (!std::exchange(from._bCallbacks, false))
            continue;
        // What draws itself comes back, in its order
        short rest = 0;
        for (short n = 0; n < to.GetCount(); n++)
            if (to[n]._nPrim < 0)
                from._Keys.Add(to._Keys[n]);
            else
                to._Keys[rest++] = to._Keys[n];
        to._Keys._Count = rest;
    }
    known.NewList();
    second._pKnown = &known;
    Video._pKnown = &XBKnownDraws::GetNone();
    second._State.BeginList(Video.GetTargets());
    Video.GetDrawState().NewTurn();
    _pFirst = &Video;
    _pWork = pWork, _pAfter = pAfter, _pData = pData;
    _bDone = _bGoesOn = false;
    s_bSplit = true;
    _Count.pictures++;
    if (ChecksReads())
        NoteReads();
    fsw::gpu::Get().Split();
    _bOffered = _Beside.Offer([](void *self) { static_cast<XBTwoLists *>(self)->Work(); }, this);
    if (known._bCheck)  // both look at what is known
        Finish();
}

void XBTwoLists::DrawUnseen(XBVideo &Video, void (*pWork)(void *), void *pData) {
    if (!_pSecond)
        _pSecond = XBVideo::MakeSecond();
    XBKnownDraws &known = XBKnownDraws::Get();
    known.Leave(Video);
    XBVideo &second = *_pSecond;
    second = Video;
    std::copy_n(Video._Lighting.begin(), Video._nMostLighting + 1, second._Lighting.begin());
    for (size_t i = 0; i < Video._Buckets.size(); i++) {
        ZeroBucket &from = Video._Buckets[i], &to = second._Buckets[i];
        Swap(from, to);
        if (!std::exchange(from._bCallbacks, false))
            continue;
        // What draws itself would do more than that
        short rest = 0;
        for (short n = 0; n < to.GetCount(); n++)
            if (to[n]._nPrim >= 0)
                to._Keys[rest++] = to._Keys[n];
        to._Keys._Count = rest;
    }
    known.NewList();
    second._pKnown = &known;
    second._State.BeginList(Video.GetTargets());
    XBKnownDraws::s_bUnseen = true;
    fsw::gpu::Get().BeginUnseen();
    {
        const Second thread;
        pWork(pData);
    }
    fsw::gpu::Get().EndUnseen();
    XBKnownDraws::s_bUnseen = false;
    known.Leave(second);
    for (ZeroBucket &bucket : second._Buckets)
        bucket.Clear(true);
    // The places of its constants were in that list
    known.NewSun(Video._SunColor);
    known.NewList();
    Video.GetDrawState().SetTouched();
}

void XBTwoLists::Work() {
    small_blocks::Open();
    const Second second;
    _pWork(_pData);
}

void XBTwoLists::Finish() {
    if (_bDone || Second::IsThis())
        return;
    _bDone = true;
    const auto start = std::chrono::steady_clock::now();
    if (!_bOffered || _Beside.TakeBack()) {
        Work();
        _Count.alone++;
    } else {
        _Count.waited += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
}

bool XBTwoLists::Report() const {
    if (_Count.pictures)
        fsw::log::print("two lists: %u pictures, in %u of them nobody else had begun; waited %.2f ms a picture; settled early %u times", _Count.pictures,
                _Count.alone, _Count.waited / _Count.pictures, _Count.early);
    if (_Count.checked)
        fsw::log::print("two lists: %u things looked at again, %u of them changed while the second core may read them", _Count.checked, _Count.changed);
    return !_Count.changed;
}

// Each light once, so that groups with the same ones still are the same (XBKnownDraws::PlaceLights)
void XBTwoLists::KeepLights() {
    constexpr size_t FIRST = 3;  // of a picture (ZeroVideo::SubmitLighting)
    const size_t end = _pSecond->_nPictureLighting + size_t{1};
    const std::span groups(_pSecond->_Lighting.data() + FIRST, end > FIRST ? end - FIRST : 0);
    const auto find = [&](const ZeroPointLight *light) { return std::ranges::find(_LightsWere, light) - _LightsWere.begin(); };
    _LightsWere.clear();
    _Lights.clear();
    for (const ZeroLighting &group : groups)
        for (int i = 0; i < group._nLights; i++)
            if (find(group._pLights[i]) == std::ssize(_LightsWere)) {
                _LightsWere.push_back(group._pLights[i]);
                _Lights.push_back(*group._pLights[i]);
            }
    for (ZeroLighting &group : groups)
        for (int i = 0; i < group._nLights; i++)
            group._pLights[i] = &_Lights[static_cast<size_t>(find(group._pLights[i]))];
}

bool XBTwoLists::ChecksReads() const {
#ifdef NDEBUG
    return XBKnownDraws::Get()._bCheck;
#else
    return true;
#endif
}

XBTwoLists::Read XBTwoLists::Look(ZeroObject &Object, const ZeroMesh *pMesh, int nPrim) {
    const auto sum = [](uint32_t n, const void *data, size_t size) {
        for (const uint8_t byte : std::span(static_cast<const uint8_t *>(data), size))
            n = (n ^ byte) * 0x01000193u;
        return n;
    };
    // For the game's own thread alone
    constexpr uint32_t NOTES = ZeroObject::FLAGS_KEPT | ZeroObject::FLAG_SETTLED | ZeroObject::FLAG_BODILESS | ZeroObject::FLAG_BOUND_DIRTY |
            ZeroObject::FLAG_HIDDEN_CHANGED | ZeroObject::FLAG_SKIPPED;
    const uint32_t state = Object._Flags & ~NOTES;
    Read read{&Object, pMesh, nPrim, sum(0, &Object._WorldMtx, sizeof Object._WorldMtx), sum(0, &state, sizeof state), 0};
    read.nPlace = sum(sum(read.nPlace, &Object._LocalMtx.size, sizeof Object._LocalMtx.size), &Object._LocalMtx.offset, sizeof Object._LocalMtx.offset);
    if (Object._pMesh != pMesh) {
        read.nState = ~read.nState;
        return read;
    }
    const auto &material = static_cast<const XBMaterial &>(*pMesh->_paMaterials[nPrim]);
    const auto *from = reinterpret_cast<const uint8_t *>(&material._pStateGroups);
    read.nMaterial = sum(sum(0, from, static_cast<size_t>(reinterpret_cast<const uint8_t *>(&material._Known) - from)),
            &material._ShaderGroup._lpShaders, sizeof material._ShaderGroup._lpShaders);
    return read;
}

void XBTwoLists::NoteReads() {
    _Reads.clear();
    for (ZeroBucket &bucket : _pSecond->_Buckets)
        for (short n = 0; n < bucket.GetCount(); n++)
            if (const ZeroRenderItem &item = bucket[n]; item._nPrim >= 0)
                _Reads.push_back(Look(*item._pObject, item._pObject->_pMesh, item._nPrim));
}

void XBTwoLists::CheckReads() {
    for (const Read &was : std::exchange(_Reads, {})) {
        const Read is = Look(*was.pObject, was.pMesh, was.nPrim);
        _Count.checked++;
        if (was.nPlace == is.nPlace && was.nState == is.nState && was.nMaterial == is.nMaterial)
            continue;
        if (_Count.changed++ < 20)
            fsw::log::print("two lists: %s %08x, part %d: its%s%s%s changed while the second core may read it, without drawn_beside::Settle",
                    typeid(*was.pObject).name(), static_cast<unsigned>(was.pObject->GetNameCRC().crc), was.nPrim, was.nPlace != is.nPlace ? " place" : "",
                    was.nState != is.nState ? " state" : "", was.nMaterial != is.nMaterial ? " material" : "");
        assert(!"what the second core reads was changed without drawn_beside::Settle");
    }
}

void XBTwoLists::NextTurn() {
    fsw::gpu::Get().NextTurn();
    XBVideo::GetVideo()->GetDrawState().NewTurn();
}

void XBTwoLists::Join() {
    if (!s_bSplit)
        return;
    CheckReads();
    Finish();
    s_bSplit = drawn_beside::g_bOn = false;
    fsw::gpu::Get().Join();
    XBKnownDraws &known = XBKnownDraws::Get();
    known.Leave(*_pSecond);
    for (ZeroBucket &bucket : _pSecond->_Buckets)
        bucket.Clear(true);
    // The places in the second list are others now, and a new sun was told to nobody
    _pFirst->_pKnown = &known;
    known.NewSun(_pFirst->_SunColor);
    known.NewList();
    _pFirst->GetDrawState().NewTurn();
    _pFirst->GetDrawState().SetTouched();
    _pAfter(_pData);
    for (ZeroUnknown *thing : _Going)
        delete thing;
    _Going.clear();
}

}  // namespace fswth
