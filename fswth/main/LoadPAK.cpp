#include "fswth/main/LoadPAK.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "fswth/ai/cellmap/CAIDynamicCellPrototype.h"
#include "fswth/effects/particles/CParticleDesc.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/CParticleState.h"
#include "fswth/import/records.h"
#include "fswth/import/sound.h"
#include "fswth/import/wld.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/animation/AnimationDatabase.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroUtils.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/PakScene.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/prepared/level.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/video/VideoManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/utility/OS.h"
#include "platform/heap_use.h"

namespace fswth {

namespace fs = std::filesystem;

static const float LOADING_Y = 289.0f;
[[maybe_unused]] static ZeroTree<ZeroObject *,CRC> g_Meshes;
[[maybe_unused]] static char g_VerifyCache[256];
static bool g_bLoadingCache;
static float g_bLoadingOffset;
static float g_LoadingEnd;
static float g_LoadingStart;
static int g_LoadingPos;
using LoadingClock = std::chrono::steady_clock;
static LoadingClock::time_point g_LoadingTime;
[[maybe_unused]] static int g_TempSize;
[[maybe_unused]] static int g_FullTempSize;
[[maybe_unused]] static int g_PhysReload;
[[maybe_unused]] static int g_PhysOffset;
[[maybe_unused]] static int g_PhysDataSize;
[[maybe_unused]] static void *g_PhysData;
[[maybe_unused]] static void *g_SysData;
[[maybe_unused]] static int s_nVertColors;
[[maybe_unused]] static int s_nVBSize;
[[maybe_unused]] static int s_nUnnecessaryIndices;
[[maybe_unused]] static int s_nUnnecessaryIBs;
bool g_bLoadingBar;
CPageAnimCache g_AnimCache;
[[maybe_unused]] static WldHeader g_Header = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0}, 0, 0, 0, 0, 0, 0, nullptr, 0, nullptr, 0, nullptr, nullptr, nullptr,
        ZeroColorValue(0.0f, 0.0f, 0.0f, 0.0f), ZeroColorValue(0.0f, 0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f,
        0.0f), ZeroColorValue(0.0f, 0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), nullptr, nullptr, nullptr, 0,
        0, 0};
[[maybe_unused]] static CRC g_PrevPAKName;
static std::unique_ptr<import::WldPak> g_Pak;
static std::unique_ptr<prepared::Level> g_Prepared;  // the textures and meshes of g_Pak, until its objects have them
bool g_bUsePrepared = true;
static PakScene g_Scene;
static MemFileSystem g_TempFiles, g_MemFiles;
[[maybe_unused]] static ZeroList<ZeroObject *> g_MeshRoots;
[[maybe_unused]] static CRC g_VerifyCamOK[16];
[[maybe_unused]] static CRC g_VerifyCamBad[16];

const import::WldPak *GetPAK() {
    return g_Pak.get();
}

const PakScene &GetPakScene() {
    return g_Scene;
}

static void AddFiles(const std::vector<import::WldPak::File> &from, MemFileSystem &files) {
    files._Entries.clear();
    for (const import::WldPak::File &file : from)
        files._Entries.push_back({CRC(static_cast<int>(file.crc)), static_cast<int>(file.data.size()),
                reinterpret_cast<char *>(const_cast<unsigned char *>(file.data.data()))});
    ZeroFile::AddMemFiles(&files);
}

void UsePAK(std::unique_ptr<import::WldPak> pak) {
    g_Pak = std::move(pak);
    AddFiles(g_Pak->tempFiles(), g_TempFiles);
    AddFiles(g_Pak->memFiles(), g_MemFiles);
}

// {CVOTable, ...}: a pointer into the pak for the readers of the tables, which copy what they need
static char *Table(uint32_t offset) {
    return reinterpret_cast<char *>(const_cast<unsigned char *>(g_Pak->sys().data())) + offset;
}

static void FreePhysical() {
    g_Prepared.reset();
    g_Pak.reset();
    g_PrevPAKName = CRC();
}

[[maybe_unused]] static void FixupTextures() {
    UNPORTED("FixupTextures");  // answered by fswth/import
}

static void DeconstructObjects() {
    g_MeshRoots.DeleteAll();
    g_Meshes.RemoveAll();
    g_Scene.Free();
}

// The pak's textures under their names, and what the renderer and the game make of its records
static void ConstructObjects() {
    ConstructSceneObjects(*g_Pak);
    for (uint32_t i = 0; i < g_Pak->count(import::NAMED_TEXTURE); i++) {
        const import::Bytes record = g_Pak->record(import::NAMED_TEXTURE, i);
        uint32_t name;
        std::memcpy(&name, record.data(), 4);
        if (ZeroSurface *object = g_Scene.GetSurface(g_Pak->findSurface(name)))
            ZeroVideo::GetVideo()->AddSurface(CRC(static_cast<int>(name)), object);
    }
}

