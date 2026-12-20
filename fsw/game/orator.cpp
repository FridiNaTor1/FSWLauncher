#include "game/orator.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstring>
#include <utility>

#include "game/ai.h"
#include "game/dev_squad.h"
#include "game/ai_voice.h"
#include "game/objects.h"
#include "game/ai_tuning.h"
#include "game/pc_options.h"
#include "game/hud_widgets.h"
#include "interface/crc.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "sound/sound_engine.h"
#include "sound/timing.h"
#include "zero/zero_time.h"

namespace fsw::game {

namespace {
std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool IsTraining() { return CSettings::Get()->missionIndex >= 0; }

// CSoldier::GetSoundSource attaches to the neck node during normal non-OPFOR gameplay.
bool HasAttachedVoice(const CAISoldier& soldier) {
    return soldier.human && soldier.body && soldier.body->bodyState < 3 && soldier.side != 1;
}

scene::Vec3 VoicePosition(CHuman& body) {
    if (body.world && body.effectors[0] >= 0)
        return body.world->World(body.effectors[0]).Translation();
    return body.curPos;
}
}  // namespace

// 0x2a0030. Outside training a side-1 soldier speaks with his head's voice set (CHuman +0x464), or his own name
// when he has none.
std::string CAIOrator::BuildCueName(const CAISoldier* s, const std::string& cue, bool speechPrefix) {
    std::string who;
    if (s) {
        const char* name = InvertCRC(s->name);
        const std::string n = name ? name : "";
        if (s->side == 1) {
            who = IsTraining() ? "npcSoldier1" : s->human && s->human->voiceName ? s->human->voiceName : n;
        } else if (Lower(n) == "platoonleader") {  // CAISoldier::IsPlatoonLeader 0x24b4f8
            who = "platoonleader";
        } else if ((s->side == 0 || s->side == 2) && Lower(n).find("civilian") != std::string::npos) {
            who = "civilian";  // CAISoldier::IsCivilianByName 0x24b580
        } else {
            who = n;
        }
    }
    const std::string body = Lower("VO_" + who + "_" + cue);
    return (speechPrefix ? "Speech::" : "") + body;
}

// CSoundBank::FindCueIndex(const char*): CalcLowerCRC of the full name ("Speech::vo_..."), then the bank's cue
// list. The PC build (FSW.dll 0x102e3970) searches the list; the PS2 build's CRC overload (0x165738) is a stub that
// returns -1. The cue list here is the one every install plays from (sound/timing: the Speech bank's cues).
static bool SpeechCueExists(const std::string& name) {
    static const unsigned speech = [] {
        for (unsigned i = 0; i < std::size(kSoundBanks); ++i)
            if (std::strcmp(kSoundBanks[i].name, "Speech") == 0) return i;
        return ~0u;
    }();
    const auto* timing = fsw::sound::Timing(CalcLowerCRC(name.c_str()));
    return timing && timing->bank == speech;
}

// CAIVOSubscriber::ChooseStressedCue (PS2 0x244a40, PC 0x10123980). The PS2 lookup never finds a candidate, so it
// always ends in "_normal"; with the "Stressed voices" extra (default) the lookup is the PC's. A panicked soldier
// (IsPanicked 0x24d458: the panic level +0x18c, Setup's STRESS_PANICLEVEL, <= the stress +0x188) tries "_panic";
// one under fire (his team's IsUnderFireDeep 0x2530e0, or his own IsUnderFire) with stress >= STRESS_UNDERFIRELEVEL
// tries "_underfire"; in a training level (CSettings +0x1008 >= 0) each candidate is tried again with "_tng" added.
std::string CAIOrator::ChooseStressedCue(const std::string& cue, const CAISoldier* s) {
    if (!fsw::game::Options().stressedVoices || !s) return cue + "_normal";
    const std::string tng = IsTraining() ? "_tng" : "";
    const auto exists = [s](const std::string& c) { return SpeechCueExists(BuildCueName(s, c, true)); };
    const auto attempt = [&](const std::string& stressed, std::string* out) {
        bool found = false;
        if (exists(stressed)) *out = stressed, found = true;
        if (!tng.empty() && exists(stressed + tng)) *out = stressed + tng, found = true;
        return found;
    };
    std::string chosen = cue;
    const CAITuning* tuning = CAITuning::Get();
    if (tuning->stressPaniclevel <= s->stress && attempt(cue + "_panic", &chosen)) return chosen;
    const auto teamUnderFire = [s] {
        if (!s->team) return false;
        return std::any_of(s->team->soldiers.begin(), s->team->soldiers.end(),
                           [](const CAISoldier* m) { return m && m->IsUnderFire(); });
    };
    if ((teamUnderFire() || s->IsUnderFire()) && tuning->stressUnderfirelevel <= s->stress &&
        attempt(cue + "_underfire" + tng, &chosen))
        return chosen;
    chosen = cue + "_normal";
    if (!tng.empty() && exists(chosen + tng)) chosen += tng;
    return chosen;
}

// 0x29fd60 (CanTalk 0x29fd58: always; a soldier with the AI flag 0x1000 adds an empty line)
void CAIOrator::AddOration(const std::string& cue, float prio) {
    Oration line;
    line.cue = cue;
    line.priority = prio;
    AddOration(std::move(line));
}

void CAIOrator::AddOration(Oration oration) {
    if (RemovedFromRoster(soldier)) return;
    if (soldier && (soldier->flags98 & 0x1000)) oration.cue.clear();
    auto it = std::upper_bound(queue.begin(), queue.end(), oration,
                               [](const Oration& a, const Oration& b) { return a.priority < b.priority; });
    queue.insert(it, std::move(oration));
    Update(0.0f);
}

// 0x2a0150: the controller stays alive until a new line interrupts it or it finishes.
void CAIOrator::Flush(float threshold) {
    if (threshold > priority) return;
    queue.clear();
    exclusive = false;
    priority = 10.0f;
}

// 0x29ff60: above the current priority, a casualty does not hold a speech or gesture wait.
bool CAIOrator::Busy(float t) const {
    if (t < priority) return false;
    if (t == priority) return exclusive;
    if (soldier && soldier->IsDeadOrKnockedOut()) return false;
    return 0.0f < timeLeft || (soldier && soldier->GesticulatorBusy(false));
}

// 0x2a01b0: advance the active line and start at most one queued oration.
void CAIOrator::Update(float dt) {
    if (ctrl && ctrl->position && soldier && HasAttachedVoice(*soldier))
        ctrl->position = VoicePosition(*soldier->body);
    if (0.0f < timeLeft) {
        timeLeft -= dt;
        if (timeLeft <= 0.0f) timeLeft = 0.0f;
    }
    // 0x2a01b0 waits two orator updates before looking up the subtitle.
    if (subtitleDelay > 0 && --subtitleDelay == 0 && soldier) {
        const char* name = InvertCRC(soldier->name);
        std::string key = "Subtitles.";
        if (!name || Lower(name) == "error") key += soldier->human ? "opfor" : "civilian";
        else for (; *name; ++name)
            if (std::isalnum(static_cast<unsigned char>(*name))) key += *name;
        HUDSubtitles.AddSubtitle(CalcStrCRC(key.c_str()), subtitleSound, timeLeft);
    }
    if (!Busy(FLT_MAX)) {
        priority = 10.0f;
        exclusive = false;
        // The speech timer releases priority. Keep the controller so the next line can stop its source.
    }
    if (queue.empty() || Busy(queue.front().priority)) return;
    const float threshold = queue.front().priority;
    if (soldier && soldier->team) {
        const CAIOratorManager* manager = CAIOratorManager::Get();
        const auto talking = [&](const CAISoldier* member) {
            const CAIOrator* speaker = manager->Find(member);
            return speaker && speaker->Busy(threshold);
        };
        if (talking(CAIManager::Get()->SquadLeader()) ||
            std::any_of(soldier->team->soldiers.begin(), soldier->team->soldiers.end(), talking))
            return;
    }
    const Oration o = std::move(queue.front());
    queue.erase(queue.begin());
    if (!o.cue.empty()) {
        const std::string name = BuildCueName(soldier, o.cue, true);
        // 0x2a01b0 hashes the name with CalcLowerCRC, which records no name: a cue missing from the data is found
        // (CheckCueExistance: its bank through InvertCRC) only when something else named it, else it takes 1 s.
        const uint32_t cue = CalcLowerCRC(name.c_str());
        const uint32_t speaker = soldier ? soldier->name : 0u;
        CSoundEngine* se = CSoundEngine::Get();
        const bool available = se->CheckCueExistance(cue);
        MMI::BootLog("oration request: v=%u cue=%08x speaker=%08x radio=%u available=%u",
                     unsigned(MMI::BOLTVBlankCount), cue, speaker, unsigned(o.radio), unsigned(available));
        bool startedLocally = false;
        if (!available) {
            timeLeft = 1.0f;
        } else {
            if (ctrl) ctrl->Stop(true);
            // PlaySound (0x2a0760): the training instructor uses a 2D source.
            const bool positioned = soldier && soldier->body && !(soldier->name == 0x76be99c4u && IsTraining());
            const bool useRadio = positioned && o.radio && soldier->team && soldier->team->radioDistant;
            if (useRadio) {
                ctrl = CAIVOManager::Get()->PlayRadioSound(cue, speaker);
            } else {
                const float param = CRandomManager::Get()->GetSkyRand()->GetRandFloat();
                if (positioned) {
                    const scene::Vec3 position = HasAttachedVoice(*soldier) ? VoicePosition(*soldier->body) :
                                                                             soldier->body->GetHeadPos();
                    // the speaker's own source (CSoldier::GetSoundSource, vtable 0x26c)
                    auto source = soldier->body->GetSoundSource();
                    source->position = position;
                    ctrl = se->PlayControlledOn(source, cue, param, true);
                } else {
                    ctrl = se->PlayControlledOn(se->Get2DSource(), cue, param, true);
                }
            }
            startedLocally = ctrl && ctrl->bolt;
            timeLeft = ctrl ? ctrl->length : 0.0f;
            if (ctrl && ctrl->soundIndex != ~0u && (startedLocally || useRadio) && soldier && soldier->body) {
                subtitleSound = int(ctrl->soundIndex);
                subtitleDelay = 2;
                soldier->body->PlayHeadAnim(subtitleSound);
            }
        }
        lastCue = name;
        const char* who = soldier ? InvertCRC(soldier->name) : nullptr;
        MMI::BootLog("CAIOrator: t=%u %s: %s %.2fs", ZeroTime::GetTimeMs(), who ? who : "?", name.c_str(), timeLeft);
        if (startedLocally)
            MMI::BootLog("oration: v=%u cue=%08x speaker=%08x sound=%u", unsigned(MMI::BOLTVBlankCount), cue,
                         speaker, ctrl->soundIndex);
    }
    if (soldier && o.point) soldier->PointToPoint(o.destination);
    priority = o.priority;
    exclusive = o.exclusive;
}

bool CAIOrator::HandsignalInQueue() const {
    return std::any_of(queue.begin(), queue.end(), [](const Oration& line) {
        return line.point;
    });
}

CAIOratorManager* CAIOratorManager::Get() {
    static CAIOratorManager m;
    return &m;
}

CAIOrator* CAIOratorManager::Find(const CAISoldier* soldier) const {
    for (const auto& orator : m_orators)
        if (orator->soldier == soldier) return orator.get();
    return nullptr;
}

CAIOrator* CAIOratorManager::For(CAISoldier* s) {
    for (auto& o : m_orators)
        if (o->soldier == s) return o.get();
    m_orators.push_back(std::make_unique<CAIOrator>(s));
    return m_orators.back().get();
}

}  // namespace fsw::game
