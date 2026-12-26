#include "fswth/objects/soldiers/CHuman.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/effects/CDeadGuy.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroSphere.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/havok/CRagdollSkeleton.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/ahead.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/own_work.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

static constexpr float SIGHT_BLEND = 2.0f;
static constexpr float BLINK_DOWN = 0.05f;
static constexpr float BLINK_UP = 0.07f;
static constexpr float BLINK_DURATION = 0.16f;
static constexpr float BLINK_MIN = 1.0f;
static constexpr float BLINK_MAX = 8.0f;
static constexpr float LIP_SYNC_FPS = 15.0f;
static constexpr float BLOOD_SPEED = 0.1f;
static constexpr float ALPHA_SPEED = 2.0f;
static constexpr float SOUND_IDLE_TIME = 5.0f;
static constexpr float LIMB_WINDOW = 0.5f;    // seconds over which the limbs' way is measured
static constexpr float LIMB_STIFF = 0.05f;    // slower than this (m/s): the body lies still

static ZeroVector3 ToVector3(const ZeroVector4 &v) {
    return ZeroVector3(v.x, v.y, v.z);
}

template <class T>
static void ReleaseObject(T *&pObject) {
    if (pObject)
        pObject->Release();
    pObject = nullptr;
}
float g__forceGroup = -1.0f;
float g_HumanFadeInSpeed = 1.0f;
float g_HumanFadeOutSpeed = 0.5f;
float g_HumanMinAlpha = 0.2f;
CAnimHead::TBoneType CAnimHead::s_BoneTypes[64] = {CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE,
        CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE, CAnimHead::BONE_NONE};
int CAnimHead::s_EyeBones[4];
CAnimation *CAnimHead::s_EyeBlink;
CAnimation *CAnimHead::s_EyeTweakDown;
CAnimation *CAnimHead::s_EyeTweakUp;
CAnimation *CAnimHead::s_AnimDefault;
CAnimation *CAnimHead::s_Animations[16];
static AnimationSet *g_Animations;
local_players::PerPlayer<bool> CHuman::_bNoTransparencies;
bool g__bForceBloody;
bool g__bResetBlood;
int g_nHumanZeroObjects;
int g_nHumanObjects;
bool CAnimHead::s_bTblInit;
const ZeroRttiInfo CHuman::rtti("CHuman");
static ZeroList<CVOTable *> g_VOTables;

const ZeroList<CVOTable *> &GetVOTables() {
    return g_VOTables;
}

// The table as it is in the pak or a cinematic, whose lip data the lines keep pointing to
CVOTable::CVOTable(const void *data) {
    const auto *at = static_cast<const unsigned char *>(data);
    int32_t head[4];
    std::memcpy(head, at, sizeof head);
    at += sizeof head;
    _Type = static_cast<VO_TABLE>(head[0]);
    _Lines.resize(static_cast<size_t>(head[1]));
    _Variations.resize(static_cast<size_t>(head[2]));
    const unsigned char *lips = at + _Lines.size() * 12 + _Variations.size() * 8;
    for (VOLine &line : _Lines) {
        int32_t record[2];
        std::memcpy(record, at, sizeof record);
        line = {CRC(record[0]), record[1] == -1 ? nullptr : lips + record[1], nullptr};  // -1: a PS2 line without any
        at += 12;
    }
    for (VOVariation &variation : _Variations) {
        int32_t record[2];
        std::memcpy(record, at, sizeof record);
        variation = {CRC(record[0]), import::VOVariations(static_cast<uint32_t>(record[1]))};
        at += sizeof record;
    }
}

void CVOTable::Init() {
    _Text.clear();
    for (VOLine &line : _Lines)
        line.text = nullptr;
}

void CVOTable::Init(const wchar *data, int size) {
    if (size < 1) {
        Init();
        return;
    }
    _Text.assign(data, data + size / 2);
    _Text.push_back(0);
    const wchar *text = _Text.data(), *end = text + _Text.size();
    for (VOLine &line : _Lines) {
        line.text = text < end ? text : u"";
        if (text < end)
            text += str::Len(text) + 1;
    }
}

void CVOTable::Init(const wchar *text) {
    for (VOLine &line : _Lines) {
        line.text = text;
        text += str::Len(text) + 1;
    }
}

void CVOTable::Free() {
    Init();
}

template <typename T>
static const T *FindVO(const std::vector<T> &lines, CRC key) {
    const auto it = std::lower_bound(lines.begin(), lines.end(), key,
            [](const T &line, const CRC &k) { return line.key < k; });
    return it != lines.end() && it->key == key ? &*it : nullptr;
}

const VOLine *CVOTable::FindLine(CRC key) {
    return FindVO(_Lines, key);
}

const VOVariation *CVOTable::FindVariation(CRC key) {
    return FindVO(_Variations, key);
}

bool CVOTable::HasLine(const VOLine *line) const {
    return line >= _Lines.data() && line < _Lines.data() + _Lines.size();
}

CVOTable *LoadVOTable(const void *data, const void *lngData) {
    auto *table = new CVOTable(data);
    g_VOTables.Append(table);
    table->Init(static_cast<const wchar *>(lngData));
    return table;
}

// Its lines are not found any more; the table stays with its owner, who deletes it after CheckHeadAnims.
void FreeVOTable(CVOTable *table) {
    if (auto *node = g_VOTables.Find(table)) {
        table->Free();
        g_VOTables.Remove(node);
    }
}

CAnimation *CAnimHead::FindAnim(CRC name) {
    return g_Animations->Find(name);
}

int CAnimHead::FindBone(CRC name) {
    for (int i = 0; i < g_Animations->_BoneCount; i++)
        if (g_Animations->_pBones[i]._Name == name)
            return i;
    return -1;
}

void CAnimHead::InitTables() {
    static constexpr CRC eyeBones[4] = {"sld1_ct_eye_lf", "sld1_ct_eye_rt", "sld1_ct_lid_lf", "sld1_ct_lid_rt"};
    static constexpr CRC mouthBones[] = {"sld1_ct_jaw_E3", "sld1_mouth_corner_lf", "sld1_mouth_corner_rt",
            "sld1_ct_lipLow_lf", "sld1_ct_lipLow_rt", "sld1_ct_lipUp_lf", "sld1_ct_lipUp_rt"};
    static constexpr CRC phonemes[LIP_FRAME_COUNT] = {"sld1_phonemes_base_01", "sld1_phonemes_AA_02",
            "sld1_phonemes_AE_03", "sld1_phonemes_AW_04", "sld1_phonemes_EL_09", "sld1_phonemes_ER_11",
            "sld1_phonemes_IY_06", "sld1_phonemes_NG_05", "sld1_phonemes_UW_07", "sld1_phonemes_V_08",
            "sld1_phonemes_W_10"};
    const auto SetType = [](int bone, TBoneType type) {
        if (bone >= 0)
            s_BoneTypes[bone] = type;
    };
    for (CRC bone : mouthBones)
        SetType(FindBone(bone), BONE_MOUTH);
    for (int i = 0; i < 4; i++) {
        s_EyeBones[i] = FindBone(eyeBones[i]);
        SetType(s_EyeBones[i], i < 2 ? BONE_EYES : BONE_EYELIDS);
    }
    for (int i = 0; i < LIP_FRAME_COUNT; i++)
        s_Animations[i] = FindAnim(phonemes[i]);
    s_AnimDefault = FindAnim(CRC("test_head"));
    s_EyeTweakUp = FindAnim(CRC("sld1_phonemes_eyes_tweek_U"));
    s_EyeTweakDown = FindAnim(CRC("sld1_phonemes_eyes_tweek_D"));
    s_EyeBlink = FindAnim(CRC("sld1_phonemes_eyelids"));
}

CVOTable *LoadLipData(const char *table, const void *data, int size) {
    auto *lines = new CVOTable(table);
    g_VOTables.Append(lines);
    lines->Init(static_cast<const wchar *>(data), size);
    return lines;
}

void CAnimHead::Setup(ZeroObject *owner) {
    SetSphereSize(ZeroVector4(0.3f, 0.3f, 0.3f, 0.3f));
    ZeroObject *pHead = static_cast<ZeroObject *>(Find(CRC("us01_lod1_head")));
    if (!pHead || !pHead->_pMesh)
        pHead = static_cast<ZeroObject *>(Find(CRC("head")));
    if (!pHead || !pHead->_pMesh)
        return;
    // A copy whose face stands elsewhere than in the common game has it on an object of its own below an empty head
    for (ZeroObject *pOwn = pHead->GetChild(); pOwn && !pHead->_pMesh->_paMaterials.GetCount(); pOwn = pOwn->GetSibling())
        if (pOwn->_Flags & ZeroObject::FLAG_OWN && pOwn->_pMesh)
            pHead = pOwn;
    if (!pHead->_pMesh->_paMaterials.GetCount())
        return;
    // The body's skin gets the face's colour
    static constexpr uint32_t ATTRIB_SKIN = 0x800000;
    const auto Texture = [&](int i) -> ZeroSurface * {
        const ZeroTexGroup *pGroup = pHead->_pMesh->_paMaterials[i]->_pTexGroups[0];
        return pGroup ? pGroup->_pTextures[0] : nullptr;
    };
    int skin = 0;
    for (int i = 0; i < pHead->_pMesh->_paMaterials.GetCount(); i++)
        if (pHead->_pMesh->_paMaterials[i]->_AttribFlags & ATTRIB_SKIN && Texture(i)) {
            skin = i;
            break;
        }
    if (ZeroSurface *pReplacement = Texture(skin))
        owner->ReplaceTexture(CRC("skin"), pReplacement);
}

// The mouth of a line: 15 bytes a second, each a phoneme (low half) and how far it is (high half); behind the tags
static const unsigned char *LipFrames(const void *lipData, int &count) {
    const auto *data = static_cast<const signed char *>(lipData);
    const char *frames = static_cast<const char *>(lipData) + *data * 2 + 1;
    count = static_cast<int>(std::strlen(frames));
    return reinterpret_cast<const unsigned char *>(frames);
}

int CountLipFrames(const void *lipData) {
    int count = -1;
    if (lipData)
        LipFrames(lipData, count);
    return count;
}

CAnimHead::CAnimHead() {
    Init();
}

CAnimHead::~CAnimHead() {}

void CAnimHead::Update(float dt, bool TweakAlpha) {
    struct {
        CAnimation *anim = nullptr;
        float time = 0.0f;
    } mouth[2];
    float mouthBlend = 0.0f;
    UpdateTalking(dt);
    if (_pAnim) {
        _Time = dt + _Time;
        if (_Time > 0.0f) {
            int count;
            const unsigned char *frames = LipFrames(_pAnim->lipData, count);
            const int frame = static_cast<int>(_Time * LIP_SYNC_FPS);
            if (count < frame) {
                _pAnim = nullptr;
            } else {
                const int next = std::min(frame + 1, count);
                const float start = static_cast<float>(frame) * 0.06666667f, end = static_cast<float>(next) * 0.06666667f;
                if (end > start)
                    mouthBlend = (_Time - start) / (end - start);
                mouth[0] = {s_Animations[frames[frame] & 15], static_cast<float>(frames[frame] >> 4) * 0.005f};
                mouth[1] = {s_Animations[frames[next] & 15], static_cast<float>(frames[next] >> 4) * 0.005f};
            }
        }
    }
    _BlinkTimer = _BlinkTimer - dt;
    float blink = 0.0f;
    if (_BlinkTimer < -BLINK_DURATION)
        _BlinkTimer = CRandomManager::Get().GetEffectsRand().GetRandFloat() * (BLINK_MAX - BLINK_MIN) + BLINK_MIN;
    else if (_BlinkTimer < -BLINK_UP)
        blink = (_BlinkTimer + BLINK_DURATION) * 11.111112f;
    else if (_BlinkTimer < -BLINK_DOWN)
        blink = 1.0f;
    else if (_BlinkTimer < 0.0f)
        blink = _BlinkTimer * -20.0f;
    for (CAnimation *anim : {mouth[0].anim, mouth[1].anim, s_EyeTweakUp, s_EyeTweakDown, s_EyeBlink, s_AnimDefault})
        if (anim)
            g_AnimCache.UnpackAnim(anim);
    const int bones = _Animations->_BoneCount;
    for (int i = 0; i < bones; i++) {
        const CAnimBone &bone = _Animations->_pBones[i];
        ZeroVector3 &pos = _Pos[i];
        ZeroQuaternion &rot = _Rot[i];
        const auto Sample = [&](const CAnimation *anim, float time) {
            pos = anim->Get(i)->GetPosition(time, &bone._DefPos);
            rot = anim->Get(i)->GetRotation(time, &bone._DefRot);
        };
        const auto Blend = [&](const CAnimation *anim, float time, float blend) {
            const ZeroVector3 pos2 = anim->Get(i)->GetPosition(time, &bone._DefPos);
            const ZeroQuaternion rot2 = anim->Get(i)->GetRotation(time, &bone._DefRot);
            const float rest = 1.0f - blend;
            pos = ZeroVector3(pos.x * rest + pos2.x * blend, pos.y * rest + pos2.y * blend, pos.z * rest + pos2.z * blend);
            rot = Interpolate(rot, rot2, blend);
        };
        if (mouth[0].anim && s_BoneTypes[i] == BONE_MOUTH) {
            Sample(mouth[0].anim, mouth[0].time);
            if (mouth[1].anim)
                Blend(mouth[1].anim, mouth[1].time, mouthBlend);
        } else if (s_BoneTypes[i] == BONE_EYES) {
            Sample(s_EyeTweakUp, 0.5f);
            Blend(s_EyeTweakDown, 0.5f, 0.5f);
        } else if (s_BoneTypes[i] == BONE_EYELIDS) {
            Sample(s_EyeBlink, blink);
        } else {
            Sample(s_AnimDefault, 0.0f);
        }
    }
    // Eyes would be seen through a transparent face
    if (TweakAlpha)
        for (int bone : s_EyeBones)
            if (bone >= 0)
                _Pos[bone].y = -1000000.0f;
    for (int i = 0; i < bones; i++)
        if (_Objects[i])
            _Objects[i]->SetLocalMatrix(ZeroMatrix(_Rot[i], ZeroVector4(_Pos[i], 1.0f)));
}