static std::vector<std::unique_ptr<AnimationSet>> g_AnimationSets;

void RegisterABKs() {
    g_AnimCache.Init();
    g_AnimationSets.clear();
    for (uint32_t i = 0; i < g_Pak->count(import::ANIMATION_SET); i++) {
        g_AnimationSets.push_back(std::make_unique<AnimationSet>());
        g_AnimationSets.back()->Load(*g_Pak, i);
        AnimDatabaseManager::Get().AddAnimationSet(g_AnimationSets.back().get());
    }
}

// Were the pak's records themselves; here with real pointers into the pak
static std::vector<ZeroHavokRBDescriptor> g_HKBodies;
static std::vector<ZeroHavokPRDescriptor> g_HKShapes;
static std::vector<ZeroHavokCSDescriptor> g_HKConstraints;

template <typename T>
static T *PakPointer(uint32_t offset) {
    return offset ? reinterpret_cast<T *>(const_cast<unsigned char *>(g_Pak->sys().data()) + offset) : nullptr;
}

template <typename T>
static std::vector<T> PakRecords(import::TObjType type) {
    std::vector<T> records(g_Pak->count(type));
    for (uint32_t i = 0; i < records.size(); i++)
        std::memcpy(&records[i], g_Pak->record(type, i).data(), sizeof(T));
    return records;
}

static ZeroVector3 ToVector(const import::Vec3 &v) {
    ZeroVector3 out;
    static_assert(sizeof v == 12);
    std::memcpy(&out.x, &v, 12);
    return out;
}

void RegisterHKDescriptors() {
    const auto ToCRC = [](uint32_t crc) { return CRC(static_cast<int>(crc)); };
    CHavokManager &manager = CHavokManager::Get();
    const auto bodies = PakRecords<import::ZeroHavokRBDescriptor>(import::HK_RB_DESCRIPTOR);
    g_HKBodies.resize(bodies.size());
    for (size_t i = 0; i < bodies.size(); i++) {
        const auto &in = bodies[i];
        ZeroHavokRBDescriptor &out = g_HKBodies[i];
        static_assert(sizeof in._worldMatrix == sizeof out._worldMatrix);
        std::memcpy(static_cast<void *>(&out._worldMatrix), &in._worldMatrix, sizeof out._worldMatrix);
        out._nPrims = in._nPrims;
        out._pPrmitiveCRC = PakPointer<CRC>(in._pPrmitiveCRC.offset);
        out._mass = in._mass;
        out._elasticity = in._elasticity;
        out._friction = in._friction;
        out._flags = in._flags;
        out._transFormCRC = ToCRC(in._transFormCRC);
        out._MSHNameCRC = ToCRC(in._MSHNameCRC);
        manager.AddBodyDescriptor(&out);
    }
    const auto shapes = PakRecords<import::ZeroHavokPRDescriptor>(import::HK_PR_DESCRIPTOR);
    g_HKShapes.resize(shapes.size());
    for (size_t i = 0; i < shapes.size(); i++) {
        const auto &in = shapes[i];
        ZeroHavokPRDescriptor &out = g_HKShapes[i];
        out._nameCRC = ToCRC(in._nameCRC);
        out._flags = in._flags;
        out._position = ToVector(in._position);
        std::memcpy(out._dirMat, in._dirMat, sizeof out._dirMat);
        out._etype = in._etype;
        out._halfExtents = ToVector(in._halfExtents);
        out._radius = in._radius;
        out._nVertices = in._nVertices;
        out._nPlanes = in._nPlanes;
        out._pVertices = PakPointer<ZeroVector3>(in._pVertices.offset);
        out._pPlaneEquations = PakPointer<ZeroVector4>(in._pPlaneEquations.offset);
        out._nPolygons = in._nPolygons;
        out._pIndices = PakPointer<short>(in._pIndices.offset);
        out._moppSize = in._moppSize;
        out._lMOPP = in._pMOPP.offset;
        out._pShape = nullptr;
        out._MSHNameCRC = in._MSHNameCRC;
        manager.AddShapeDescriptor(&out);
    }
    const auto constraints = PakRecords<import::ZeroHavokCSDescriptor>(import::HK_CS_DESCRIPTOR);
    g_HKConstraints.resize(constraints.size());
    for (size_t i = 0; i < constraints.size(); i++) {
        const auto &in = constraints[i];
        ZeroHavokCSDescriptor &out = g_HKConstraints[i];
        out._RB1TransformCRC = ToCRC(in._RB1TransformCRC);
        out._RB2TransformCRC = ToCRC(in._RB2TransformCRC);
        out._strength = in._strength;
        out._tau = in._tau;
        out._bIsBreakable = in._bIsBreakable;
        out._linBreakingStrength = in._linBreakingStrength;
        out._angBreakingStrength = in._angBreakingStrength;
        out._etype = in._etype;
        out._twistMin = in._twistMin;
        out._twistMax = in._twistMax;
        out._coneMin = in._coneMin;
        out._coneMax = in._coneMax;
        out._planeMin = in._planeMin;
        out._planeMax = in._planeMax;
        out._bIsLimited = in._bIsLimited != 0;
        out._range = in._range;
        out._maxLimitAngleA = in._maxLimitAngleA;
        out._maxLimitAngleB = in._maxLimitAngleB;
        out._limitFriction = in._limitFriction;
        out._PositionA = ToVector(in._PositionA);
        out._PositionB = ToVector(in._PositionB);
        out._DirectionA = ToVector(in._DirectionA);
        out._DirectionB = ToVector(in._DirectionB);
        out._planeAxisA = ToVector(in._planeAxisA);
        out._planeAxisB = ToVector(in._planeAxisB);
        out._pConstraintData = nullptr;
        out._MSHNameCRC = in._MSHNameCRC;
        manager.AddConstraintDescriptor(&out);
    }
}

