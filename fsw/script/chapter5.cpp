#include "script/chapter5.h"

#include "effects/particles.h"
#include "game/cinematic.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "script/training.h"
#include "script/triggers.h"

namespace fsw::script {
namespace {
class Chapter5 final : public CMissionScript {
public:
    const char* Name() const override { return "Chapter5_1Script"; }

    bool Setup() override {  // 0x1e53640
        paused = CreateTrigger<CCinematicPausedTrigger>(0u);
        return true;
    }
    void OnActivate(bool on) override {  // 0x1e53210
        if (!on) return;
        CMissionScript::OnActivate(true);
        // TR_OfficeCollapse02 and TR_CrashSite07_approach are created too, but nothing waits on them.
        // OnParticles and OnParticles2 are registered but never queued.
        auto* scripts = CScriptManager::Get();
        CreateAction(&Chapter5::OnParticles3, "Chapter5::OnParticles3",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_Havok_Corridor")));
        CreateAction(&Chapter5::OnParticles4, "Chapter5::OnParticles4",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_Havok_finalRoomCollapse")));
        CreateAction(&Chapter5::OnFirstPause, "Chapter5::OnFirstPause", paused);
        CreateAction(&Chapter5::OnHideVehicles, "Chapter5::OnHideVehicles",
                     scripts->CreateNamedTrigger(CalcStrCRC("TR_Convoy_Hummer06_stolen")));
    }

private:
    CTrigger paused;

    // CreateEffects 0x1e542f0: one Dust_drop_S at each of the prop's FX_Dust_01..03 nodes (Chapter5_1's particle
    // library holds no Dust_drop_S, so CreateEffect finds no descriptor and nothing appears)
    static void CreateEffects(const game::CProp* prop) {
        if (!prop || !prop->world || prop->node < 0) return;
        const uint32_t effect = CalcStrCRC("Dust_drop_S");
        char name[] = "FX_Dust_01";
        for (char digit = '1'; digit <= '3'; ++digit) {
            name[9] = digit;
            const int node = prop->world->Find(prop->node, CalcStrCRC(name));
            if (node >= 0) effects::ParticleManager::Get()->CreateEffect(effect, prop->world->World(node));
        }
    }
    static void CreateEffects(const char* prop) {
        CreateEffects(game::CPropManager::Get()->FindGenericProp(CalcStrCRC(prop)));
    }
    int OnParticles3() {  // 0x1e54488
        CreateEffects("M5_prp32x44_crashsite_hvk_02_inst");
        return 0;
    }
    int OnParticles4() {  // 0x1e544e8
        CreateEffects("M5_prp32x44_crashsite_hvk_03_inst");
        return 0;
    }
    // OnHideVehicles 0x1e54548: the convoy's vehicles get the prop's inactive bit (+0xa0 bit 1, only read by
    // CProp::LoadSave) and the hidden bit (+0x18 bit 33); their AI actors stay as they are
    int OnHideVehicles() {
        for (const char* name : {"VH_Convoy_bradley_01_inst", "VH_Convoy_Hummer_02_inst", "VH_Convoy_Hummer_03_inst",
                                 "VH_Convoy_Hummer_05_inst", "VH_Convoy_Hummer_06_inst",
                                 "VH_Convoy_MedTruck_04_inst"}) {
            auto* prop = game::CPropManager::Get()->FindGenericProp(CalcStrCRC(name));
            if (prop && prop->world && prop->node >= 0) prop->world->NodeAt(prop->node).flags |= 2u;
        }
        return 0;
    }

    int OnFirstPause() {  // 0x1e536b0
        CreateAction(&Chapter5::OnFirstResume, "Chapter5::OnFirstResume", !paused);
        return 0;
    }
    int OnFirstResume() {  // 0x1e536f8
        CreateAction(&Chapter5::OnSecondPause, "Chapter5::OnSecondPause", paused);
        return 0;
    }
    int OnSecondPause() {  // 0x1e53758
        FadeOut(1);
        for (int role : {4, 2, 1, 3}) HumanKillAIActions(FindCharacterByRole(role, 0x65815fc6));
        CreateAction(&Chapter5::OnFadeIn, "Chapter5::OnFadeIn", paused, 1.5f);
        return 0;
    }
    int OnFadeIn() {  // 0x1e53908
        auto place = [](int role, uint32_t team, const char* name) {
            auto* actor = FindCharacterByRole(role, team);
            HumanKillAIActions(actor);
            if (const auto* loc = CScriptManager::Get()->GetSpawnLocator(name)) {
                SetInitialPosition(actor, loc->pos);
                SetInitialOrientation(actor, loc->dir);
            }
        };
        place(4, 0x61404271, "LC_Intro_TLAlpha_2");
        place(4, 0x65815fc6, "LC_Intro_TLBravo_2");
        place(2, 0x65815fc6, "LC_Intro_GBravo_2");
        place(1, 0x65815fc6, "LC_Intro_RBravo_2");
        place(3, 0x65815fc6, "LC_Intro_ARBravo_2");
        auto* ramp = game::CPropManager::Get()->FindGenericProp(CalcStrCRC("M5_prp_freewayofframp_01_loc"));
        char marker[] = "soldier01_locator";
        for (int role : {2, 1, 3}) {
            auto* actor = FindCharacterByRole(role, 0x61404271);
            HumanKillAIActions(actor);
            if (!ramp) continue;
            const int node = ramp->world->Find(ramp->node, CalcStrID(marker));
            ++marker[8];
            if (node < 0) continue;
            const auto transform = ramp->world->World(node);
            SetInitialPosition(actor, transform.Translation());
            SetInitialOrientation(actor, transform.Row(2));
        }
        CreateAction(&Chapter5::OnAfterFadeIn, "Chapter5::OnAfterFadeIn", paused, .5f);
        return 0;
    }
    int OnAfterFadeIn() {  // 0x1e54270
        game::CCinematicManager::Get()->Continue();
        CreateAction(&Chapter5::OnActuallyFadeIn, "Chapter5::OnActuallyFadeIn", !paused, 1);
        return 0;
    }
    int OnActuallyFadeIn() {  // 0x1e542c8
        FadeIn(1);
        return 0;
    }
};
}  // namespace

void Chapter5Register() {
    RegisterScript("Chapter5_1Script", []() -> std::unique_ptr<CScript> { return std::make_unique<Chapter5>(); });
}
void Chapter5Unregister() {
    UnregisterScript("Chapter5_1Script");
}
}  // namespace fsw::script