bool CAnimHead::CheckAnim(CVOTable *table) {
    return _pAnim && table->HasLine(_pAnim);
}

void CAnimHead::BindAnim() {
    if (PlayAnimation(_pAnim->key, _Time) == 0.0f)
        _pAnim = nullptr;
}

float CAnimHead::PlayAnimation(CRC key, float time) {
    for (auto *node = g_VOTables.first; node; node = node->next)
        if (const VOLine *line = node->info->FindLine(key)) {
            if (!line->lipData)
                return 0.0f;
            _pAnim = line;
            _Time = time;
            int count;
            LipFrames(line->lipData, count);
            return static_cast<float>(count + 1) * LIP_SYNC_FPS;  // (not divided: only whether it is 0 is used)
        }
    return 0.0f;
}

void CAnimHead::StopAnimation() {
    _pAnim = nullptr;
    _Line = CRC();
}

void CAnimHead::StartTalking(CRC line, float time) {
    if (speech_lengths::Mouth(line) < 0)
        return;
    _Line = line;
    _TalkTime = time;
}

void CAnimHead::UpdateTalking(float dt) {
    if (!IsTalking())
        return;
    _TalkTime = dt + _TalkTime;
    if (_TalkTime > 0.0f && speech_lengths::Mouth(_Line) < static_cast<int>(_TalkTime * LIP_SYNC_FPS))
        _Line = CRC();
}

bool CAnimHead::HasAnimation() {
    return _pAnim != nullptr;
}

// Not in the original, whose discs all had every one: of a line said in several ways the PS2's discs lack some.
bool LacksWordings() {
    for (auto *node = g_VOTables.first; node; node = node->next)
        for (const VOVariation &variation : node->info->_Variations)
            if (variation.of.have)
                return true;
    return false;
}

const VOLine *FindSubtitleLine(CRC key) {
    for (auto *node = g_VOTables.first; node; node = node->next)
        if (const VOLine *line = node->info->FindLine(key))
            return line;
    return nullptr;
}

int CountLipFrames(CRC key) {
    const VOLine *const line = FindSubtitleLine(key);
    return line ? CountLipFrames(line->lipData) : -1;
}

static const VOVariation *FindWordings(CRC key) {
    for (auto *node = g_VOTables.first; node; node = node->next)
        if (const VOVariation *variation = node->info->FindVariation(key))
            return variation;
    return nullptr;
}

int CountWordings(CRC key) {
    const VOVariation *variation = FindWordings(key);
    return variation ? variation->of.count : 0;
}

int GetOwnWording(CRC key, int var) {
    const VOVariation *variation = FindWordings(key);
    return variation && var > 0 ? variation->of.pick(var) : var;
}

// A line with variations is one of "<key>.1".."<key>.n"
const VOLine *GetSubtitleLine(CRC key, VO_TABLE &table, int &var) {
    for (auto *node = g_VOTables.first; node; node = node->next) {
        CVOTable *lines = node->info;
        const VOLine *line;
        if (const VOVariation *variation = lines->FindVariation(key)) {
            var = static_cast<int>(CRandomManager::Get().GetAIRand().GetRand(static_cast<uint32_t>(variation->of.count))) + 1;
            char s[16];
            std::snprintf(s, sizeof s, ".%d", var);
            line = lines->FindLine(CRC(static_cast<int>(CalcLowerCRC(s, key.crc))));
            if (!line)
                return nullptr;
        } else {
            line = lines->FindLine(key);
            if (!line)
                continue;
            var = 0;
        }
        table = lines->_Type;
        return line;
    }
    return nullptr;
}

const wchar *GetSubtitleText(CRC key, VO_TABLE &table, int &var) {
    const VOLine *line = GetSubtitleLine(key, table, var);
    return line ? line->text : nullptr;
}

void CAnimHead::InitInstance(CRC mesh) {
    const bool bCopy = ZeroMesh::s_bCloneCreatesCopy;
    ZeroMesh::s_bCloneCreatesCopy = true;
    CAnimObject::InitInstance(CRC("animhead"), mesh, CRC("head"));
    ZeroMesh::s_bCloneCreatesCopy = bCopy;
    SetLocalMatrix(GetIdentityMatrix());
    CSceneManager::Get().RemoveBound(this);
    if (!s_bTblInit) {
        g_Animations = _Animations;
        InitTables();
        s_bTblInit = true;
    }
}

void CAnimHead::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteCRC(_Line);
        pStream->WriteF32(_TalkTime);
        pStream->WriteF32(_BlinkTimer);
    } else if (pass == LSP_LOAD) {
        _pAnim = nullptr;
        const CRC key = pStream->ReadCRC();
        if (key.NotEmpty())
            PlayAnimation(key, 0.0f);
        _Line = key;
        _Time = _TalkTime = pStream->ReadF32();
        _BlinkTimer = pStream->ReadF32();
    }
}

void CAnimHead::FreeTables() {
    s_bTblInit = false;
}

void CHuman::FreeTables() {
    CAnimHead::FreeTables();
}

void CHuman::SetAnimHead(CRC name) {
    if (!name.NotEmpty())
        return;
    if (!_AnimHead) {
        _AnimHead = new CAnimHead;
        _AnimHead->InitInstance(name);
        _AnimHead->UnregisterSaveID();
        AttachHead();
    } else {
        _AnimHead->ReplaceMesh(name);
    }
    _AnimHead->Setup(this);
    ZeroMatrix m = GetIdentityMatrix();
    if (CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eBigHeads))
        m.front___.x = m.up___.y = m.right___.z = 2.0f;
    _AnimHead->SetLocalMatrix(m);
}

float CHuman::PlayHeadAnim(CRC key, float start) {
    return _AnimHead->PlayAnimation(key, start);
}

bool CHuman::HasHeadAnim() {
    return _AnimHead->HasAnimation();
}

ZeroID CHuman::GetAISoldierID() {
    return _pAISoldier->GetID();
}

void CHuman::ClearQueue() {
    while (_pAnim)
        RemoveAnim();
    _pAnimLast = nullptr;
}

void CHuman::ClearTail() {
    if (!_pAnim)
        return;
    while (CAnim *pNext = _pAnim->_Next) {
        _pAnim->_Next = pNext->_Next;
        delete pNext;
    }
    _pAnimLast = _pAnim;
}

CHuman::CHuman() {
    _bInflictsDamage = _bIsSpawnable = _HideHead = false;
    for (CCollisionBone &bone : _collBones) {
        bone.locObj[0] = bone.locObj[1] = nullptr;
        bone.cylinderRadius = 0.0f;
        bone.name = CRC();
    }
    Reset();
}

CHuman::~CHuman() {
    ReleaseSoundSource();
    ClearQueue();
    delete[] _OldPos;
    delete[] _OldRot;
    ReleaseObject(_pCellphone);
    delete _pRagdoll;
}

void CHuman::Reset() {
    _CurPos = _lasFramePos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _CurAngle = 0.0f;
    _pSoundSource = nullptr;
    _fSoundSourceIdleTime = 0.0f;
    _pAnim = _pAnimLast = nullptr;
    _OldPos = nullptr;
    _OldRot = nullptr;
    _GroinPos = ZeroVector3(0.0f, 1.0f, 0.0f);
    _pAISoldier = nullptr;
    _IdleReq = IDLE_STD;
    _RequestedDir = 0.0f;
    _HasRequestedDir = false;
    _MoveReq = MOVE_WLK;
    _RequestedStopDir = 0.0f;
    _StopIdleReq = IDLE_NONE;
    _Stopping = false;
    _CurWaypoint.ptr = nullptr;
    _bIsInvincible = false;
    _fStiffTime = -1.0f;
    _fRagdollTime = 0.0f;
    _fAccumulatedLimbMovement = 0.0f;
    _fLimbMovementTimer = 0.0f;
    _DmgState = DMG_NONE;
    _pPhysics = nullptr;
    _StairsDir = STAIRS_NONE;
    _StairsStart = _StairsEnd = _StairsBlend = 0.0f;
    _EndDir = ZeroVector3(0.0f, 0.0f, 0.0f);
    _LastSpeed = 0.0f;
    _bDetected = false;
    _HeadPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _HeadIdle = IDLE_NONE;
    _Alpha = 1.0f;
    _DmgValue = 9.992157f;
    _DmgGroup = -1.0f;
    _AnimHead = nullptr;
    _MovingTimeScale = 1.0f;
    _TweakSpeed = 1.0f;
    _CustomIdle = nullptr;
    _pLod1 = _pLod2 = _pLod3 = nullptr;
    _pShadowLod1 = _pShadowLod2 = nullptr;
    _pHeadLod1 = _pHeadLod2 = _pHeadLod3 = nullptr;
    _pHelmetLod1 = nullptr;
    _pHeadShadowLod1 = _pHeadShadowLod2 = _pHeadShadowLod3 = nullptr;
    _pGunLod1 = _pGunLod2 = nullptr;
    _CurLOD = 0;
    _bForceLOD = false;
    _bIsEnteringVehicle = false;
    _bIsExitingVehicle = false;
    _bIsRidingInVehicle = false;
    _RidingMat = GetIdentityMatrix();
    _bHumanActive = false;
    _pPhantom = nullptr;
    for (ZeroVector3 &pos : _aLimbPositions)
        pos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _pRagdoll = nullptr;
    _bUseRagdoll = false;
    _pKeyframedCharacterBox = _pKeyframedCharacterBox2 = nullptr;
    _pPrimaryWeapon = _pCurrentWeapon = nullptr;
    _PrimaryLocation = LOCATION_NONE;
    _pCog = _pCtGround = _pCtHead = _pCtRightHand = _pCtLeftHand = _pCtNeck = nullptr;
    _pCtRightFoot = _pCtLeftFoot = _pCtRightGrabBone = _pCtLeftGrabBone = nullptr;
    _bPhysical = true;
    _crcProp = CRC();
    _cCinematicAnimSet = CRC();
    for (ZeroObject *&pExtent : _pExtents)
        pExtent = nullptr;
    _bSkipAllEvents = false;
    _pCellphone = nullptr;
    _HideHeadDelay = -1;
}

// Every bone as the animation set has it at rest
static void SetDefaultPose(CHuman &human) {
    for (int i = 0; i < human._Animations->_BoneCount; i++)
        if (human._Objects[i]) {
            const CAnimBone &bone = human._Animations->_pBones[i];
            human._Objects[i]->SetLocalMatrix(ZeroMatrix(bone._DefRot, ZeroVector4(bone._DefPos, 1.0f)));
        }
}

void CHuman::InitInstance(CRC name, CRC mesh, CRC abk, const char *pDisplayName, const char *pVoiceName) {
    Reset();
    g_nHumanZeroObjects -= static_cast<int>(GetGlobalCount());
    _bHumanActive = true;
    CAnimObject::InitInstance(name, mesh, abk);
    g_nHumanZeroObjects += static_cast<int>(GetGlobalCount());
    g_nHumanObjects++;
    const int bones = _Animations->_BoneCount;
    _OldPos = new ZeroVector3[static_cast<size_t>(bones)];
    _OldRot = new ZeroQuaternion[static_cast<size_t>(bones)];
    for (int i = 0; i < bones; i++) {
        _OldPos[i] = ZeroVector3(0.0f, 0.0f, 0.0f);
        _OldRot[i] = ZeroQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
    }
    _DisplayName.Set(pDisplayName);
    _Voice.Set(pVoiceName);
    if (GetChild())
        GetChild()->SetLocalMatrix(GetIdentityMatrix());
    if (CRagdollSkeleton *pSkeleton = CHavokManager::Get()._pRagdollSkeleton) {
        SetDefaultPose(*this);
        UpdateWorldMatrix(true);
        pSkeleton->SetupMappings(this);
        _pRagdoll = new CRagdoll;
        _pRagdoll->Setup(pSkeleton, this);
    }
    SetupLODs();
}

// What the PS2 lacks (it has no middle level of detail) is there without a picture, as the simulation knows the objects
// of the Xbox release (level_corrections.cpp): for the levels of detail it isn't there
static bool HasPicture(ZeroObject *pObject) {
    if (pObject->_pMesh && pObject->_pMesh->_paPrimitives.GetCount())
        return true;
    for (ZeroObject *pOwn = pObject->GetChild(); pOwn; pOwn = pOwn->GetSibling())
        if (pOwn->_Flags & ZeroObject::FLAG_OWN && HasPicture(pOwn))
            return true;
    return false;
}

static ZeroObject *FindLOD(CHuman &human, const char *name) {
    ZeroObject *pLod = static_cast<ZeroObject *>(human.Find(CRC(name)));
    return pLod && HasPicture(pLod) ? pLod : nullptr;
}

// The level of detail asked for, or the nearest there is
static void FillLODs(ZeroObject *&pLod1, ZeroObject *&pLod2, ZeroObject *&pLod3) {
    if (!pLod2)
        pLod2 = pLod3;
    if (!pLod3)
        pLod3 = pLod2;
    if (!pLod2)
        pLod2 = pLod3 = pLod1;
}