// The rest of the tables the world file is made with
static std::vector<CParticleState> g_ParticleStates;
static std::vector<CParticleDesc> g_ParticleDescs;
static std::vector<CAIDynamicCellPrototype> g_CellPrototypes;
static std::vector<CAIDynamicCellPrototype::CEdge> g_CellEdges;

static CRC Name(uint32_t crc) {
    return CRC(static_cast<int>(crc));
}

// The converted record a pointer of the pak means
template <typename T>
static T *Converted(std::vector<T> &records, import::TObjType type, size_t recordSize, uint32_t offset) {
    if (!offset)
        return nullptr;
    const auto first = static_cast<size_t>(g_Pak->record(type, 0).data() - g_Pak->sys().data());
    return &records[(offset - first) / recordSize];
}

static ZeroColorValue ToColour(const import::Vec4 &c) {
    return ZeroColorValue(c.x, c.y, c.z, c.w);
}

void SetupParticles() {
    const auto states = PakRecords<import::CParticleState>(import::PSE_STATE);
    g_ParticleStates.clear();
    g_ParticleStates.resize(states.size());
    for (size_t i = 0; i < states.size(); i++) {
        const import::CParticleState &in = states[i];
        CParticleState &out = g_ParticleStates[i];
        out._eMTT = static_cast<CParticleState::MovementTransitionType>(in._eMTT);
        out._fLifetime = in._fLifetime;
        out._fLifetimeDelta = in._fLifetimeDelta;
        out._fOOLifetime = in._fOOLifetime;
        out._kColor = ToColour(in._kColor);
        out._kColorDelta = ToColour(in._kColorDelta);
        out._fSize = in._fSize;
        out._fSizeDelta = in._fSizeDelta;
        out._kAcceleration = ToVector(in._kAcceleration);
        out._kAccelerationDelta = ToVector(in._kAccelerationDelta);
        out._kTargetVelocity = ToVector(in._kTargetVelocity);
        out._kTargetVelocityDelta = ToVector(in._kTargetVelocityDelta);
        out._fVelocityScale = in._fVelocityScale;
        out._fVelocityScaleDelta = in._fVelocityScaleDelta;
        out._pNextState = Converted(g_ParticleStates, import::PSE_STATE, sizeof in, in._pNextState.offset);
    }
    const auto descs = PakRecords<import::CParticleDesc>(import::PSE_DESCRIPTOR);
    g_ParticleDescs.clear();
    g_ParticleDescs.resize(descs.size());
    for (size_t i = 0; i < descs.size(); i++) {
        const import::CParticleDesc &in = descs[i];
        CParticleDesc &out = g_ParticleDescs[i];
        out._lName = Name(in._lName);
        out._nParticles = in._nParticles;
        out._nParticlesDelta = in._nParticlesDelta;
        out._fBirthRate = in._fBirthRate;
        out._fBirthRateDelta = in._fBirthRateDelta;
        out._fLifeTime = in._fLifeTime;
        out._fDelay = in._fDelay;
        out._fSize = in._fSize;
        out._fSizeDelta = in._fSizeDelta;
        out._fRotation = in._fRotation;
        out._fRotationDelta = in._fRotationDelta;
        out._fRotationSpeed = in._fRotationSpeed;
        out._fRotationSpeedDelta = in._fRotationSpeedDelta;
        out._fVelocity = in._fVelocity;
        out._fVelocityDelta = in._fVelocityDelta;
        out._kPosition = ToVector(in._kPosition);
        out._kPositionDelta = ToVector(in._kPositionDelta);
        out._kDirection = ToVector(in._kDirection);
        out._kDirectionDelta = ToVector(in._kDirectionDelta);
        out._eType = in._eType;
        out._lBlendMode = in._lBlendMode;
        out._lColorType = in._lColorType;
        out._kColor = ToColour(in._kColor);
        out._kColorDelta = ToColour(in._kColorDelta);
        out._fNear = in._fNear;
        out._fFar = in._fFar;
        out._crcGeometry = Name(in._crcGeometry);
        // 0: a mesh, 1: a texture, until CParticleManager::Setup makes the renderer
        out._pRenderer = reinterpret_cast<CParticleRenderer *>(static_cast<uintptr_t>(in._pRenderer));
        out._pChainedDesc = Converted(g_ParticleDescs, import::PSE_DESCRIPTOR, sizeof in, in._pChainedDesc.offset);
        out._pNestedDesc = Converted(g_ParticleDescs, import::PSE_DESCRIPTOR, sizeof in, in._pNestedDesc.offset);
        out._pFirstState = Converted(g_ParticleStates, import::PSE_STATE, sizeof(import::CParticleState),
                in._pFirstState.offset);
    }
    CParticleManager::Get().Setup(g_ParticleDescs.data(), static_cast<int>(g_ParticleDescs.size()));
}

