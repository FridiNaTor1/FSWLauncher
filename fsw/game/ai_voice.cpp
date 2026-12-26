#include "dev_switch.h"
#include "game/dev_squad.h"
#include "game/ai_voice.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "game/ai.h"
#include "game/ai_tuning.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/objects.h"
#include "game/orator.h"
#include "game/physics.h"
#include "game/players.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "sound/sound_engine.h"
#include "utility/zero_file.h"

namespace fsw::game {

namespace {
uint32_t Crc(const std::string& name) { return CalcLowerCRC(name.c_str()); }

std::string Lower(std::string word) {
    for (char& c : word)
        if ('A' <= c && c <= 'Z') c = char(c + ('a' - 'A'));
    return word;
}

CAISoldier* FindActor(const std::string& name) {
    const std::string lower = Lower(name);
    for (CAISoldier* s : CAIManager::Get()->AllSoldiers()) {
        const char* who = InvertCRC(s->name);
        if (who && Lower(who).find(lower) != std::string::npos) return s;
    }
    return nullptr;
}

bool IsMedic(const CAISoldier* soldier) {
    const char* who = InvertCRC(soldier->name);
    return who && Lower(who).find("medic") != std::string::npos;
}

float Number(const std::string& value) { return std::strtof(value.c_str(), nullptr); }
uint32_t Flags(const std::string& value) { return uint32_t(std::strtoul(value.c_str(), nullptr, 10)); }

template<class Function>
void ForEachEntry(std::string_view list, char separator, Function visit) {
    while (!list.empty()) {
        const size_t end = list.find(separator);
        visit(list.substr(0, end));
        if (end == std::string_view::npos) break;
        list.remove_prefix(end + 1);
    }
}

uint32_t NormalizeMoveEvent(uint32_t type) {
    switch (type) {
    case 0x0171a316u: case 0x17685162u: case 0x541739dcu:
    case 0x8f2b89f2u: case 0xb04a8926u: case 0xf087cf00u: case 0xf8b1f561u:
        return 0xcc54e14cu;  // CAIVOManager::HandleMsg collapses these order variants to Command_MoveToOpen.
    default:
        return type;
    }
}
}  // namespace

CAIVOManager* CAIVOManager::Get() {
    static CAIVOManager manager;
    return &manager;
}

void CAIVOManager::Reset() {
    for (const auto& call : radioCalls)
        if (call.line) call.line->Stop(true);
    *this = CAIVOManager{};
}

bool CAIVOManager::Setup() {
    const ZeroFile file("VOAI.csv", "rt");
    return file.IsOpen() && Load({reinterpret_cast<const char*>(file.Data()), file.Size()});
}

// 0x2420b8: a bucket, subscriber, and relationship table, each headed by its column names.
bool CAIVOManager::Load(std::string_view csv) {
    Reset();
    const size_t nul = csv.find('\0');
    auto rows = ParseCsv(std::string(csv.substr(0, nul)));
    enum class Section { None, Buckets, Subscribers, Relationships };
    Section section = Section::None;
    for (const auto& row : rows) {
        if (row.empty() || row.front().empty()) continue;
        if (row[0] == "MACROEVENT") {
            section = Section::Buckets;
            continue;
        }
        if (row[0] == "SUBSCRIBER") {
            section = Section::Subscribers;
            continue;
        }
        if (row[0] == "RELATIONSHIPS") {
            section = Section::Relationships;
            continue;
        }
        if (section == Section::Buckets && row.size() >= 7) {
            Bucket bucket;
            bucket.type = Crc(row[0]);
            bucket.lastEvent.type = bucket.type;
            bucket.threshold = Number(row[1]);
            bucket.decay = Number(row[2]);
            bucket.cooldown = Number(row[3]);
            bucket.priority = Number(row[4]);
            bucket.probability = Number(row[5]);
            bucket.flags = Flags(row[6]);
            if (row.size() >= 8)
                ForEachEntry(row[7], ';', [&](std::string_view entry) {
                    const size_t split = entry.find(':');
                    if (split == std::string_view::npos) return;
                    bucket.microEvents.push_back({Crc(std::string(entry.substr(0, split))),
                                                  Number(std::string(entry.substr(split + 1)))});
                });
            buckets.push_back(std::move(bucket));
        } else if (section == Section::Subscribers && row.size() >= 10) {
            Bucket* bucket = FindBucket(Crc(row[1]));
            if (!bucket) continue;
            CAIVOSubscriber sub;
            if (row[0][0] == '*') sub.wildcard = CalcLowerCRC(row[0].c_str() + 1);
            else if (!(sub.named = FindActor(row[0]))) continue;
            sub.handSignal = row[2].empty() ? 0xc9ef9119u : Crc(row[2]);
            if (Crc(row[3]) != 0xc9ef9119u) sub.cue = row[3];  // none
            const auto marker = Lower(sub.cue).find("*name");
            if (marker != std::string::npos) {
                sub.cue.resize(marker);
                sub.cueUsesSoldierName = true;
            }
            sub.priority = Number(row[4]);
            sub.probability = Number(row[5]);
            sub.flags = Flags(row[6]);
            ForEachEntry(row[7], ';', [&](std::string_view cin) {
                if (!cin.empty() && Crc(std::string(cin)) != 0xc9ef9119u)
                    sub.cinematics.push_back(Crc(std::string(cin)));
            });
            sub.maxDistance = Number(row[8]);
            sub.delay = Number(row[9]);
            if (row.size() > 10 && !row[10].empty()) sub.chain = Crc(row[10]);
            bucket->subscribers.push_back(std::move(sub));
        } else if (section == Section::Relationships && row.size() >= 2) {
            CAISoldier* from = FindActor(row[0]);
            if (!from) continue;
            ForEachEntry(row[1], ';', [&](std::string_view entry) {
                const size_t split = entry.find(':');
                if (split == std::string_view::npos) return;
                if (CAISoldier* to = FindActor(std::string(entry.substr(0, split))))
                    relationships.push_back({from, to, Number(std::string(entry.substr(split + 1)))});
            });
        }
    }
    return !buckets.empty();
}

CAIVOManager::Bucket* CAIVOManager::FindBucket(uint32_t type) {
    for (Bucket& bucket : buckets)
        if (bucket.type == type) return &bucket;
    return nullptr;
}

int CAIVOManager::MusicIntensity() {
    const Bucket* bucket = FindBucket(0x6f0f7415u);  // InteractiveMusic_Intensity
    if (!bucket || bucket->threshold <= 0) return -1;
    return int(bucket->size * 10000.0f / bucket->threshold);
}

size_t CAIVOManager::SubscriberCount(uint32_t type) const {
    for (const Bucket& bucket : buckets)
        if (bucket.type == type) return bucket.subscribers.size();
    return 0;
}

bool CAIVOManager::HasRelationship(const CAISoldier* from, const CAISoldier* to) const {
    for (const auto& relationship : relationships)
        if (relationship.from == from && relationship.to == to && relationship.time <= to->timeWithTeam)
            return true;
    return false;
}

// CAIVOBucket::ProcessMacroEvent (0x241e88): give subscribers the bucket settings and start the cooldown.
void CAIVOManager::Dispatch(const MVOMacroEvent& event) {
    if (!m_enabled) return;
    Bucket* bucket = FindBucket(NormalizeMoveEvent(event.type));
    if (!bucket || bucket->remaining != 0.0f) return;
    for (auto& sub : bucket->subscribers)
        sub.Activate(*this, event, bucket->priority, bucket->probability, bucket->flags, true);
    bucket->remaining = bucket->cooldown;
}

void CAIVOManager::Send(const MVOMacroEvent& event) { messages.push_back(event); }

// The soldier-contact voice events from CAIThreat::Spot (0x23ed10).
void CAIVOManager::SendSighting(CAISoldier& observer, const CAISoldier& target, const scene::Vec3& position) {
    auto post = [&](uint32_t event) {
        if (FindBucket(event)) Send({event, observer.team, &observer, nullptr, position});
    };
    constexpr uint32_t kEnemySighted = 0x11ac9c9fu;
    if (observer.side == 0) {
        const CWeapon* weapon = target.human->weapons[0];
        if (weapon && weapon->typeCrc == 0x124b3899u) {
            post(0xad76c7f7u);  // Alert_SpotHeavyWeapon
        } else {
            const char* name = InvertCRC(target.name);
            const bool sniper = name && Lower(name).find("sniper") != std::string::npos;
            post(sniper ? 0x6cb8054bu : kEnemySighted);
        }
    } else if (observer.side == 1) {
        post(kEnemySighted);
        if (target.side == 0) post(0xd2e9f5f1u);  // Alert_USSighted
    }
}

void CAIVOManager::ProcessMessages() {
    auto ready = std::exchange(messages, {});
    for (const auto& event : ready) Dispatch(event);
}

// PlayRadioSound (0x242da0) selects a recording for the orator, then stops that controller.
// The radio call uses the same parameter for a second sample selection after its lead-in.
std::shared_ptr<CSoundController> CAIVOManager::PlayRadioSound(uint32_t cue, uint32_t speaker) {
    auto* engine = CSoundEngine::Get();
    // 0x242da0 acquires this once. SetMixBin(2) at 0x165708 is empty on PAL.
    if (!radioSource) radioSource = engine->Get2DSource();
    const float param = CRandomManager::Get()->GetSkyRand()->GetRandFloat();
    auto preview = engine->PlayControlledOn(radioSource, cue, param, true);
    if (!preview || !preview->bolt) return {};
    radioCalls.insert(radioCalls.begin(), RadioCall{cue, speaker, param, 0.0f, {}});
    preview->Stop(true);
    return preview;
}

// CAIVORadioCall::Update (0x242fa0) starts speech after a half-second lead-in.
// The PAL build suppresses the lead-in cue and never signals controller completion:
// CSoundEngine::UpdateNotifications (0x164508) is empty. Release the silent call
// once its native source ends without playing the sign-off cue.
bool CAIVOManager::RadioCall::Update(float dt, const std::shared_ptr<CSoundSource>& source) {
    if (!line) {
        elapsed += dt;
        if (elapsed < 0.5f) return true;
        line = CSoundEngine::Get()->PlayControlledOn(source, cue, param, false);
        if (line && line->bolt)
            MMI::BootLog("oration: v=%u cue=%08x speaker=%08x sound=%u", unsigned(MMI::BOLTVBlankCount), cue,
                         speaker, line->soundIndex);
    }
    return line && line->bolt;
}

// CAIVOBucket::Activate (0x241cc0): buckets without subscribers retain their level at the threshold.
void CAIVOManager::Activate(Bucket& bucket) {
    static const bool devBuckets = fsw::DevSwitch("FSW_DEV_VOBUCKETS") != nullptr;  // dev only
    if (devBuckets)
        MMI::BootLog("vo bucket: v=%u %08x subscribers %zu soldier %08x", unsigned(MMI::BOLTVBlankCount), bucket.type,
                     bucket.subscribers.size(), bucket.lastEvent.soldier ? bucket.lastEvent.soldier->name : 0u);
    if (bucket.subscribers.empty()) {
        bucket.size = bucket.threshold;
    } else {
        bucket.size = 0;
        Send(bucket.lastEvent);
    }
}

// CAIVOBucket::Update (0x241bd0): negative decay fills the bucket even when empty.
void CAIVOManager::Update(float dt) {
    for (auto it = radioCalls.begin(); it != radioCalls.end();) {
        if (it->Update(dt, radioSource)) ++it;
        else it = radioCalls.erase(it);
    }
    if (!m_enabled) return;
    for (auto& bucket : buckets) {
        bucket.size = std::max(0.0f, bucket.size - bucket.decay * dt);
        bucket.remaining = std::max(0.0f, bucket.remaining - dt);
        if (bucket.threshold <= bucket.size) Activate(bucket);
        for (auto& sub : bucket.subscribers)
            sub.Update(*this, dt, bucket.priority, bucket.probability, bucket.flags);
    }
}

// CAIVOBucket::ProcessMicroEvent (0x241d20..0x241df0): cross the threshold when accepting the event,
// before the next update can drain the bucket.
void CAIVOManager::MicroEvent(uint32_t type, CAITeam* team, CAISoldier* soldier) {
    if (!m_enabled) return;
    for (auto& bucket : buckets) {
        // This bucket ignores soldier events that lack a team.
        if (bucket.type == 0x6f0f7415u && soldier && !soldier->team) continue;
        for (const auto& micro : bucket.microEvents) {
            if (micro.type != type) continue;
            bucket.lastEvent.team = soldier ? soldier->team : team;
            bucket.lastEvent.soldier = soldier;
            if (bucket.remaining > 0.0f) continue;
            bucket.size += micro.weight;
            if (bucket.threshold <= bucket.size) Activate(bucket);
        }
    }
}

std::vector<CAISoldier*> CAIVOSubscriber::BuildWildcardSoldierList(const MVOMacroEvent& event, uint32_t wildcard) {
    CAITeam* team = event.team;
    CAISoldier* selected = event.soldier;
    auto one = [](CAISoldier* soldier) {
        return soldier ? std::vector<CAISoldier*>{soldier} : std::vector<CAISoldier*>{};
    };
    switch (wildcard) {
    case 0x212d6faeu: return one(selected);  // Root
    case 0xfe3e7bc2u: return one(team ? team->leader : nullptr);  // TeamLeader
    case 0x663e22a3u: return one(CAIManager::Get()->SquadLeader());
    case 0x4bf3589fu: return one(selected && selected->side == 0 ? selected : nullptr);  // Soldier
    case 0xfdbd3e74u: return one(selected && selected->side == 0 && selected->team ? selected : nullptr);
    case 0x21f71c84u:
        return one(selected && (!selected->team || selected->team->leader != selected) ? selected : nullptr);
    case 0xb71d8a7eu:  // Opfor
        if (selected && selected->side == 1) return one(selected);
        return one(event.other && event.other->side == 1 ? event.other : nullptr);
    case 0xdc3c9e1au: return one(selected && selected->side == 2 ? selected : nullptr);  // Medic
    case 0x7d675483u:
        return one(selected && selected->side == 2 && !IsMedic(selected) ? selected : nullptr);  // Civilian
    case 0xabe19e73u:
        team = CAIManager::Get()->GetTeamFromUI(1);
        return one(team ? team->leader : nullptr);
    case 0xc74f7cadu:
        team = CAIManager::Get()->GetTeamFromUI(2);
        return one(team ? team->leader : nullptr);
    case 0xaa90cf7bu: case 0x4f4c5682u: case 0x7643b11au: {
        const int role = wildcard == 0xaa90cf7bu ? 3 : wildcard == 0x4f4c5682u ? 2 : 1;
        if (team)
            for (auto* soldier : team->soldiers)
                if (soldier->role == role) return one(soldier);
        return {};
    }
    case 0xd19ed41au:
        return team ? std::vector<CAISoldier*>(team->soldiers.rbegin(), team->soldiers.rend()) :
                      std::vector<CAISoldier*>{};
    case 0xcb1c8c9bu: team = CAIManager::Get()->GetTeamFromUI(1); break;
    case 0x125e98ddu: team = CAIManager::Get()->GetTeamFromUI(2); break;
    case 0xade4006au: case 0xe765aac8u: case 0x37e1c6d9u: break;
    default: return {};
    }
    if (!team) return {};
    const CAITuning& tuning = *CAITuning::Get();
    ZeroRandom* sky = CRandomManager::Get()->GetSkyRand();
    int count = 1;
    if (int(sky->GetRand(100)) < tuning.voSecondguyteamspeakchance) ++count;
    if (int(sky->GetRand(100)) < tuning.voThirdguyteamspeakchance) ++count;
    auto result = one(wildcard == 0xe765aac8u ? selected : wildcard == 0x37e1c6d9u ? team->leader : nullptr);
    for (int i = 0; i < count; ++i)
        if (CAISoldier* soldier = team->RandomMember(result)) result.insert(result.begin(), soldier);
    if (wildcard == 0xe765aac8u) std::erase(result, selected);
    if (wildcard == 0x37e1c6d9u) std::erase(result, team->leader);
    return result;
}

// 0x244e58: use the sky stream for the subscriber roll, even at 100 percent. Re-roll after a pre-delay.
void CAIVOSubscriber::Activate(CAIVOManager& manager, const MVOMacroEvent& event, float bucketPriority,
                               float bucketProbability, uint32_t bucketFlags, bool schedule) {
    if (!(CRandomManager::Get()->GetSkyRand()->GetRandFloat() * 100.0f <= bucketProbability + probability)) return;
    if (schedule && delay > 0.0f) {
        remaining = delay;
        pending = event;
        return;
    }
    auto speakers = BuildWildcardSoldierList(event, wildcard);
    if (named) speakers.push_back(named);
    for (CAISoldier* speaker : speakers) {
        if (RemovedFromRoster(speaker)) continue;
        if (event.soldier && (flags & 2) && !manager.HasRelationship(speaker, event.soldier)) continue;
        if ((flags & 4) && event.team && event.team->GetSoldierCount(true) < 2) continue;
        if (!cue.empty() || handSignal != 0xc9ef9119u) {
            QueueLine(event, *speaker, bucketPriority, bucketFlags);
        }
        if (cinematics.empty()) continue;
        // The hand signal is only played near the camera (and in its sight with flag 8). An online game has a camera
        // on each machine: there the signal always plays, so both machines draw its choice below (the PS2 reads its
        // own camera and leaves the partner's game to CAIManager::Resync).
        const scene::Vec3 camera = CCameraManager::Get()->CurrentMatrix().Translation();
        const scene::Vec3 position = speaker->GetWorldPos();
        const scene::Vec3 diff = camera - position;
        if (!coop::Lockstep() && maxDistance != 0.0f && maxDistance * maxDistance <
            diff.x * diff.x + diff.y * diff.y + diff.z * diff.z) continue;
        if (!coop::Lockstep() && (flags & 8) &&
            !CPhysicsManager::TraceLine(position, camera, nullptr, nullptr, false, false)) continue;
        const size_t choice = cinematics.size() == 1 ? 0 :
                              CRandomManager::Get()->GetAIRand()->GetRand(uint32_t(cinematics.size()));
        CCinematicManager::Get()->StartCinematic(speaker, cinematics[choice], false, true,
                                                 event.other, 0.1f, false, false);
    }
    if (chain) {
        MVOMacroEvent follow = event;
        follow.type = chain;
        manager.Send(follow);
    }
}

void CAIVOSubscriber::QueueLine(const MVOMacroEvent& event, CAISoldier& speaker, float bucketPriority,
                                uint32_t bucketFlags) {
    CAIOrator* orator = CAIOratorManager::Get()->For(&speaker);
    std::string line = cue;
    if (cueUsesSoldierName && event.soldier) {
        if (const char* name = InvertCRC(event.soldier->name)) line += "_" + std::string(name);
    }
    CAIOrator::Oration oration;
    oration.cue = CAIOrator::ChooseStressedCue(line, &speaker);
    oration.priority = bucketPriority + priority;
    oration.exclusive = (flags & 1) != 0;
    oration.radio = (bucketFlags & 16) != 0;
    if (bucketFlags & 1) orator->Flush(bucketPriority);
    if (handSignal == 0x5fe84c61u) {  // point
        oration.point = true;
        oration.destination = event.destination;
    } else if (handSignal == 0xad33767du && speaker.human) {
        speaker.human->TriggerAnimation(0x19);
    }
    orator->AddOration(std::move(oration));
}

void CAIVOSubscriber::Update(CAIVOManager& manager, float dt, float bucketPriority, float bucketProbability,
                             uint32_t bucketFlags) {
    if (remaining > 0.0f && (remaining -= dt) <= 0.0f)
        Activate(manager, pending, bucketPriority, bucketProbability, bucketFlags, false);
}

}  // namespace fsw::game