void CHuman::SetupLODs() {
    const auto Bone = [this](const char *name) { return static_cast<ZeroObject *>(Find(CRC(name))); };
    _pLod1 = FindLOD(*this, "us01_body_lod1");
    _pLod2 = FindLOD(*this, "us01_body_lod2");
    _pLod3 = FindLOD(*this, "us01_body_lod3");
    FillLODs(_pLod1, _pLod2, _pLod3);
    _pShadowLod1 = FindLOD(*this, "lod1_shadow");
    _pShadowLod2 = _pShadowLod1 ? FindLOD(*this, "lod2_shadow") : nullptr;
    if (!_pShadowLod2)
        _pShadowLod2 = _pShadowLod1;  // the PS2 has one
    static constexpr const char *extents[5] = {"sld1_ct_cervB", "sld1_ct_lf_wrist_eff", "sld1_ct_rt_wrist_eff",
            "sld1_ct_rt_toes_eff_root", "sld1_ct_lf_toes_eff_root"};
    for (int i = 0; i < 5; i++)
        _pExtents[i] = Bone(extents[i]);
}

void CHuman::ReInit(CRC, CRC, const char *pszDisplayName, const char *pszVoice) {
    if (pszDisplayName && pszDisplayName != _DisplayName.GetString())
        _DisplayName.Set(pszDisplayName);
    if (pszVoice && pszVoice != _Voice.GetString())
        _Voice.Set(pszVoice);
    if (_pRagdoll)
        _pRagdoll->Deactivate();
    _EndDir = ZeroVector3(0.0f, 0.0f, 0.0f);
    _LastSpeed = 0.0f;
    _StairsStart = _StairsEnd = 0.0f;
    _StairsDir = STAIRS_NONE;
    _bUseRagdoll = false;
    _bIsInvincible = false;
    _bDetected = false;
    _bIsEnteringVehicle = false;
    _bIsExitingVehicle = false;
    _bPhysical = true;
    _Alpha = 1.0f;
}

void CHuman::SetupHeadsAndWeaponLods() {
    _pHeadLod1 = FindLOD(*this, "us01_lod1_head");
    _pHeadLod2 = FindLOD(*this, "us01_lod2_head");
    _pHeadLod3 = FindLOD(*this, "us01_lod3_head");
    FillLODs(_pHeadLod1, _pHeadLod2, _pHeadLod3);
    _pHeadShadowLod1 = FindLOD(*this, "lod1_head_shadow");
    _pHeadShadowLod2 = FindLOD(*this, "lod2_head_shadow");
    _pHeadShadowLod3 = FindLOD(*this, "lod3_head_shadow");
    FillLODs(_pHeadShadowLod1, _pHeadShadowLod2, _pHeadShadowLod3);
    _pHelmetLod1 = FindLOD(*this, "us01_lod1_helmet");
    _pGunLod1 = FindLOD(*this, "gun_lod1");
    _pGunLod2 = FindLOD(*this, "gun_lod2");
    if (!_pGunLod2)
        _pGunLod2 = _pGunLod1;
}