static void SetupCellPrototypes() {
    const auto cells = PakRecords<import::CAIDynamicCellPrototype>(import::DYNAMIC_CELL_DESCRIPTOR);
    size_t edges = 0;
    for (const auto &cell : cells)
        edges += static_cast<size_t>(cell._nEdges);
    g_CellEdges.clear();
    g_CellEdges.reserve(edges);
    g_CellPrototypes.assign(cells.size(), CAIDynamicCellPrototype());
    for (size_t i = 0; i < cells.size(); i++) {
        CAIDynamicCellPrototype &out = g_CellPrototypes[i];
        out._crcName = Name(cells[i]._crcName);
        out._nEdges = cells[i]._nEdges;
        out._pEdges = g_CellEdges.data() + g_CellEdges.size();
        const auto *from = PakPointer<import::CAIDynamicCellPrototype::CEdge>(cells[i]._pEdges.offset);
        for (int n = 0; n < cells[i]._nEdges; n++) {
            import::CAIDynamicCellPrototype::CEdge in;
            std::memcpy(static_cast<void *>(&in), from + n, sizeof in);
            CAIDynamicCellPrototype::CEdge edge;
            edge._akNodes[0] = ToVector(in._akNodes[0]);
            edge._akNodes[1] = ToVector(in._akNodes[1]);
            edge._fHeight = in._fHeight;
            std::memcpy(static_cast<void *>(&edge._eFlags), &in._eFlags, sizeof edge._eFlags);
            edge._kName = Name(in._kName);
            g_CellEdges.push_back(edge);
        }
    }
    CAIDynamicCellPrototype::Setup(g_CellPrototypes.data(), static_cast<int>(g_CellPrototypes.size()));
}

static void SetupStaticProps() {
    std::vector<StaticPropDescriptor> props;
    for (const auto &in : PakRecords<import::StaticPropDescriptor>(import::STATIC_PROP_DESCRIPTOR)) {
        const int object = in.prop ? g_Scene.GetTree().find(in.prop) : -1;
        StaticPropDescriptor out;
        out.prop = object < 0 ? nullptr : g_Scene.GetObjects()[static_cast<size_t>(object)];
        out.name = Name(in.name);
        out.mesh = Name(in.mesh);
        out.subtype = Name(in.subtype);
        out.parameter = Name(in.parameter);
        out.cell = in.cell;
        out.health = in.health;
        out.maxHealth = in.maxHealth;
        out.lodDistance = in.lodDistance;
        out.degradable = in.degradable != 0;
        out.ownGroup = in.ownGroup != 0;
        out.pinned = in.pinned != 0;
        out.killCover = in.killCover != 0;
        out.dmgFlags = in.dmgFlags;
        out.gfxFlags = in.gfxFlags;
        props.push_back(out);
    }
    CPropManager::Get().SetupStaticProps(props.data(), static_cast<int>(props.size()), CGameWorld::_crcLevelMesh);
}

static ZeroColorValue Colour(const std::array<float, 4> &c) {
    return ZeroColorValue(c[0], c[1], c[2], c[3]);
}

void SetupLighting() {
    CSceneManager &scene = CSceneManager::Get();
    for (uint32_t i = 0; i < g_Pak->count(import::LIGHT_DESCRIPTOR); i++) {
        const import::Bytes record = g_Pak->record(import::LIGHT_DESCRIPTOR, i);
        float v[9];
        std::memcpy(v, record.data(), sizeof v);
        ZeroLightDescriptor desc{};
        desc.type = PointLight;
        desc.diffuse = ZeroColorValue(v[0], v[1], v[2], v[3]);
        desc.direction.Set(v[4], v[5], v[6]);  // its place
        desc.range = v[7];
        desc.dvAttenuation1 = v[8];
        scene.CreateLight(desc);
    }
    const import::WldLight &light = g_Pak->light();
    ZeroLightDescriptor desc{};
    desc.type = AmbientLight;
    desc.ambient = Colour(light.ambientColor);
    scene.CreateLight(desc);
    desc = {};
    desc.type = DirectionalLight;
    desc.diffuse = Colour(light.sunColor);
    desc.direction.Set(light.sunDirection[0], light.sunDirection[1], light.sunDirection[2]);
    scene.CreateLight(desc);
    desc = {};
    desc.type = DirectionalLight2;
    desc.diffuse = Colour(light.fillerColor);
    desc.direction.Set(light.fillerDirection[0], light.fillerDirection[1], light.fillerDirection[2]);
    if (desc.direction.x == 0.0f && desc.direction.y == 0.0f && desc.direction.z == 0.0f)
        desc.direction.Set(-light.sunDirection[0], light.sunDirection[1], -light.sunDirection[2]);
    scene.CreateLight(desc);
}

[[maybe_unused]] static void UnRegisterFont() {
    UNPORTED("UnRegisterFont");  // no caller in the original
}

static void RegisterFonts() {
    // Japanese.ui and Korean.ui, which switch the Asian fonts on, are in no known version.
    // The narrow fonts are for a television that stretches the 4:3 picture; here it stays in its shape.
    CUIFont::InitFontSys(CUIFont::ASIAN_NONE, false, 1.0f, CSceneManager::BlurPrePost);
    for (uint32_t i = 0; i < g_Pak->count(import::FONT); i++) {
        uint32_t name;
        std::memcpy(&name, g_Pak->record(import::FONT, i).data(), 4);
        CUIFont::CreateFont(CRC(static_cast<int>(name)));
    }
    // The words on the triggers and sticks are Italian and French ones of their own.
    const char *language = LocationCurrLanguage() == LANGUAGE_ITALIAN ? "_I" :
            LocationCurrLanguage() == LANGUAGE_FRENCH ? "_F" : "";
    static constexpr struct { wchar code; const char *name; bool words; } GLYPHS[] = {
        {u'A', "CTR_A", false}, {u'B', "CTR_B", false}, {u'X', "CTR_X", false},
        {u'Y', "CTR_Y", false}, {u'L', "CTR_LTRG", true}, {u'R', "CTR_RTRG", true},
        {u'0', "CTR_BLACK", false}, {u'1', "CTR_WHITE", false}, {u'<', "CTR_LSTICK", true},
        {u'>', "CTR_RSTICK", true}, {u'(', "CTR_BACK", false}, {u')', "CTR_START", false},
        {u'4', "CTR_LEFT", false}, {u'6', "CTR_RIGHT", false}, {u'2', "CTR_DOWN", false},
        {u'8', "CTR_UP", false},
    };
    CUIFont::Glyph glyphs[std::size(GLYPHS)];
    for (size_t i = 0; i < std::size(GLYPHS); i++) {
        const std::string name = std::string(GLYPHS[i].name) + (GLYPHS[i].words ? language : "");
        ZeroSurface *surface = ZeroVideo::GetVideo()->UseSurface(name.c_str());
        glyphs[i] = {GLYPHS[i].code, ZeroTexGroup::Create(&surface, surface != nullptr)};
        if (surface)
            surface->Release();
    }
    CUIFont::SetGlyphTable(glyphs, static_cast<int>(std::size(glyphs)));
}

static void RegisterSoundBanks() {
    std::vector<import::PakSoundBank> banks;
    import::ReadPakSoundBanks(*g_Pak, banks);
    for (const import::PakSoundBank &bank : banks)
        if (!bank.data.empty())
            CSoundEngine::Get().RegisterSoundBank(const_cast<unsigned char *>(bank.data.data()),
                    static_cast<int>(bank.data.size()));
}

static void RegisterMeshes() {
    for (const auto &named : g_Scene.GetTree().meshes)
        g_Meshes.Insert(g_Scene.GetObjects()[static_cast<size_t>(named.object)], CRC(static_cast<int>(named.nameCrc)));
}

[[maybe_unused]] static bool LoadTextures(const char *fname, bool decompress) {
    UNPORTED_RETURN("LoadTextures", bool);  // answered by fswth/import
}