void CHuman::SetInitialPosition(const ZeroVector3 &kPos) {
    ZeroVector3 kFixedPos = kPos;
    if (_bPhysical && _DmgState < DMG_IMMOBILE) {
        CHavokUtils::CCastResult kResult(1);
        if (CHavokUtils::CastRay(ZeroVector3(kPos.x, kPos.y + 1.0f, kPos.z), ZeroVector3(kPos.x, kPos.y - 10.0f, kPos.z),
                    kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
            kFixedPos = kResult._kPoint;
        kFixedPos.y = kFixedPos.y + 0.0001f;
    }
    if (kFixedPos == _CurPos)
        return;
    SetCurrPosition(kFixedPos);
    UpdateWorldMatrix(true);
    _pPhysics->_position = kFixedPos;
    if (_pRagdoll)
        _pRagdoll->UpdateBones(0.0f);
    _HeadIdle = IDLE_NONE;
}

void CHuman::QueueAnim(CHuman::TAnimMode mode, TIdlePosture idle, float inBlend, float outBlend, CAnimation *pAnim,
        CAnimation *pAnim2, float blend, float turnScale, float moveScale) {
    // The low bits of the pointers of the tables ask for a slow blend
    constexpr uintptr_t SLOW_IN = 1, SLOW_OUT = 2, BITS = 3;
    const auto bits = reinterpret_cast<uintptr_t>(pAnim);
    const auto Plain = [](CAnimation *p) { return reinterpret_cast<CAnimation *>(reinterpret_cast<uintptr_t>(p) & ~BITS); };
    if (!pAnim)
        return;
    if (bits & SLOW_IN && inBlend < SIGHT_BLEND)
        inBlend = SIGHT_BLEND;
    if (bits & SLOW_OUT && outBlend < SIGHT_BLEND)
        outBlend = SIGHT_BLEND;
    CAnim *anim = new CAnim;
    anim->_Mode = mode;
    anim->_Idle = idle;
    anim->_Time = 0.0f;
    anim->_pAnim = Plain(pAnim);
    anim->_pAnim2 = Plain(pAnim2);
    anim->_Blend = blend;
    anim->_Duration = anim->_pAnim->_Duration;
    if (blend > 0.0f)
        anim->_Duration = (1.0f - blend) * anim->_Duration + anim->_pAnim2->_Duration * blend;
    const float most = anim->_Duration * 4.0f;
    anim->_InBlend = most < inBlend ? most : inBlend;
    anim->_OutBlend = most < outBlend ? most : outBlend;
    anim->_TurnScale = turnScale;
    anim->_MoveScale = moveScale;
    anim->_Lf = 0;
    anim->_BlendType = BLEND_NORMAL;
    anim->_StartAngle = 0.0f;
    anim->_MoveAngle = 0.0f;
    anim->_TransLeft = ZeroVector3(0.0f, 0.0f, 0.0f);
    anim->_TurnLeft = 0.0f;
    anim->_Trigger = TRIGGER_NONE;
    anim->_Next = nullptr;
    if (_pAnimLast)
        _pAnimLast->_Next = anim;
    _pAnimLast = anim;
    if (!_pAnim)
        _pAnim = anim;
}

bool CHuman::CheckNextAnim(CHuman::TAnimMode mode, TIdlePosture idle, float inBlend, float outBlend,
        CAnimation *pAnim, CAnimation *pAnim2, float blend, float turnScale, float moveScale) {
    const CAnim *next = _pAnim->_Next;
    return next && next->_Mode == mode && next->_Idle == idle && next->_InBlend == inBlend && next->_OutBlend == outBlend &&
            next->_pAnim == pAnim && next->_pAnim2 == pAnim2;
}

bool CHuman::IsQueuedTrigger(TTriggerAnim trigger) {
    for (const CAnim *anim = _pAnim; anim; anim = anim->_Next)
        if (anim->_Mode == MODE_TRIGGER && anim->_Trigger == trigger)
            return true;
    return false;
}

void CHuman::RemoveAnim() {
    CAnim *pNext = _pAnim->_Next;
    delete _pAnim;
    _pAnim = pNext;
}

void CHuman::Turn(float angle) {
    _CurAngle = SubtractAngles(angle + _CurAngle, 0.0f);
    _pAnim->_StartAngle = SubtractAngles(angle + _pAnim->_StartAngle, 0.0f);
    _pAnim->_MoveAngle = SubtractAngles(_pAnim->_MoveAngle + angle, 0.0f);
}

void CHuman::ApplyAnimation(float t) {
    if (_pAnim->_Time == 0.0f) {
        CAnim &anim = *_pAnim;
        if (anim._InBlend > 0.0f) {
            std::copy_n(_Rot, _Animations->_BoneCount, _OldRot);
            std::copy_n(_Pos, _Animations->_BoneCount, _OldPos);
        }
        if (anim._Mode == MODE_START) {
            _pAnimLast->_MoveAngle = anim._StartAngle * anim._TurnScale + _CurAngle;
            _pAnim->_StartAngle = _CurAngle - (1.0f - _pAnim->_TurnScale) * _pAnim->_StartAngle;
        } else if (anim._Mode == MODE_ADJUST) {
            anim._StartAngle = _CurAngle + anim._StartAngle;
            anim._MoveAngle = anim._StartAngle + anim._MoveAngle;
        } else {
            anim._StartAngle = _CurAngle;
            anim._MoveAngle = _CurAngle;
        }
        anim._TransLeft = anim._pAnim->_RootTravel;
        if (anim._Blend > 0.0f) {
            const ZeroVector3 &travel = anim._pAnim2->_RootTravel;
            const float blend = anim._Blend, rest = 1.0f - blend;
            anim._TransLeft = ZeroVector3(anim._TransLeft.x * rest + blend * travel.x,
                    anim._TransLeft.y * rest + travel.y * blend, anim._TransLeft.z * rest + travel.z * blend);
        }
    }
    // The events of this step. One of them may clear the queue and start another animation.
    g_AnimCache.UnpackAnim(_pAnim->_pAnim);
    {
        const float scale = 1.0f / _pAnim->_Duration;
        const float from = _pAnim->_Time * scale, to = scale * t;
        const CAnimation *pPlayed = _pAnim->_pAnim;
        for (int i = 0; i < pPlayed->GetEventCount(); i++) {
            const CAnimEvent event = pPlayed->GetEvents()[i];
            if (from <= event._Time && event._Time < to)
                HandleEvent(event._Name, event._Params);
        }
    }
    g_AnimCache.UnpackAnim(_pAnim->_pAnim);
    const CAnimTrack *track = _pAnim->_pAnim->Get(0), *track2 = nullptr;
    if (_pAnim->_Blend > 0.0f) {
        g_AnimCache.UnpackAnim(_pAnim->_pAnim2);
        track2 = _pAnim->_pAnim2->Get(0);
    }
    const CAnimBone &root = _Animations->_pBones[0];
    const auto Sample = [&](ZeroVector3 &pos, ZeroQuaternion &rot) {
        const float time = _pAnim->_Time / _pAnim->_Duration;
        pos = track->GetPosition(time, &root._DefPos);
        rot = track->GetRotation(time, &root._DefRot);
        if (!track2)
            return;
        const ZeroVector3 pos2 = track2->GetPosition(time, &root._DefPos);
        const ZeroQuaternion rot2 = track2->GetRotation(time, &root._DefRot);
        const float blend = _pAnim->_Blend, rest = 1.0f - blend;
        pos = ZeroVector3(pos.x * rest + pos2.x * blend, pos.y * rest + pos2.y * blend, pos.z * rest + pos2.z * blend);
        rot = Interpolate(rot, rot2, blend);
    };
    ZeroVector3 pos0, pos1;
    ZeroQuaternion rot0, rot1;
    Sample(pos0, rot0);
    const float dt = t - _pAnim->_Time;
    _pAnim->_Time = t;
    Sample(pos1, rot1);
    const float turn = (rot1 * rot0.GetConjugate()).GetRotY();
    _pAnim->_TurnLeft = _pAnim->_TurnLeft - turn;
    _CurAngle = SubtractAngles(_pAnim->_TurnScale * turn + _CurAngle, 0.0f);
    const float x = pos1.x - pos0.x, z = pos1.z - pos0.z;
    _LastSpeed = dt > 0.0001f ? Zero_sqrt(x * x + z * z) / dt : 0.0f;
    const float c = Zero_cos(_pAnim->_StartAngle), s = Zero_sin(_pAnim->_StartAngle), scale = _pAnim->_MoveScale;
    SetCurrPosition(ZeroVector3(_CurPos.x + (z * s + x * c) * scale, _CurPos.y + scale * 0.0f, _CurPos.z + (z * c - x * s) * scale));
    ZeroVector3 &left = _pAnim->_TransLeft;
    left = ZeroVector3(left.x - x, left.y - 0.0f, left.z - z);
}

// The doors that the animations of getting in and out open and close
struct CDoorEvent {
    enum TKind {
        DOOR_ONE,       // the named door
        DOOR_BACK,      // "door_back" about its z axis, or that of the damaged truck
        DOOR_BUS,       // the two halves of both doors of a bus
        DOOR_INTO,      // carried into the car: one of two doors
    };
    CRC cAnimation;
    TKind eKind;
    const char *pDoor;
    float fRotation;
    float fVelocity;
};

static constexpr const char *DOOR_LF = "LF_Door_Locator";
static constexpr const char *DOOR_RF = "RF_Door_Locator";
static constexpr const char *DOOR_RB = "RB_Door_Locator";
static constexpr const char *DOOR_BACK = "door_back";
static constexpr const char *DOOR_BACK_DAMAGED = "p_back_door0_dmg";
static constexpr const char *HUMVEE_FL = "humvee_detailed_FL_door_sel2";
static constexpr const char *HUMVEE_RIGHT = "humvee_detailed_RL_door_sel2";
static constexpr const char *HUMVEE_LEFT = "humvee_detailed_RL_door_sel3";
static constexpr const char *DOORS_BUS[4] = {"F0_door_locator", "F1_door_locator", "B0_door_locator", "B1_door_locator"};

static constexpr CRC driverAnims[] = {CRC("sld1_m923_driver_getin"), CRC("civ_m923_driver_getin"), CRC("sld1_tech_getin_driver"), CRC("sld1_tech_getout_driver"), CRC("sld1_tech_getout_driver_panic"), CRC("sld1_tech_getin_driver_panic"), CRC("sld1_m923_driver_getout"), CRC("civ_m923_driver_getout")};
static constexpr CRC passengerAnims[] = {CRC("sld1_tech_getout_passenger"), CRC("civ_m923_passenger_getout"), CRC("sld1_tech_getin_passenger"), CRC("sld1_tech_getin_passenger_panic"), CRC("sld1_tech_getout_passenger_panic"), CRC("sld1_m923_pass_getin"), CRC("civ_m923_passenger_getin"), CRC("sld1_m923_pass_getout")};
static constexpr CRC busAnims[] = {CRC("civ_bus_enter2_mod"), CRC("civ_bus_enter1"), CRC("sld1_carrystd_into_bus"), CRC("civ_bus_enter2"), CRC("civ_driver_bus_out"), CRC("civ_bus_enter1a_mod"), CRC("civ_driver_bus_in"), CRC("civ_bus_enter1_mod")};

static constexpr CDoorEvent openEvents[] = {
        {CRC("sld1_enter_soldier_lb"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 1.57f, -7.5f},
        {CRC("sld1_humgun_get_out_lb"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 1.57f, -7.5f},
        {CRC("sld1_humgun_get_in_lb"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 1.57f, -7.5f},
        {CRC("sld1_humvee_restock_l"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 1.3194689f, -7.0f},
        {CRC("sld1_exit_soldier_lb"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 1.57f, -3.75f},
        {CRC("sld1_humvee_restock_r"), CDoorEvent::DOOR_ONE, HUMVEE_RIGHT, 1.3194689f, 4.0f},
        {CRC("sld1_enter_soldier_rb"), CDoorEvent::DOOR_ONE, HUMVEE_RIGHT, 1.57f, 3.75f},
        {CRC("sld1_exit_soldier_rb"), CDoorEvent::DOOR_ONE, HUMVEE_RIGHT, 1.57f, 3.75f},
        {CRC("sld1_enter_soldier_rf"), CDoorEvent::DOOR_ONE, HUMVEE_FL, 1.57f, 2.25f},
        {CRC("sld1_exit_soldier_rf"), CDoorEvent::DOOR_ONE, HUMVEE_FL, 1.57f, 3.75f},
        {CRC("body_guard01_get_in"), CDoorEvent::DOOR_ONE, DOOR_RB, 1.57f, 4.5f},
        {CRC("body_guard01_get_out"), CDoorEvent::DOOR_ONE, DOOR_RB, 1.57f, 4.5f},
        {CRC("3_2_alafad_custom_get_in"), CDoorEvent::DOOR_ONE, DOOR_RB, 1.57f, 4.5f},
        {CRC("sr_cin_sims_01"), CDoorEvent::DOOR_ONE, DOOR_LF, 1.2211112f, -4.5f},
        {CRC("sr_cin_hyde_01"), CDoorEvent::DOOR_ONE, DOOR_RF, 1.2211112f, 4.5f},
        {CRC("civ_med_check_supplies"), CDoorEvent::DOOR_BACK, nullptr, 2.79f, 3.4615386f},
        {CRC("sld1_casevac_restock"), CDoorEvent::DOOR_BACK, nullptr, 2.79f, 3.4615386f},
        {CRC("sld1_mp923_getoutb_04"), CDoorEvent::DOOR_BACK, nullptr, 3.0f, 4.5f},
        {CRC("sld1_mp923_getinb_01"), CDoorEvent::DOOR_BACK, nullptr, 3.0f, 3.0f},
        {CRC("sld1_carry_load_m923"), CDoorEvent::DOOR_BACK, nullptr, 2.79f, 9.0f},
        {CRC("sld1_carrystd_into_humvee"), CDoorEvent::DOOR_INTO, nullptr, 1.7278761f, 1.875f},
};
static constexpr CDoorEvent closeEvents[] = {
        {CRC("sld1_enter_soldier_lb2"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 0.0f, 0.0f},
        {CRC("sld1_exit_soldier_lb2"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 0.0f, 0.0f},
        {CRC("sld1_humvee_restock_l"), CDoorEvent::DOOR_ONE, HUMVEE_LEFT, 0.0f, 4.7f},
        {CRC("sld1_humvee_restock_r"), CDoorEvent::DOOR_ONE, HUMVEE_RIGHT, 0.0f, -1.9f},
        {CRC("sld1_enter_soldier_rb"), CDoorEvent::DOOR_ONE, HUMVEE_RIGHT, 0.0f, 0.0f},
        {CRC("sld1_exit_soldier_rb"), CDoorEvent::DOOR_ONE, HUMVEE_RIGHT, 0.0f, 0.0f},
        {CRC("sld1_enter_soldier_rf"), CDoorEvent::DOOR_ONE, HUMVEE_FL, 0.0f, 0.0f},
        {CRC("sld1_exit_soldier_rf"), CDoorEvent::DOOR_ONE, HUMVEE_FL, 0.0f, 0.0f},
        {CRC("sr_cin_sims_03"), CDoorEvent::DOOR_ONE, DOOR_LF, 0.0f, 0.0f},
        {CRC("sr_cin_hyde_03"), CDoorEvent::DOOR_ONE, DOOR_RF, 0.0f, 0.0f},
        {CRC("body_guard02_get_out"), CDoorEvent::DOOR_ONE, DOOR_RB, 0.0f, 0.0f},
        {CRC("body_guard02_get_in"), CDoorEvent::DOOR_ONE, DOOR_RB, 0.0f, 0.0f},
        {CRC("3_2_alafad_custom_get_in"), CDoorEvent::DOOR_ONE, DOOR_RB, 0.0f, 0.0f},
        {CRC("civ_med_check_supplies"), CDoorEvent::DOOR_BACK, nullptr, 0.0f, -2.6470587f},
        {CRC("sld1_casevac_restock"), CDoorEvent::DOOR_BACK, nullptr, 0.0f, -2.6470587f},
        {CRC("sld1_mp923_getoutb_04"), CDoorEvent::DOOR_BACK, nullptr, 0.0f, 0.0f},
        {CRC("sld1_mp923_getinb_04"), CDoorEvent::DOOR_BACK, nullptr, 0.0f, 0.0f},
        {CRC("sld1_carry_load_m923"), CDoorEvent::DOOR_BACK, nullptr, 0.0f, -2.25f},
        {CRC("sld1_carrystd_into_humvee"), CDoorEvent::DOOR_INTO, nullptr, 0.0f, -3.75f},
};

static CDoorEvent FindDoorEvent(CRC cAnimation, bool bOpen) {
    const auto IsOne = [&](const auto &names) { return std::find(std::begin(names), std::end(names), cAnimation) != std::end(names); };
    if (IsOne(driverAnims))
        return {cAnimation, CDoorEvent::DOOR_ONE, DOOR_LF, 1.5f, bOpen ? -4.5f : 4.5f};
    if (IsOne(passengerAnims))
        return {cAnimation, CDoorEvent::DOOR_ONE, DOOR_RF, 1.5f, bOpen ? 4.5f : -4.5f};
    if (IsOne(busAnims))
        return {cAnimation, CDoorEvent::DOOR_BUS, nullptr, 1.5f, bOpen ? 4.5f : -4.5f};
    const CDoorEvent *begin = bOpen ? std::begin(openEvents) : std::begin(closeEvents);
    const CDoorEvent *end = bOpen ? std::end(openEvents) : std::end(closeEvents);
    const CDoorEvent *event = std::find_if(begin, end, [&](const CDoorEvent &e) { return e.cAnimation == cAnimation; });
    return event != end ? *event : CDoorEvent{cAnimation, CDoorEvent::DOOR_ONE, nullptr, 0.0f, 0.0f};
}

static void OpenDoor(CHuman &human) {
    const CRC cAnimation = human.GetCurrentAnimCRC();
    if (cAnimation == CRC("sr_cin_sims_01") || cAnimation == CRC("sr_cin_hyde_01"))
        human.SetProp(CRC("VEH_PSRV2"));
    const CDoorEvent event = FindDoorEvent(cAnimation, true);
    const ZeroVector3 kUp(0.0f, 1.0f, 0.0f), kSide(0.0f, 0.0f, 1.0f);
    switch (event.eKind) {
    case CDoorEvent::DOOR_ONE:
        if (event.pDoor)
            human.SwingDoorOpen(event.pDoor, kUp, event.fRotation, event.fVelocity, false);
        break;
    case CDoorEvent::DOOR_BACK:
        if (!human.SwingDoorOpen(DOOR_BACK, kSide, event.fRotation, event.fVelocity, true))
            human.SwingDoorOpen(DOOR_BACK_DAMAGED, kSide, event.fRotation, event.fVelocity, false);
        break;
    case CDoorEvent::DOOR_BUS:
        for (int i = 0; i < 4; i++)
            human.SwingDoorOpen(DOORS_BUS[i], kUp, event.fRotation, i & 1 ? event.fVelocity : -event.fVelocity, false);
        break;
    case CDoorEvent::DOOR_INTO:
        if (!human.SwingDoorOpen(HUMVEE_RIGHT, kUp, 1.57f, event.fVelocity, true))
            human.SwingDoorOpen("door1", kUp, event.fRotation, event.fVelocity, false);
        break;
    }
}

static void CloseDoor(CHuman &human) {
    const CDoorEvent event = FindDoorEvent(human.GetCurrentAnimCRC(), false);
    switch (event.eKind) {
    case CDoorEvent::DOOR_ONE:
        if (event.pDoor)
            human.SwingDoorClose(event.pDoor, false, event.fVelocity);
        break;
    case CDoorEvent::DOOR_BACK:
        if (!human.SwingDoorClose(DOOR_BACK, true, event.fVelocity))
            human.SwingDoorClose(DOOR_BACK_DAMAGED, false, event.fVelocity);
        break;
    case CDoorEvent::DOOR_BUS:
        for (int i = 0; i < 4; i++)
            human.SwingDoorClose(DOORS_BUS[i], false, i & 1 ? event.fVelocity : -event.fVelocity);
        break;
    case CDoorEvent::DOOR_INTO:
        if (!human.SwingDoorClose("door1", true, event.fVelocity))
            human.SwingDoorClose(HUMVEE_RIGHT, false, event.fVelocity);
        break;
    }
}

void CHuman::HandleEvent(CRC event, CRC params) {
    if (_bSkipAllEvents)
        return;
    const bool bLeft = params == CRC("left");
    switch (event.crc) {
    case CRC("door_open").crc:
        OpenDoor(*this);
        break;
    case CRC("door_close").crc:
        CloseDoor(*this);
        break;
    case CRC("footstep").crc:
        OnStepEvent(ToVector3(_pCog->_WorldMtx.posit___), params);
        break;
    case CRC("footstepl").crc:
        OnStepEvent(ToVector3(_pCtLeftFoot->_WorldMtx.posit___), params);
        break;
    case CRC("footstepr").crc:
        OnStepEvent(ToVector3(_pCtRightFoot->_WorldMtx.posit___), params);
        break;
    case CRC("sound").crc:
        if (ZeroTime::GetSimTime().GetTime() >= 1.0f)
            GetSoundSource()->Play(params);
        break;
    case CRC("cin_event").crc:
        CCinematicManager::Get().TriggerEvent(params);
        break;
    case 0x744e9d42:
        SetDamageState(DMG_DEAD);
        break;
    case CRC("forcevisible").crc:
        CSceneManager::Get().ForceBoundVisible(this);
        break;
    case CRC("enablephysics").crc:
        _pPhysics->_bActive = true;
        break;
    case CRC("disablephysics").crc:
        _pPhysics->_bActive = false;
        break;
    case CRC("hm_show").crc:
        _pAISoldier->_pCore->_pScript->SetActive(true);
        break;
    case CRC("hm_hide").crc:
        SetEnteringVehicle(false);
        SetRidingInVehicle(true);
        break;
    case CRC("cell_grab").crc:
        if (_pCellphone)
            break;
        _pCellphone = LoadMesh(nullptr, params, false);
        if (!_pCellphone)
            break;
        _pCellphone->SetLocalMatrix(GetIdentityMatrix());
        if (_pCellphone->GetChild())
            _pCellphone->GetChild()->SetLocalMatrix(GetIdentityMatrix());
        _pCellphone->Attach(_pCtLeftGrabBone);
        break;
    case CRC("cell_release").crc:
        if (_pCellphone) {
            _pCellphone->Detach();
            ReleaseObject(_pCellphone);
        }
        break;
    case CRC("smokegetpack").crc:
        SmokeGetPack(bLeft);
        break;
    case CRC("smokereleasepack").crc:
        SmokeReleasePack();
        break;
    case CRC("smokegrabcigarette").crc:
        SmokeGrabCigarette(bLeft);
        break;
    case CRC("smokemouthcigarette").crc:
        SmokeMouthCigarette();
        break;
    case CRC("smokelightmatch").crc:
        SmokeLightMatch(bLeft);
        break;
    case CRC("smokelightcigarette").crc:
        SmokeLightCigarette();
        break;
    case CRC("smokethrowmatch").crc:
        SmokeThrowMatch();
        break;
    case CRC("smokeexhale").crc:
        SmokeExhale();
        break;
    case CRC("smokethrowcigarette").crc:
        SmokeThrowCigarette();
        break;
    default:
        break;
    }
}

const ZeroVector3 &CHuman::GetCurrPosition() const {
    return _CurPos;
}

void CHuman::SetCurrPosition(const ZeroVector3 &pos) {
    _lasFramePos = _CurPos;
    _CurPos = pos;
    ZeroMatrix m = YawMatrix(_CurAngle);
    m.posit___ = ZeroVector4(_CurPos, 1.0f);
    SetLocalMatrix(m);
    if (!_pAnim) {
        _GroinPos = ZeroVector3(_CurPos.x, _CurPos.y + 1.0f, _CurPos.z);
        return;
    }
    // Where the hips are in a straight line from the animation's first to its last frame
    const float time = _pAnim->_Time / _pAnim->_Duration, rest = 1.0f - time;
    g_AnimCache.UnpackAnim(_pAnim->_pAnim);
    const CAnimTrack *track = _pAnim->_pAnim->Get(1);
    const ZeroVector3 end = track->GetPosition(1.0f, &_Animations->_pBones[1]._DefPos);
    const ZeroVector3 start = track->GetPosition(0.0f, &_Animations->_pBones[1]._DefPos);
    const float x = start.x * rest + end.x * time, y = start.y * rest + end.y * time, z = start.z * rest + end.z * time;
    _GroinPos = ZeroVector3(m.right___.x * z + m.up___.x * y + m.front___.x * x + m.posit___.x,
            m.right___.y * z + m.up___.y * y + m.front___.y * x + m.posit___.y,
            m.right___.z * z + m.up___.z * y + m.front___.z * x + m.posit___.z);
}

float CHuman::GetOrientation() const {
    return _RequestedDir;
}

bool CHuman::HasOrientation() const {
    return _HasRequestedDir;
}

float CHuman::GetCurrOrientation() const {
    return _CurAngle;
}

ZeroVector3 CHuman::GetWaypoint() {
    return _CurWaypoint.ptr ? _CurWaypoint.ptr->info._Pos : _CurPos;
}

bool CHuman::ReachedWaypoint() {
    return !_CurWaypoint.ptr;
}

void CHuman::SetStairsInfo(CHuman::TStairsDir dir, float yStart, float yStop) {
    _StairsStart = yStart - 0.1f;
    _StairsEnd = yStop - 0.1f;
    _StairsDir = dir;
}

TIdlePosture CHuman::GetIdlePosture() const {
    return _IdleReq;
}

TMovePosture CHuman::GetMovePosture() const {
    return _MoveReq;
}

ZeroVector3 CHuman::GetHeadPos() {
    if (_pAnim->_Mode != MODE_IDLE || _bUseRagdoll) {
        if (!own_work::IsActive())
            _HeadIdle = IDLE_NONE;
        return ToVector3(_pCtHead->_WorldMtx.posit___);
    }
    // While he stands idle his head counts as still: where it was when the game asked first
    if (own_work::IsActive())
        return _HeadIdle != _pAnim->_Idle || _pAISoldier->_pVehicle ? ToVector3(_pCtHead->_WorldMtx.posit___) : _HeadPos;
    if (_HeadIdle != _pAnim->_Idle || _pAISoldier->_pVehicle)
        _HeadPos = ToVector3(_pCtHead->_WorldMtx.posit___);
    _HeadIdle = _pAnim->_Idle;
    return _HeadPos;
}

bool CHuman::IsHeadPosKept() const {
    if (own_work::IsActive())
        return true;
    if (_pAnim->_Mode != MODE_IDLE || _bUseRagdoll)
        return _HeadIdle == IDLE_NONE;
    return _HeadIdle == _pAnim->_Idle && !_pAISoldier->_pVehicle;
}

void CHuman::SetOrientation(const ZeroVector3 &Dir) {
    _HasRequestedDir = true;
    _RequestedDir = Zero_atan2(Dir.x, Dir.z);
}

void CHuman::SetOrientation(const float angle) {
    _HasRequestedDir = true;
    _RequestedDir = angle;
}

bool CHuman::SwingDoor(const char *sDoor, const ZeroVector3 &vAxis, float fTotalRotation, float fVel, bool bSilent) {
    return SwingDoorOpen(sDoor, vAxis, fTotalRotation, fVel, bSilent);
}

bool CHuman::SwingDoorOpen(const char *sDoor, const ZeroVector3 &vAxis, float fTotalRotation, float fVel, bool bSilent) {
    CProp *pProp = GetProp();
    return pProp && pProp->AddDoorSwingOpen(vAxis, fVel, fTotalRotation, CRC(sDoor), bSilent);
}

bool CHuman::SwingDoorClose(const char *sDoor, bool bSilent, float fVelocity) {
    CProp *pProp = GetProp();
    return pProp && pProp->AddDoorSwingClose(CRC(sDoor), bSilent, fVelocity);
}

void CHuman::SetDummyVisible(bool bDummyVisible, CRC cAnimation) {
    CProp *pProp = GetProp();
    if (!pProp)
        return;
    CRC cDummy;
    switch (cAnimation.crc) {
    case CRC("lb2_enter").crc:
    case CRC("sld1_exit_soldier_lb2").crc:
    case CRC("sld1_enter_soldier_lb").crc:
        return;
    case CRC("rf_enter").crc:
    case CRC("sld1_enter_soldier_rf").crc:
    case CRC("sld1_exit_soldier_rf").crc:
        cDummy = CRC("dummy2");
        break;
    case CRC("rb_enter").crc:
    case CRC("sld1_enter_soldier_rb").crc:
    case CRC("sld1_exit_soldier_rb").crc:
        cDummy = CRC("dummy3");
        break;
    case CRC("lb_exit_gun").crc:
    case CRC("sld1_humgun_get_out_lb").crc:
    case CRC("sld1_humgun_get_in_lb").crc:
    case CRC("lb_enter_gun").crc:
    case CRC("lb_enter").crc:
    case CRC("sld1_exit_soldier_lb").crc:
        cDummy = CRC("dummy4");
        break;
    default:
        break;
    }
    if (ZeroObject *pDummy = static_cast<ZeroObject *>(pProp->Find(cDummy)))
        pDummy->SetHidden(!bDummyVisible);
}

bool CHuman::IsIdle() {
    return _pAnim->_Mode == MODE_IDLE;
}

bool CHuman::IsTransition() {
    return _pAnim->_Mode == MODE_TRANSITION;
}

bool CHuman::IsCustomIdle() {
    return _pAnim && _pAnim->_Mode == MODE_CUSTOM_IDLE;
}

bool CHuman::IsCinematicIdle() {
    return _pAnim && _pAnim->_Mode == MODE_CIN_IDLE;
}

bool CHuman::IsModeCustom() {
    return _pAnim && _pAnim->_Mode == MODE_CUSTOM;
}

bool CHuman::IsPlayingTrigger() {
    return _pAnim && (_pAnim->_Mode == MODE_TRIGGER || _pAnim->_Mode == MODE_CUSTOM || _pAnim->_Mode == MODE_CUSTOM_IDLE ||
                             _pAnim->_Mode == MODE_CIN_IDLE);
}

bool CHuman::IsIdle(TIdlePosture idle) {
    return !_pAnim || (_pAnim->_Mode == MODE_IDLE && _pAnim->_Idle == idle);
}

bool CHuman::IsMoving() {
    return _pAnim && (_pAnim->_Mode == MODE_MOVE || _pAnim->_Mode == MODE_START || _pAnim->_Mode == MODE_STOP ||
                             _pAnim->_Mode == MODE_ADJUST);
}

bool CHuman::IsInRadioPosture() {
    return _IdleReq >= IDLE_KNL_RADIO && _IdleReq <= IDLE_STD_RADIO_LISTEN;
}

void CHuman::ExitRadioPosture() {
    if (_IdleReq == IDLE_KNL_RADIO || _IdleReq == IDLE_KNL_RADIO_LISTEN)
        SetIdlePosture(IDLE_KNL);
    else if (_IdleReq == IDLE_STD_RADIO || _IdleReq == IDLE_STD_RADIO_LISTEN)
        SetIdlePosture(IDLE_STD);
}

void CHuman::SetIdlePosture(TIdlePosture posture) {
    if (posture == IDLE_NONE)
        return;
    if (_StopIdleReq == IDLE_NONE)
        _IdleReq = posture;
    else
        _StopIdleReq = posture;
}

static float HashStateWaypoint(const CHuman::CWaypoint &w) {
    return w._Distance + w._Normal.z + w._Normal.y + w._Normal.x + w._Pos.z + w._Pos.y + w._Pos.x;
}

uint32_t CHuman::HashState() {
    int state = _bDetected + _bIsInvincible + _bInflictsDamage + _Stopping + _HasRequestedDir + _HeadIdle + _DmgState +
            _StairsDir + _StopIdleReq + _MoveReq + _IdleReq;
    float sum = _LastSpeed + _StairsEnd + _StairsStart + _RequestedStopDir + _RequestedDir + _CurAngle;
    sum = (_CurWaypoint.ptr ? HashStateWaypoint(_CurWaypoint.ptr->info) : 0.0f) + sum;
    for (auto *node = _Path.first; node; node = node->next)
        sum = HashStateWaypoint(node->info) + sum;
    uint32_t names = 0;
    for (const CAnim *anim = _pAnim; anim; anim = anim->_Next) {
        if (anim->_pAnim2)
            names += anim->_pAnim2->_NameCRC.crc;
        // (the way left counts its x twice and its y not at all)
        sum = anim->_TransLeft.x * 2.0f + anim->_TurnLeft + anim->_TransLeft.z + anim->_MoveAngle + anim->_StartAngle +
                anim->_MoveScale + anim->_TurnScale + anim->_OutBlend + anim->_InBlend + anim->_Duration + anim->_Blend +
                anim->_Time + sum;
        names += anim->_pAnim->_NameCRC.crc;
        state += anim->_Trigger + anim->_Lf + anim->_Idle + anim->_Mode;
    }
    return FloatBits(sum) + names + static_cast<uint32_t>(state);
}

void CHuman::Activate() {
    _bHumanActive = true;
}

void CHuman::DeActivate() {
    ReleaseSoundSource();
    if (_AnimHead)
        _AnimHead->StopAnimation();
    _bHumanActive = false;
    ResetIdle();
}

float CHuman::CalcCameraProximity() {
    const ZeroVector3 kCamera = ToVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___);
    if (_LocalMtx.size.w < (kCamera - GetSpherePosition()).GetLength())
        return 1.0f;
    float fNearest = 1.0f;
    for (const CCollisionBone &bone : _collBones) {
        ZeroVector3 kClosest;
        ZeroPointRayDistance(kCamera, ToVector3(bone.locObj[0]->_WorldMtx.posit___),
                ToVector3(bone.locObj[1]->_WorldMtx.posit___), kClosest);
        const float fDistance = (kCamera - kClosest).GetLength() / (bone.cylinderRadius * 3.0f);
        if (fDistance < fNearest)
            fNearest = fDistance;
    }
    return fNearest < 1.0f ? g_HumanMinAlpha : fNearest;
}

float &CHuman::ShownAlpha() {
    const int player = local_players::Current();
    return player ? _OthersAlpha[player - 1] : _Alpha;
}

void CHuman::UpdateAlpha(float dt) {
    local_players::ForEach([&] { UpdateShownAlpha(ShownAlpha(), dt); });
}

void CHuman::UpdateShownAlpha(float &fAlpha, float dt) {
    float fTarget = _Flags & 2 ? 0.0f : CalcCameraProximity();
    if (*_bNoTransparencies || _HideHeadDelay > 0)
        fTarget = fAlpha = 1.0f;
    if (fAlpha > fTarget)
        fAlpha = std::clamp(fAlpha - dt * ALPHA_SPEED, fTarget, 1.0f);
    else if (fAlpha < fTarget) {
        const float fNext = dt * ALPHA_SPEED + fAlpha;
        fAlpha = fNext < g_HumanMinAlpha ? g_HumanMinAlpha : std::min(fNext, fTarget);  // (the least one also above the target)
    }
    if (fAlpha < 0.0001f)
        fAlpha = 0.0f;
    else if (fAlpha > 1.0f)
        fAlpha = 1.0f;
}

void CHuman::UpdateHead(float dt) {
    if (!_AnimHead)
        return;
    if (_DmgState >= DMG_IMMOBILE) {
        _AnimHead->StopAnimation();
        dt = 0.0f;                          // the eyes of a man on the ground stand still
    }
    _AnimHead->Update(dt, _Alpha < 1.0f);
}

void CHuman::PreRender() {
    if (!IsRidingInVehicle())
        return;
    CProp *pProp = GetProp();
    if (!pProp)
        return;
    const ZeroMatrix m = _RidingMat * pProp->_WorldMtx;
    _CurPos = ToVector3(m.posit___);
    SetLocalMatrix(m);
    UpdateWorldMatrix(true);
    _pPhysics->_position = _CurPos;
    SetInitialOrientation(ToVector3(m.right___));
    if (_pRagdoll)
        _pRagdoll->UpdateBones(0.0f);
}

// Shows one of a part's levels of detail and hides the others
template <size_t N>
static ZeroObject *ShowLOD(ZeroObject *const (&apLods)[N], int lod) {
    ZeroObject *pShown = apLods[std::min(static_cast<size_t>(lod), N - 1)];
    const bool bWasHidden = pShown->_Flags & 2;
    for (ZeroObject *pLod : apLods)
        pLod->SetHidden(pLod != pShown);
    if (bWasHidden)
        pShown->UpdateWorldMatrix(true);
    return pShown;
}

void CHuman::UpdateHuman(float dt, bool aObj) {
    if (aObj)
        CAnimObject::Update();
    UpdateHead(dt);
    UpdateAlpha(dt);
    UpdateSoundSource(dt);
    if (_pAnim->_Mode != MODE_IDLE)
        _HeadIdle = IDLE_NONE;
    const int lod = _bForceLOD ? 0 : _CurLOD;
    if (_pLod1)
        ShowLOD({_pLod1, _pLod2, _pLod3}, lod);
    if (_pHeadLod1) {
        const bool bNear = ShowLOD({_pHeadLod1, _pHeadLod2, _pHeadLod3}, lod) == _pHeadLod1;
        if (_pHelmetLod1 && bNear == static_cast<bool>(_pHelmetLod1->_Flags & 2)) {
            _pHelmetLod1->SetHidden(!bNear);
            if (bNear)
                _pHelmetLod1->UpdateWorldMatrix(true);
        }
    }
    if (_pGunLod1)
        ShowLOD({_pGunLod1, _pGunLod2}, lod);
    if (_pShadowLod1)
        ShowLOD({_pShadowLod1, _pShadowLod2}, lod);
    if (_pHeadShadowLod1)
        ShowLOD({_pHeadShadowLod1, _pHeadShadowLod2, _pHeadShadowLod3}, lod);
}

void CHuman::ForceLowDetail() {
    for (ZeroObject *pHidden : {_pLod1, _pLod2, _pHeadLod1, _pHeadLod2, _pGunLod1, _pHelmetLod1, _pShadowLod1,
                 _pHeadShadowLod1, _pHeadShadowLod2})
        if (pHidden)
            pHidden->SetHidden(true);
    for (ZeroObject *pShown : {_pLod3, _pHeadLod3, _pGunLod2, _pShadowLod2, _pHeadShadowLod3})
        if (pShown)
            pShown->SetHidden(false);
}

void CHuman::Render(uint32_t flags) {
    const bool bHider = local_players::Current() == _HeadHider;
    if (_HideHeadDelay > -2 && bHider)
        _HideHeadDelay--;
    if (_HideHeadDelay == -1 && _AnimHead && bHider) {
        Ahead::Get().Close();  // it reads flags and places
        _AnimHead->SetHidden(_HideHead);
        if (!_HideHead)
            UpdateWorldMatrix(true);
    }
    if (_HideHead && _AnimHead && split_screen::IsActive()) {
        Ahead::Get().Close();
        _AnimHead->SetHidden(bHider);
        if (!bHider)
            UpdateWorldMatrix(true);
    }
    const float fAlpha = ShownAlpha();
    if (!(fAlpha > 0.0f))
        return;
    ZeroVideo &kVideo = *ZeroVideo::GetVideo();
    const float fOldDamage = kVideo._DmgBlend[3];
    if (CGameWorld::_bGoreOption && (_DmgState == DMG_DEAD || _DmgState == DMG_IMMOBILE || g__bForceBloody)) {
        // The blood spreads over one of the parts of the damage texture
        if (_DmgGroup < 0.0f) {
            static constexpr float lut[25] = {8, 6, 4, 2, 0, 6, 4, 2, 0, 8, 4, 2, 0, 8, 6, 2, 0, 8, 6, 4, 0, 8, 6, 4, 2};
            _DmgGroup = lut[CRandomManager::Get().GetEffectsRand().GetRand(25)];
            _DmgValue = 0.99607843f;
        } else {
            _DmgValue = std::max(_DmgValue - BLOOD_SPEED * picture::g_fStep, 0.0f);
        }
        kVideo._DmgBlend[3] = _DmgValue + _DmgGroup;
    } else {
        kVideo._DmgBlend[3] = _DmgValue;
    }
    if (fAlpha < 1.0f) {
        const ZeroColor kOldColor = kVideo._TweakColor;
        kVideo._TweakColor = ZeroColor(255, 255, 255, static_cast<unsigned char>(fAlpha * 255.0f));
        ZeroObject::Render(flags);
        kVideo._TweakColor = kOldColor;
    } else {
        ZeroObject::Render(flags);
    }
    kVideo._DmgBlend[3] = fOldDamage;
}

CInventory *CHuman::GetInventory() {
    if (!_pAISoldier)
        return nullptr;
    CAITeam *pTeam = _pAISoldier->GetTeam();
    if (!pTeam)
        return nullptr;
    if (pTeam->GetRoot() == pTeam && pTeam->_Flags >> 12 & 1)
        pTeam = _pAISoldier->GetBuddyTeam();
    return pTeam->_pInventory;
}

void CHuman::ReleaseSoundSource() {
    if (!_pSoundSource)
        return;
    _pSoundSource->Detach();
    ReleaseObject(_pSoundSource);
}

void CHuman::UpdateSoundSource(float fDelta) {
    if (!_pSoundSource)
        return;
    if (_pSoundSource->IsIdle())
        _fSoundSourceIdleTime = _fSoundSourceIdleTime + fDelta;
    if (_fSoundSourceIdleTime > SOUND_IDLE_TIME)
        ReleaseSoundSource();
}

CSoundSource *CHuman::GetSoundSource() {
    CSoundEngine &kEngine = CSoundEngine::Get();
    if (_DmgState >= DMG_IMMOBILE) {
        ReleaseSoundSource();
        return kEngine.GetTemp3DSource(GetHeadPos(), SOUNDSOURCEPRIORITY_MEDIUM);
    }
    if (!_pSoundSource) {
        _pSoundSource = kEngine.Get3DSource(SOUNDSOURCEPRIORITY_HIGH);
        _pSoundSource->Attach(_pCtHead);
    }
    _fSoundSourceIdleTime = 0.0f;
    return _pSoundSource;
}

void CHuman::OnStepEvent(const ZeroVector3 &kPos, CRC crcStep) {
    if (ZeroTime::GetSimTime().GetTime() < 1.0f)
        return;
    CHavokUtils::CCastResult kResult(8);
    if (!CHavokUtils::CastRay(kPos, ZeroVector3(kPos.x, kPos.y - 1.0f, kPos.z), kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
        return;
    const char *pGround = "_concrete", *pStep = "", *pEffect = nullptr;
    switch (kResult._eMaterial) {
    case 1:
    case 2:
        pGround = "_metal";
        break;
    case 10:
        pGround = "_tile";
        break;
    case 12:
    case 13:
        pGround = "_dirt";
        break;
    default:
        break;
    }
    switch (crcStep.crc) {
    case CRC("fs").crc:
        if (kResult._eMaterial != 1 && kResult._eMaterial != 2)
            pEffect = "step_dirt";
        break;
    case CRC("fs_lite").crc:
        pStep = "_lite";
        break;
    case CRC("fs_double").crc:
        pStep = "_double";
        break;
    case CRC("scuff").crc:
        pStep = "_scuff";
        break;
    case CRC("scuff_lite").crc:
        pStep = "_scuff_lite";
        break;
    case CRC("slide").crc:
        pStep = "_slide";
        break;
    case CRC("slide_lite").crc:
        pStep = "_slide_lite";
        break;
    default:
        break;
    }
    char szSound[256];
    std::snprintf(szSound, sizeof szSound, "%s%s%s%s", GetAnimationSoundPrefix(), "_fs", pGround, pStep);
    CSoundEngine::Get().GetTemp3DSource(kPos, SOUNDSOURCEPRIORITY_LOW)->Play(CRC(szSound));
    if (!pEffect)
        return;
    ZeroMatrix m = GetIdentityMatrix();
    m.posit___ = ZeroVector4(kPos, 1.0f);
    if (!split_screen::Any([&] {
            return ZeroSphere(m, ZeroVector4(1.0f, 1.0f, 1.0f, 1.0f)).VisibilityTest(ZeroVideo::GetVideo()->_pCamera, m) > 0;
        }))
        return;
    if (CParticleEffect *pParticles = CParticleManager::Get().CreateEffect(CRC(pEffect), kPos))
        pParticles->EnableWinds(0.0f);
}

ZeroObject *CHuman::GetBoneFromBodyPart(TBodyPart eBodyPart) {
    static constexpr int aIndexMap[BODYPART_COUNT] = {10, 5, 8, 6, 9, 7, 3, 1, 4, 2};
    return _collBones[aIndexMap[eBodyPart]].locObj[0];
}

void CHuman::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass != LSP_SAVE && pass != LSP_LOAD)
        return;
    const bool bSave = pass == LSP_SAVE;
    CBitStream &s = *pStream;
    const auto F = [&](float &value) { bSave ? s.WriteF32(value) : void(value = s.ReadF32()); };
    const auto B = [&](bool &value) { bSave ? s.WriteBit(value) : void(value = s.ReadBit()); };
    const auto C = [&](CRC &value) { bSave ? s.WriteCRC(value) : void(value = s.ReadCRC()); };
    const auto V = [&](ZeroVector3 &value) { bSave ? s.WriteVector3(value) : void(value = s.ReadVector3()); };
    const auto I = [&](auto &value) {
        bSave ? s.WriteI32(static_cast<uint32_t>(value))
              : void(value = static_cast<std::remove_reference_t<decltype(value)>>(static_cast<int>(s.ReadI32())));
    };
    const auto A = [&](CAnimation *&pAnimation) {
        CRC name = pAnimation ? pAnimation->_NameCRC : CRC();
        C(name);
        if (!bSave)
            pAnimation = name.NotEmpty() ? FindLoadAnimation(name) : nullptr;
    };
    if (_AnimHead)
        _AnimHead->LoadSave(pStream, pass);
    if (_pRagdoll)
        bSave ? _pRagdoll->Save(pStream) : _pRagdoll->Load(pStream);
    bSave ? _pPhysics->Save(pStream) : _pPhysics->Load(pStream);
    F(_CurAngle);
    V(_CurPos);
    V(_lasFramePos);
    if (bSave)
        s.WriteVector4(_LocalMtx.size);
    else
        SetSphereSize(s.ReadVector4());
    Moved();
    V(_LocalMtx.offset);
    F(_StairsBlend);
    B(_bHumanActive);
    C(_crcProp);
    B(_bIsExitingVehicle);
    B(_bIsEnteringVehicle);
    B(_bIsRidingInVehicle);
    if (!bSave && _bIsRidingInVehicle)
        CPropManager::Get().AddHuman(this);
    F(_TweakSpeed);
    I(_IdleReq);
    F(_RequestedDir);
    B(_HasRequestedDir);
    I(_MoveReq);
    F(_RequestedStopDir);
    I(_StopIdleReq);
    B(_Stopping);
    I(_StairsDir);
    F(_StairsStart);
    F(_StairsEnd);
    V(_EndDir);
    F(_LastSpeed);
    I(_DmgState);
    F(_fStiffTime);
    F(_fRagdollTime);
    for (ZeroVector3 &pos : _aLimbPositions)
        for (float *value : {&pos.x, &pos.y, &pos.z})
            bSave ? s.WriteData(value, sizeof *value) : s.ReadData(value, sizeof *value);
    F(_fAccumulatedLimbMovement);
    F(_fLimbMovementTimer);
    B(_bUseRagdoll);
    V(_GroinPos);
    V(_HeadPos);
    I(_HeadIdle);
    F(_MovingTimeScale);
    B(_bPhysical);
    B(_bDetected);
    F(_Alpha);
    F(_DmgValue);
    F(_DmgGroup);
    B(_bInflictsDamage);
    B(_bIsInvincible);
    B(_bIsSpawnable);
    C(_cCinematicAnimSet);
    const uint32_t bones = static_cast<uint32_t>(_Animations->_BoneCount);
    const uint32_t posBytes = bones * static_cast<uint32_t>(sizeof *_OldPos), rotBytes = bones * static_cast<uint32_t>(sizeof *_OldRot);
    bSave ? s.WriteData(_OldPos, posBytes) : s.ReadData(_OldPos, posBytes);
    bSave ? s.WriteData(_OldRot, rotBytes) : s.ReadData(_OldRot, rotBytes);

    // The queue, ended by a mode that there is not
    const auto Anim = [&](CAnim &anim) {
        I(anim._Idle);
        F(anim._Time);
        A(anim._pAnim);
        A(anim._pAnim2);
        F(anim._Blend);
        I(anim._BlendType);
        F(anim._Duration);
        F(anim._InBlend);
        F(anim._OutBlend);
        F(anim._TurnScale);
        F(anim._MoveScale);
        I(anim._Lf);
        F(anim._StartAngle);
        F(anim._MoveAngle);
        V(anim._TransLeft);
        F(anim._TurnLeft);
        I(anim._Trigger);
    };
    if (bSave) {
        for (CAnim *anim = _pAnim; anim; anim = anim->_Next) {
            s.WriteI32(anim->_Mode);
            Anim(*anim);
        }
        s.WriteI32(0xffffffff);
    } else {
        ClearQueue();
        for (uint32_t mode; (mode = s.ReadI32()) != 0xffffffff;) {
            CAnim *anim = new CAnim;
            (_pAnim ? _pAnimLast->_Next : _pAnim) = anim;
            _pAnimLast = anim;
            anim->_Mode = static_cast<TAnimMode>(mode);
            anim->_pAnim = anim->_pAnim2 = nullptr;
            Anim(*anim);
            anim->_Next = nullptr;
        }
    }

    // The way and where on it he is
    int count = 0, current = -1;
    if (bSave)
        for (auto *node = _Path.first; node; node = node->next, count++)
            if (node == _CurWaypoint.ptr)
                current = count;
    I(count);
    I(current);
    const auto Waypoint = [&](CWaypoint &waypoint) {
        V(waypoint._Pos);
        V(waypoint._Normal);
        F(waypoint._Distance);
    };
    if (bSave) {
        for (auto *node = _Path.first; node; node = node->next)
            Waypoint(node->info);
    } else {
        _Path.RemoveAll();
        _CurWaypoint = {};
        for (int i = 0; i < count; i++) {
            CWaypoint waypoint;
            Waypoint(waypoint);
            _Path.Append(waypoint);
            if (i == current)
                _CurWaypoint = _Path.GetTail();
        }
    }
    A(_CustomIdle);

    if (!bSave) {
        ZeroMatrix m = YawMatrix(_CurAngle);
        m.posit___ = ZeroVector4(_CurPos, 1.0f);
        SetLocalMatrix(m);
    }
    for (uint32_t i = 0; i < bones; i++) {
        ZeroObject *pObject = _Objects[i];
        if (!pObject)
            continue;
        // A bone's place only where it is not that of the set
        ZeroMatrix m = bSave ? static_cast<const ZeroMatrix &>(pObject->_LocalMtx) : GetIdentityMatrix();
        for (ZeroVector4 *row : {&m.front___, &m.up___, &m.right___}) {
            F(row->x);
            F(row->y);
            F(row->z);
        }
        ZeroVector3 pos = ToVector3(m.posit___);
        const ZeroVector3 &rest = _Animations->_pBones[i]._DefPos;
        bool moved = !(pos == rest);
        B(moved);
        if (moved)
            V(pos);
        else
            pos = rest;
        if (!bSave) {
            m.posit___ = ZeroVector4(pos, 1.0f);
            pObject->SetLocalMatrix(m);
        }
    }
    if (!bSave)
        UpdateWorldMatrix(true);
    if (_bIsRidingInVehicle) {
        if (bSave)
            s.WriteMatrix(_RidingMat);
        else
            _RidingMat = s.ReadMatrix();
    }
}

ZeroVector3 CHuman::GetNeckPos() {
    return _pCtNeck ? ToVector3(_pCtNeck->_WorldMtx.posit___) : ZeroVector3(0.0f, 0.0f, 0.0f);
}

void CHuman::BulletHit(const ZeroVector3 &kFrom, const ZeroVector3 &kTo) {
    if (_DmgState < DMG_IMMOBILE)
        return;
    if (_pRagdoll) {
        ZeroVector3 kForce = (kTo - kFrom).GetNormalize() * 3.0f;
        // High above the ground he falls towards the shooter
        if (_CurPos.y > 3.0f)
            kForce = ZeroVector3(0.0f - kForce.x, kForce.y, 0.0f - kForce.z);
        _pRagdoll->_fActivationImpulse = 0.2f;
        _pRagdoll->_kActivationImpulsePosition = kTo;
        _pRagdoll->_kActivationImpulseForce = kForce;
    }
    if (!CGameWorld::_bGoreOption)
        return;
    CHavokUtils::CCastResult kResult(0x13);
    if (!CHavokUtils::CastRay(kFrom, kTo, kResult, HK_LAYER_RAYCAST_CHARACTERONLY, 0) &&
            !CHavokUtils::CastRay(kFrom, GetHeadPos(), kResult, HK_LAYER_RAYCAST_CHARACTERONLY, 0))
        return;
    if (!kResult._pObject)
        return;
    const ZeroMatrix &m = kResult._pObject->_WorldMtx;
    const ZeroVector3 kLocalPoint = m.UntransformVector(kResult._kPoint);
    const ZeroVector3 &n = kResult._kNormal;
    const ZeroVector3 kLocalNormal(m.front___.z * n.z + m.front___.y * n.y + m.front___.x * n.x,
            m.up___.z * n.z + m.up___.y * n.y + m.up___.x * n.x,
            m.right___.z * n.z + m.right___.y * n.y + m.right___.x * n.x);
    CParticleEffect *pEffect = CParticleManager::Get().CreateEffect(CRC("bullet_hit_flesh"), kLocalPoint, kLocalNormal);
    pEffect->Attach(kResult._pObject);
    pEffect->EnableWinds(0.0f);
}

void CHuman::ActivateRagdoll() {
    ReleaseSoundSource();
    ResetRagdoll();
    if (!_pRagdoll)
        return;
    SetDefaultPose(*this);
    for (CHavokBody *pLimb : {_pRagdoll->_pLeftArm, _pRagdoll->_pRightArm, _pRagdoll->_pLeftFoot, _pRagdoll->_pRightFoot})
        if (pLimb)
            _pRagdoll->FreeFromGeometry(pLimb);
    _pRagdoll->_pSkeleton->SetupPosture(CRagdollSkeleton::POSTURE_CUSTOM, this);
    _pRagdoll->Activate();
    _pRagdoll->EnablePosture(CRagdollSkeleton::POSTURE_CUSTOM, 0.1f, 0.0f);
    _pRagdoll->EnablePosture(CRagdollSkeleton::POSTURE_CUSTOM, 0.0f, 2.0f);
}

void CHuman::ResetRagdoll() {
    _bUseRagdoll = true;
    _bPhysical = false;
    _fStiffTime = 0.0f;
    _fRagdollTime = 0.0f;
}

void CHuman::DeactivateRagdoll(bool bSetAnimModeToIdle) {
    if (!_bUseRagdoll)
        return;
    const ZeroMatrix &m = GetWorldMatrixSlow();
    _CurAngle = _RequestedDir = ZeroQuaternion(m).GetRotY();
    _CurPos = ToVector3(m.posit___);
    _bUseRagdoll = false;
    if (_pAnim && bSetAnimModeToIdle)
        _pAnim->_Mode = MODE_IDLE;
    _bPhysical = true;
    if (!_pRagdoll)
        return;
    if (_pAISoldier && _pAISoldier->_pCore->_pScript) {
        const CGroupMemberScript *pScript =
                static_cast<CHumanScript *>(_pAISoldier->_pCore->_pScript)->GetGroupMemberScript();
        if (pScript && pScript->_eController == CEntityScript::CONTROLLER_HUMAN && !_pRagdoll->ValidatePosition())
            _pRagdoll->RestorePosition(-1.0f);
    }
    _pRagdoll->Deactivate();
}

void CHuman::UpdateBound() {
    const ZeroMatrix &m = _WorldMtx;
    const auto Local = [&](const ZeroObject *pObject) {
        const float x = pObject->_WorldMtx.posit___.x - m.posit___.x, y = pObject->_WorldMtx.posit___.y - m.posit___.y,
                    z = pObject->_WorldMtx.posit___.z - m.posit___.z;
        return ZeroVector3(m.front___.z * z + m.front___.y * y + m.front___.x * x,
                m.up___.z * z + m.up___.y * y + x * m.up___.x, m.right___.x * x + m.right___.z * z + m.right___.y * y);
    };
    const ZeroVector3 kCenter = Local(_pCog);
    ZeroVector3 kMin(kCenter.x - 0.3f, kCenter.y - 0.3f, kCenter.z - 0.3f);
    ZeroVector3 kMax(kCenter.x + 0.3f, kCenter.y + 0.3f, kCenter.z + 0.3f);
    for (const ZeroObject *pExtent : _pExtents) {
        const ZeroVector3 kLocal = Local(pExtent);
        const ZeroVector3 kVertex((kLocal.x - kCenter.x) * 1.1f + kCenter.x, (kLocal.y - kCenter.y) * 1.1f + kCenter.y,
                (kLocal.z - kCenter.z) * 1.1f + kCenter.z);
        kMin = ZeroVector3(std::min(kMin.x, kVertex.x), std::min(kMin.y, kVertex.y), std::min(kMin.z, kVertex.z));
        kMax = ZeroVector3(std::max(kMax.x, kVertex.x), std::max(kMax.y, kVertex.y), std::max(kMax.z, kVertex.z));
    }
    SetSphereExtents(kMin, kMax);
}

CRC CHuman::GetCurrentAnimCRC() const {
    return _pAnim->_pAnim->_NameCRC;
}

float CHuman::GetCurrentAnimTimeLeft() const {
    return _pAnim->_Duration - _pAnim->_Time;
}

static bool IsInSet(const CHuman &human, const AnimationSet &anims) {
    for (const CHuman::CAnim *anim = human._pAnim; anim; anim = anim->_Next)
        for (int i = 0; i < anims._AnimCount; i++)
            if (&anims._pAnimations[i] == anim->_pAnim)
                return true;
    return false;
}

// Calls a function with every man of the mission's actors, until it returns true
template <class Function>
static bool ForEachHuman(const Function &function) {
    for (auto *node = CSpawnManager::Get()._aiActorList.first; node; node = node->next)
        if (CAISoldier *pAISoldier = node->info->GetSoldierPtr(); pAISoldier && pAISoldier->_pSoldier)
            if (function(*pAISoldier->_pSoldier))
                return true;
    return false;
}

void CHuman::CheckCustomAnims(AnimationSet *anims) {
    ForEachHuman([&](CHuman &human) {
        if (IsInSet(human, *anims))
            human.ResetIdle();
        return false;
    });
}

void CHuman::CheckHeadAnims(CVOTable *table) {
    ForEachHuman([&](CHuman &human) {
        CAnimHead *pHead = human._AnimHead;
        if (pHead->_pAnim && table->HasLine(pHead->_pAnim) &&
                (human._DmgState >= DMG_IMMOBILE || pHead->PlayAnimation(pHead->_pAnim->key, pHead->_Time) == 0.0f))
            pHead->_pAnim = nullptr;
        return false;
    });
}

bool CHuman::IsAnimationSetUsed(AnimationSet *anims) {
    return ForEachHuman([&](const CHuman &human) { return IsInSet(human, *anims); });
}

void CHuman::DetachHead() {
    _AnimHead->AddRef();
    _AnimHead->Detach();
}

void CHuman::AttachHead() {
    _AnimHead->Attach(static_cast<ZeroObject *>(Find(CRC("sld1_ct_cervB"))));
    _AnimHead->Release();
}

void CHuman::MoveWeapon(CHuman::TWeaponLocation location) {
    if (!_pPrimaryWeapon)
        return;
    if (_PrimaryLocation != LOCATION_NONE) {
        _pPrimaryWeapon->AddRef();
        _pPrimaryWeapon->Detach();
    }
    if (location == LOCATION_HANDS) {
        _pPrimaryWeapon->Attach(static_cast<ZeroObject *>(Find(CRC("sld1_ac_gun_joint"))));
        _pPrimaryWeapon->Release();
        _pPrimaryWeapon->SetLocalMatrix(GetIdentityMatrix());
        _pCurrentWeapon = _pPrimaryWeapon;
    } else if (location == LOCATION_BACK) {
        _pPrimaryWeapon->Attach(static_cast<ZeroObject *>(Find(CRC("sld1_ct_thorA"))));
        _pPrimaryWeapon->Release();
        const ZeroObject *pSpine = static_cast<ZeroObject *>(_pPrimaryWeapon->Find(CRC("spine_null")));
        _pPrimaryWeapon->SetLocalMatrix(
                pSpine ? _pPrimaryWeapon->_WorldMtx * pSpine->_WorldMtx.GetInverse() : GetIdentityMatrix());
    }
    _PrimaryLocation = location;
}

void CHuman::SetSpawnable(bool bSpawnable) {
    _bIsSpawnable = bSpawnable;
}

bool CHuman::IsSpawnable() {
    return _bIsSpawnable;
}

void CHuman::SetProp(CRC crcProp) {
    _crcProp = crcProp;
}

CProp *CHuman::GetProp() const {
    return _crcProp.NotEmpty() ? CPropManager::Get().FindProp(_crcProp) : nullptr;
}

void CHuman::EnterVehicleInstant(const char *sAnimationName, AnimationSet *pAnimSet) {
    _bSkipAllEvents = true;
    if (CSoldier *pSoldier = GetSoldier())
        local_players::ForEach([&] { CHUDGPSManager::Get().ReleaseGPS(pSoldier); });
    StopMoving();
    ClearQueue();
    QueueCustomAnim(CRC(sAnimationName), pAnimSet, IDLE_NONE, IDLE_STD, false, false, nullptr);
    Update(_pAnim->_Duration * 0.999f);
    if (CRC(sAnimationName) == CRC("sld1_humgun_get_in_lb")) {
        if (CSoldier *pSoldier = GetSoldier())
            pSoldier->MountGun(true);
    } else {
        SetEnteringVehicle(false);
        SetRidingInVehicle(true);
    }
    _bSkipAllEvents = false;
}

void CHuman::SetRidingInVehicle(bool bRiding) {
    if (_bIsRidingInVehicle)
        CPropManager::Get().RemoveHuman(this);
    _bIsRidingInVehicle = bRiding;
    if (bRiding)
        CPropManager::Get().AddHuman(this);
    if (const CProp *pProp = GetProp())
        _RidingMat = _WorldMtx * pProp->_WorldMtx.GetInverse();
}

void CHuman::UpdateLimbMovement(float dt) {
    const ZeroObject *const apLimbs[6] = {_pCog, _pCtHead, _pCtRightHand, _pCtLeftHand, _pCtRightFoot, _pCtLeftFoot};
    float fMovement = 0.0f;
    for (int i = 0; i < 6; i++) {
        if (!apLimbs[i])
            continue;
        const ZeroVector3 kPos = ToVector3(apLimbs[i]->_WorldMtx.posit___);
        if (_fStiffTime >= 0.0f)
            fMovement = (kPos - _aLimbPositions[i]).GetLength() + fMovement;
        _aLimbPositions[i] = kPos;
    }
    _fAccumulatedLimbMovement = fMovement + _fAccumulatedLimbMovement;
    _fLimbMovementTimer = dt + _fLimbMovementTimer;
    if (_fLimbMovementTimer > 0.5f) {
        if (_fAccumulatedLimbMovement / _fLimbMovementTimer >= 0.05f)
            _fStiffTime = 0.0f;
        else
            _fStiffTime = _fLimbMovementTimer + _fStiffTime;
        _fAccumulatedLimbMovement = 0.0f;
        _fLimbMovementTimer = 0.0f;
    }
}

void CHuman::UpdateDeadGuy(float) {
    if (_DmgState != DMG_DEAD || !((_fStiffTime >= 0.5f && _fRagdollTime >= 3.0f) || _fRagdollTime >= 10.0f))
        return;
    CDeadGuy::AddDeadGuy(this);
    CSpawnManager::Get().KillCore(_pAISoldier->_pCore, true);
}

CHuman::CSmokingObjects::CSmokingObjects() {
    _pCigMesh = nullptr;
    _pPackMesh = nullptr;
    _pFlameFX = nullptr;
    _pExhaleFX = nullptr;
    _pSecondaryFX = nullptr;
    _pFlameLight = nullptr;
}

CHuman::CSmokingObjects::~CSmokingObjects() {
    DetachCig();
    DetachPack();
    DestroyCig();
    DestroyPack();
    DestroyAllParticleFX();
    DestroyFlameLight();
}

static ZeroObject *CreateSmokingMesh(CRC crcMesh) {
    ZeroObject *pMesh = LoadMesh(nullptr, crcMesh, false);
    if (pMesh)
        CSceneManager::Get().AddSceneObject(pMesh, 0);
    return pMesh;
}

static void DestroySmokingMesh(ZeroObject *&pMesh) {
    if (!pMesh)
        return;
    CSceneManager::Get().RemoveObject(pMesh);
    ReleaseObject(pMesh);
}

static void AttachSmokingMesh(ZeroObject *pMesh, ZeroObject *pNewParent) {
    if (!pNewParent || !pMesh)
        return;
    pMesh->Detach();
    pMesh->Attach(pNewParent);
}

void CHuman::CSmokingObjects::CreateCig() {
    if (!_pCigMesh)
        _pCigMesh = CreateSmokingMesh(CRC("GB_prp_cigarette_dyn_01"));
}

void CHuman::CSmokingObjects::DestroyCig() {
    DestroySmokingMesh(_pCigMesh);
}

void CHuman::CSmokingObjects::AttachCig(ZeroObject *pNewParent) {
    AttachSmokingMesh(_pCigMesh, pNewParent);
}

void CHuman::CSmokingObjects::DetachCig() {
    if (_pCigMesh)
        _pCigMesh->Detach();
}

void CHuman::CSmokingObjects::CreatePack() {
    if (!_pPackMesh)
        _pPackMesh = CreateSmokingMesh(CRC("GB_prp_cigpack_dyn_01"));
}

void CHuman::CSmokingObjects::DestroyPack() {
    DestroySmokingMesh(_pPackMesh);
}

void CHuman::CSmokingObjects::AttachPack(ZeroObject *pNewParent) {
    AttachSmokingMesh(_pPackMesh, pNewParent);
}

void CHuman::CSmokingObjects::DetachPack() {
    if (_pPackMesh)
        _pPackMesh->Detach();
}

void CHuman::CSmokingObjects::Update(float) {
    for (ZeroObject *pObject : {_pCigMesh, static_cast<ZeroObject *>(_pSecondaryFX), _pPackMesh,
                 static_cast<ZeroObject *>(_pExhaleFX)})
        if (pObject)
            pObject->UpdateWorldMatrix(true);
}

static constexpr float QUARTER_TURN_HALF = 0.7853982f;

void CHuman::CSmokingObjects::SetCigOffset(CHuman::CSmokingObjects::TCigOffset offset) {
    if (!_pCigMesh)
        return;
    if (offset == CIG_HAND)
        _pCigMesh->SetLocalMatrix(GetIdentityMatrix());
    else if (offset == CIG_MOUTH)
        _pCigMesh->SetLocalMatrix(ZeroMatrix(ZeroQuaternion(Zero_cos(QUARTER_TURN_HALF), Zero_sin(QUARTER_TURN_HALF), 0.0f, 0.0f),
                ZeroVector4(0.0f, -0.01f, 0.1f, 1.0f)));
}

void CHuman::CSmokingObjects::SetPackOffset(CHuman::CSmokingObjects::TPackOffset offset) {
    if (_pPackMesh && offset == PACK_HAND)
        _pPackMesh->SetLocalMatrix(GetIdentityMatrix());
}

static CParticleEffect *CreateSmokingEffect(CRC crcEffect, ZeroObject *pParent) {
    CParticleEffect *pEffect = CParticleManager::Get().CreateEffect(crcEffect, pParent, ZeroVector3(0.0f, 0.0f, 0.0f));
    if (pEffect) {
        pEffect->AddRef();
        pEffect->EnableWinds(0.1f);
    }
    return pEffect;
}

void CHuman::SmokeGetPack(bool left) {
    _smokingObjects.CreatePack();
    _smokingObjects.AttachPack(left ? _pCtLeftGrabBone : _pCtRightGrabBone);
    _smokingObjects.SetPackOffset(CSmokingObjects::PACK_HAND);
}

void CHuman::SmokeMouthCigarette() {
    _smokingObjects.CreateCig();
    _smokingObjects.AttachCig(_pCtHead);
    _smokingObjects.SetCigOffset(CSmokingObjects::CIG_MOUTH);
}

void CHuman::SmokeReleasePack() {
    _smokingObjects.DetachPack();
    _smokingObjects.DestroyPack();
}

void CHuman::SmokeLightMatch(bool left) {
    _smokingObjects.CreateFlameLight(left ? _pCtLeftGrabBone : _pCtRightGrabBone);
    _smokingObjects.CreateFlameFX(_pCtRightGrabBone);
}

void CHuman::SmokeLightCigarette() {
    _smokingObjects.CreateSecondarySmokeFX();
}

void CHuman::SmokeThrowMatch() {
    _smokingObjects.DestroyFlameLight();
}

void CHuman::SmokeThrowCigarette() {
    _smokingObjects.DestroySecondarySmokeFX();
    _smokingObjects.DetachCig();
    _smokingObjects.DestroyCig();
}

void CHuman::SmokeGrabCigarette(bool left) {
    _smokingObjects.CreateCig();
    _smokingObjects.AttachCig(left ? _pCtLeftGrabBone : _pCtRightGrabBone);
    _smokingObjects.SetCigOffset(CSmokingObjects::CIG_HAND);
}

void CHuman::SmokeExhale() {
    _smokingObjects.CreateExhaleSmokeFX(_pCtHead);
}

void CHuman::CSmokingObjects::CreateFlameFX(ZeroObject *pParent) {
    ReleaseObject(_pFlameFX);
    if (pParent)
        _pFlameFX = CreateSmokingEffect(CRC("Smoking_Flame"), pParent);
}

void CHuman::CSmokingObjects::CreateExhaleSmokeFX(ZeroObject *pParent) {
    ReleaseObject(_pExhaleFX);
    if (!pParent)
        return;
    _pExhaleFX = CreateSmokingEffect(CRC("Smoking_Exhale"), pParent);
    if (_pExhaleFX)
        _pExhaleFX->SetLocalMatrix(ZeroMatrix(ZeroQuaternion(Zero_cos(-QUARTER_TURN_HALF), 0.0f, Zero_sin(-QUARTER_TURN_HALF), 0.0f),
                ZeroVector4(0.0f, 0.0f, 0.1f, 1.0f)));
}

void CHuman::CSmokingObjects::CreateSecondarySmokeFX() {
    ReleaseObject(_pSecondaryFX);
    if (!_pCigMesh)
        return;
    _pSecondaryFX = CreateSmokingEffect(CRC("Smoking_Secondary"), _pCigMesh);
    if (_pSecondaryFX)
        _pSecondaryFX->SetLocalMatrix(ZeroMatrix(ZeroQuaternion(1.0f, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, 0.08f, 0.0f, 1.0f)));
}

void CHuman::CSmokingObjects::DestroySecondarySmokeFX() {
    ReleaseObject(_pSecondaryFX);
}

void CHuman::CSmokingObjects::DestroyAllParticleFX() {
    ReleaseObject(_pFlameFX);
    ReleaseObject(_pExhaleFX);
    ReleaseObject(_pSecondaryFX);
}

void CHuman::CSmokingObjects::CreateFlameLight(ZeroObject *pParent) {
    DestroyFlameLight();
    ZeroColorValue kColor;
    kColor.r = 0.5882353f;
    kColor.g = 0.43137258f;
    kColor.b = 0.039215688f;
    kColor.a = 1.0f;
    _pFlameLight = CSceneManager::Get().CreateLight(kColor, pParent, ZeroVector3(0.0f, 0.0f, 0.0f), 0.3f, -1.0f);
    _pFlameLight->AffectDynamic(true);
    _pFlameLight->AffectStatic(true);
    _pFlameLight->AddRef();
}

void CHuman::CSmokingObjects::DestroyFlameLight() {
    if (_pFlameLight)
        _pFlameLight->Release();
    _pFlameLight = nullptr;
}

void CHuman::SetHeadVisible(bool bVisible, int delay) {
    _HideHead = !bVisible;
    if (delay < 1)
        _AnimHead->SetHidden(!bVisible);
    else
        _HideHeadDelay = delay;
    if (bVisible)
        UpdateWorldMatrix(true);
}

void CHuman::CheckMem() {}

CAISoldier *CHuman::GetAISoldier() {
    return _pAISoldier;  // inlined
}

const char *CHuman::GetDisplayName() {
    return _DisplayName;
}

const char *CHuman::GetVoice() {
    return _Voice;
}

CSoldier *CHuman::GetSoldier() {
    return nullptr;
}

CCivilian *CHuman::GetCivilian() {
    return nullptr;
}

void CHuman::SetLOD(int lod) {
    _CurLOD = lod;
}

int CHuman::GetLOD() const {
    return _CurLOD;
}

void CHuman::DisableGunLOD() {
    _pGunLod1 = _pGunLod2 = nullptr;
}

void CHuman::ForceTopLOD(bool bForce) {
    _bForceLOD = bForce;
}

void CHuman::SetTransitionBlend(float blend) {}

void CHuman::SetInvincibility(bool bInvincible) {
    _bIsInvincible = bInvincible;
}

bool CHuman::GetInvincibility() const {
    return _bIsInvincible;
}

TDamageState CHuman::GetDamageState() {
    return _DmgState;
}

bool CHuman::IsFunctional() {
    return _DmgState < DMG_IMMOBILE;
}

bool CHuman::IsDead() {
    return _DmgState == DMG_DEAD;
}

void CHuman::PlayDamage() {}

void CHuman::SetTransparencies(bool bTransparencies) {
    *_bNoTransparencies = !bTransparencies;
}

bool CHuman::GetTransparencies() {
    return !*_bNoTransparencies;
}

CRagdoll *CHuman::GetRagdoll(bool) const {
    UNPORTED_RETURN("CHuman::GetRagdoll", CRagdoll *);  // inlined
}

CWeapon *CHuman::GetWeapon() {
    return _pCurrentWeapon;
}

CWeapon *CHuman::GetPrimaryWeapon() {
    return _pPrimaryWeapon;  // inlined
}

const ZeroVector3 &CHuman::GetGroinPosition() const {
    return _GroinPos;
}

ZeroObject *CHuman::GetCog() const {
    return _pCog;  // inlined
}

ZeroObject *CHuman::GetCtGround() const {
    return _pCtGround;  // inlined
}

ZeroObject *CHuman::GetCtHead() const {
    return _pCtHead;  // inlined
}

ZeroObject *CHuman::GetCtRightHand() const {
    return _pCtRightHand;  // inlined
}

ZeroObject *CHuman::GetCtLeftHand() const {
    return _pCtLeftHand;  // inlined
}

ZeroObject *CHuman::GetCtNeck() const {
    return _pCtNeck;  // inlined
}

CPhysicalCharacter *CHuman::GetPhysChar() {
    return _pPhysics;
}

CCollisionBone *CHuman::GetCollionBones() {
    return _collBones;
}

bool CHuman::IsActive() const {
    return _bHumanActive;
}

void CHuman::SetDetected(bool value) {
    _bDetected = value;  // inlined
}

bool CHuman::IsDetected() const {
    return _bDetected;  // inlined
}

float CHuman::GetAlpha() {
    return _Alpha;  // inlined
}

void CHuman::SetAlpha(float value) {
    _Alpha = value;  // inlined
    std::fill(std::begin(_OthersAlpha), std::end(_OthersAlpha), value);
}

CRC CHuman::GetRttiTypeID() {
    return rtti.GetTypeID();
}

void CHuman::SetCinematicAnimSet(CRC crcSet) {
    _cCinematicAnimSet = crcSet;
}

void CHuman::CSmokingObjects::UpdateFlameLight() {
    UNPORTED("CHuman::CSmokingObjects::UpdateFlameLight");  // inlined
}

void CAnimHead::Init() {
    _pAnim = nullptr;
    _Time = 0.0f;
    _Line = CRC();
    _TalkTime = 0.0f;
    _BlinkTimer = 0.0f;
}

VO_TABLE CVOTable::GetType() {
    return _Type;  // inlined
}

void CHuman::SetAISoldier(CAISoldier *pAISoldier) {
    _pAISoldier = pAISoldier;
}

float CHuman::GetBaseHitProbability() {
    return -1.0f;
}

float CHuman::GetBaseDamageProbability() {
    return -1.0f;
}

float CHuman::GetAttackScoreModifier() {
    return 0.0f;
}

float CHuman::GetUnderFireDuckTimeModifier() {
    return 0.0f;
}

float CHuman::GetUnderFireDuckChanceModifier() {
    return 0.0f;
}

float CHuman::GetUnderFireAttackWindowModifier() {
    return 0.0f;
}

float CHuman::GetEngagedDuckTimeModifier() {
    return 0.0f;
}

float CHuman::GetEngagedDuckChanceModifier() {
    return 0.0f;
}

float CHuman::GetEngagedAttackWindowModifier() {
    return 0.0f;
}

bool CHuman::IsEnteringVehicle() {
    return _bIsEnteringVehicle;
}

void CHuman::SetEnteringVehicle(bool bEntering) {
    _bIsEnteringVehicle = bEntering;
}

bool CHuman::IsExitingVehicle() {
    return _bIsExitingVehicle;
}

void CHuman::SetExitingVehicle(bool bExiting) {
    _bIsExitingVehicle = bExiting;
}

bool CHuman::IsRidingInVehicle() {
    return _bIsRidingInVehicle;
}

ZeroList<CHuman::CWaypoint>::Iterator CHuman::GetWaypointIT() {
    return _CurWaypoint;
}

bool CHuman::ThrowGrenade(const ZeroVector3 *origin, const ZeroVector3 &velocity, const ZeroVector3 *target,
        bool bHighToss, TFiring fireType, GRENADE_TYPE grenadeType) {
    return false;
}

const char *CHuman::GetAnimationSoundPrefix() const {
    return "Animation::anm";
}

bool CHuman::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CAnimObject::IsTypeID(idcrc);
}

CRC CHuman::GetTypeID() const {
    return rtti.GetTypeID();
}

const char *CHuman::GetDebugName() const {
    return "CHuman";
}

}  // namespace fswth