void ReadCompressedPAK(void *ptr, ZeroDirectStream *pStream, int offset, int size, int zipSize, bool bCopy) {
    UNPORTED("ReadCompressedPAK");  // answered by fswth/import
}

[[maybe_unused]] static bool CalcFileSig(const char *fname, XCALCSIG_SIGNATURE *sig, float time1, float time2,
        bool music) {
    UNPORTED_RETURN("CalcFileSig", bool);  // answered by fswth/import
}

// What the launcher made of the pak (fswth/prepared), if it was made of this one
static std::unique_ptr<import::WldPak> ReadPrepared(const char *fname, const char *texName) {
    if (!g_bUsePrepared || AsOriginal())  // (they have not the original's collision trees)
        return nullptr;
    std::ifstream in(files::DataFolder() / prepared::fileName(fname), std::ios::binary);
    if (!in)
        return nullptr;
    std::vector<unsigned char> start;
    uint64_t size = 0, texSize = 0;
    fsw::prepared::Source source{};
    const bool original = files::ReadStart(fname, prepared::kStart, start, size);
    if (original) {
        std::vector<unsigned char> none;
        files::ReadStart(texName, 0, none, texSize);
        source = prepared::identify(start, size, texSize);
    }
    std::string error;
    auto level = std::make_unique<prepared::Level>();
    if (!prepared::readLevel(in, original ? &source : nullptr, *level, &error)) {
        std::fprintf(stderr, "%s: %s\n", fname, error.c_str());
        return nullptr;
    }
    g_Prepared = std::move(level);
    return std::move(g_Prepared->pak);
}

static std::unique_ptr<import::WldPak> ReadPAK(const char *fname, const char *texName) {
    std::vector<unsigned char> file;
    if (!files::Read(fname, file))
        return nullptr;
    auto pak = std::make_unique<import::WldPak>();
    std::string error;
    if (!pak->load(file, &error)) {
        std::fprintf(stderr, "%s: %s\n", fname, error.c_str());
        return nullptr;
    }
    UpdateLoadingBar(25.0f, 40.0f);
    // main.tex, then a downloaded campaign's own campaign.tex
    std::vector<unsigned char> textures;
    import::MainTex shared;
    if (pak->needsMainTex() && (!files::Read(texName, textures) || !shared.load(textures, &error) ||
            !pak->loadTextures(shared, &error))) {
        std::fprintf(stderr, "%s: %s\n", texName, error.c_str());
        return nullptr;
    }
    return pak;
}

// A level's many small things find room anywhere in the heap, but there must be this much of it: from among them there is no way back.
// The menus, which are the way back, need less than half of theirs (9 MiB).
static constexpr size_t SMALL_THINGS = 40 << 20, SMALL_THINGS_MENUS = 20 << 20;

static std::unique_ptr<import::WldPak> ReadLevel(const char *fname, bool bShell, LevelFailure &failure) {
    char texName[128];
    std::snprintf(texName, sizeof texName, "%smain.tex", g_DataPath);
    failure = LevelFailure::MEMORY;
    if (fsw::HeapLeft() < (bShell ? SMALL_THINGS_MENUS : SMALL_THINGS))
        return nullptr;
    try {
        auto pak = ReadPrepared(fname, texName);
        if (!pak)
            pak = ReadPAK(fname, texName);
        failure = pak ? LevelFailure::NONE : LevelFailure::DATA;
        return pak;
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

void (*g_LevelLoaded)() = nullptr;

static LevelFailure g_LevelFailure = LevelFailure::NONE;

LevelFailure GetLevelFailure() {
    return g_LevelFailure;
}

// Was read in 16 KB pieces with the loading bar in between; the same pak again keeps its textures.
bool LoadLevel(const char *fname) {
    const CRC name(fname);
    const bool bShell = stristr(fname, "shell");
    if (!bShell)
        globals._bLevelLoadingFailed = false;
    if (!files::Exists(fname) && !fs::exists(files::DataFolder() / prepared::fileName(fname))) {
        g_LevelFailure = LevelFailure::DATA;
        return false;
    }
    if (!bShell)
        StartLoadingBar(false);
    UpdateLoadingBar(1.0f, 10.0f);
    LevelFailure failure;
    auto pak = ReadLevel(fname, bShell, failure);
    if (!bShell || failure != LevelFailure::NONE)
        g_LevelFailure = failure;
    if (failure == LevelFailure::MEMORY)
        std::fprintf(stderr, "%s: not enough memory\n", fname);
    if (!pak)
        return false;
    UsePAK(std::move(pak));
    g_PrevPAKName = name;
    CSoundEngine::Get().Setup();
    CCinematicManager::Get().CacheCinFiles(true);
    if (!bShell)
        CCinematicManager::Get().CacheCinFiles(false);
    if (g_LevelLoaded)
        g_LevelLoaded();
    return true;
}

void *GetPhysData(int size) {
    g_PhysReload = size;
    return g_PhysData;
}

void InitShell() {
    ConstructObjects();
    RegisterFonts();
    RegisterSoundBanks();
    LocationSetup(Table(g_Pak->uiTable()));
    if (g_Pak->movieTable())
        MovieSetup(Table(g_Pak->movieTable()));
}

static CVOTable *g_VOTable;  // was g_Header.VOTable

void InitLevel() {
    ConstructObjects();
    RegisterABKs();
    RegisterHKDescriptors();
    RegisterFonts();
    RegisterSoundBanks();
    RegisterMeshes();
    LocationSetup(Table(g_Pak->uiTable()));
    if (g_Pak->movieTable())
        MovieSetup(Table(g_Pak->movieTable()));
    char name[32];
    std::snprintf(name, sizeof name, "%s.vo", LocationGetLanguageName(LocationCurrLanguage()));
    if (!TMPFileExists(CRC(name)))
        std::strcpy(name, "English.vo");
    ZeroFile file;
    file.OpenFile(name, "rb");
    g_VOTable = LoadLipData(Table(g_Pak->voTable()), file ? file.GetBuffer() : nullptr, file ? file.Size() : 0);
    for (int language = 1; language < LANGUAGE_COUNT; language++)
        for (const char *type : {"vo", "ui", "mov"}) {
            std::snprintf(name, sizeof name, "%s.%s", LocationGetLanguageName(static_cast<TLanguage>(language)), type);
            DeleteTMP(CRC(name));
        }
    FlushTMP();
}

bool TMPFileExists(CRC name) {
    return g_TempFiles.Find(name) != nullptr;
}

void FreeTMP() {
    ZeroFile::DelMemFiles(&g_TempFiles);
    g_TempFiles._Entries.clear();
}

void DeleteTMP(CRC name) {
    g_TempFiles.Delete(name);
}

void FlushTMP() {
    g_TempFiles.Flush();
}

int LoadWLD(CRC filename) {
    SetupParticles();
    ZeroFile file;
    file.OpenFile(filename, file.CalcFlags("rb"));
    if (!file)
        return 0;
    SetupCellPrototypes();
    CGameWorld::LoadWLD(file.GetBuffer(), file.Size());
    SetupStaticProps();
    DeleteTMP(filename);
    return 1;
}

ZeroObject *FindMesh(CRC mesh) {
    const auto *node = g_Meshes.Find(mesh);
    return node ? node->info : nullptr;
}

// A mesh of the pak below obj, or below a new object. The first one without `clone` gets the pak's own objects, all
// others copies of them.
ZeroObject *LoadMesh(ZeroObject *obj, CRC mesh, bool clone) {
    ZeroObject *first = FindMesh(mesh);
    if (!first)
        return nullptr;
    if (!obj)
        obj = new ZeroObject;
    const auto attach = [first](ZeroObject *parent) {
        first->Attach(parent);  // with the rest of its row
        for (ZeroObject *next = first->GetSibling(); next; next = next->GetSibling())
            next->parent = parent;
    };
    if (!first->parent && clone) {
        auto *root = new ZeroObject;
        g_MeshRoots.Append(root);
        attach(root);
    }
    if (!first->parent) {
        attach(obj);
    } else {
        for (ZeroObject *next = first; next; next = next->GetSibling()) {
            auto *copy = static_cast<ZeroObject *>(next->CreateClone());
            copy->Attach(obj);
            copy->Release();
        }
        ZeroObject *original = first;
        for (ZeroObject *child = obj->GetChild(); child && original; child = child->GetSibling()) {
            child->PostProcess(original);
            original = original->GetSibling();
        }
    }
    obj->_CullFlags = ZERO_RENDERFLAG_CLIP;
    const bool skin = obj->_pMesh && obj->_pMesh->IsTypeID(ZeroSkinMesh::rtti.typeId);
    for (ZeroObject *child = obj->GetChild(); child; child = child->GetSibling())
        child->SetCullFlags(skin ? 0 : ZERO_RENDERFLAG_CLIP);
    obj->UpdateWorldMatrix(true);
    obj->CalcSphere(false, true);
    return obj;
}

char *GetTRI() {
    const import::Bytes data = g_Pak ? g_Pak->havokData() : import::Bytes{};
    return reinterpret_cast<char *>(const_cast<unsigned char *>(data.data()));
}

void FreeLevel() {
    if (globals._bLevelLoadingFailed) {
        FreePhysical();
    } else if (g_Pak) {
        g_AnimCache.Free();
        ZeroVideo::GetVideo()->ClearSurfaces();
        DeconstructObjects();
        CUIFont::CleanupFontSys();
        LocationCleanup();
        FreeVOTable(g_VOTable);
        delete g_VOTable;
        g_VOTable = nullptr;
        ZeroFile::DelMemFiles(&g_MemFiles);
        std::vector<import::PakSoundBank> banks;
        import::ReadPakSoundBanks(*g_Pak, banks);
        for (const import::PakSoundBank &bank : banks)
            if (!bank.data.empty())
                CSoundEngine::Get().FreeSoundBank(CRC(static_cast<int>(bank.nameCrc)));
    }
    FreeTMP();
    g_MemFiles._Entries.clear();
    CReplayManager &replays = CReplayManager::Get();
    delete replays._pPlaybackData;
    replays._pPlaybackData = nullptr;
    delete replays._pRecordData;
    replays._pRecordData = nullptr;
    replays.Init();
    ZeroTime::GetSimTime().Pause(false);
}

void StartLoadingBar(bool cache) {
    g_bLoadingCache = cache;
    g_LoadingTime = LoadingClock::now();
    g_bLoadingBar = true;
    g_LoadingPos = 0;
}

void OffsetLoadingBar(float time) {
    g_bLoadingOffset = time;
}

// Was made of a small picture of the bar's end and lines; the strip it saved from the screen below is all covered.
static void DrawLoadingBar() {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const auto Fill = [&video](uint32_t color, float left, float top, float right, float bottom) {
        video.ClearPosRect(video.GetBackbuffer(), ZeroColor(color), left / 640.0f, top / 480.0f, (right - left) / 640.0f,
                (bottom - top) / 480.0f, 1.0f, false);
    };
    const float pos = static_cast<float>(std::min(g_LoadingPos, 640));
    Fill(0xff000000, 0.0f, LOADING_Y, 640.0f, LOADING_Y + 12.0f);
    Fill(0xff4d4d4d, 0.0f, LOADING_Y, pos, LOADING_Y + 12.0f);
    Fill(0xff000000, pos - 6.0f, LOADING_Y, pos - 5.0f, LOADING_Y + 12.0f);
    Fill(0xff000000, pos - 3.0f, LOADING_Y, pos - 2.0f, LOADING_Y + 12.0f);
    Fill(0xffffffff, 0.0f, LOADING_Y, 640.0f, LOADING_Y + 1.0f);
    Fill(0xffffffff, 0.0f, LOADING_Y + 12.0f, 640.0f, LOADING_Y + 13.0f);
}

// Percents: time1 >= 0 is the new position, with time2 >= 0 the range that later calls with time1 < 0 move through
// (time2 from 0 to 1).
void UpdateLoadingBar(float time1, float time2) {
    if (!g_bLoadingBar)
        return;
    if (time2 < 0.0f) {
        g_LoadingEnd = -1.0f;
    } else if (time1 >= 0.0f) {
        g_LoadingStart = time1;
        g_LoadingEnd = time2;
    } else {
        time1 = (g_LoadingEnd - g_LoadingStart) * time2 + g_LoadingStart;
    }
    const float percent = (100.0f - g_bLoadingOffset) * time1 * 0.01f + g_bLoadingOffset;
    g_LoadingPos = std::max(g_LoadingPos, 40 + static_cast<int>(percent * 6.0f));
    const LoadingClock::time_point now = LoadingClock::now();
    if (!g_bLoadingCache && now - g_LoadingTime < std::chrono::milliseconds(50))
        return;
    g_LoadingTime = now;
    frame::KeepAlive();
    if (!frame::FixedStep() && CMenuSystem::IsInited())  // how often this comes is chance
        CNetState::Get().Update(NETSTATEEVENT_NONE, 0, nullptr);
    if (g_bLoadingBar && ZeroVideo::GetVideo()) {  // tests load levels without a picture
        DrawLoadingBar();
        if (!g_bLoadingCache)  // otherwise the bar is part of a page, whose picture is not done yet
            ZeroVideo::GetVideo()->Blit();
    }
}

void StopLoadingBar() {
    g_bLoadingBar = false;
    g_bLoadingOffset = 0.0f;
}

bool VerifyDLLevel(CRC) {
    return true;
}

char QuickVerifyDLLevel(CRC level) {
    return CCampaignManager::Get().CampaignExistsFromLevel(level) ? 1 : -1;
}

// Signatures of downloaded content were the console's; ours has none to check.
bool VerifyDLCampaign(const char *) {
    return true;
}

void ConstructSceneObjects(const import::WldPak &pak) {
    std::string error;
    if (!g_Scene.Build(pak, &error, g_Prepared.get()))
        std::fprintf(stderr, "the level's objects: %s\n", error.c_str());
    g_Prepared.reset();
}

}  // namespace fswth
