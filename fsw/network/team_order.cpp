#include "game/rifle.h"
#include "network/team_order.h"
#include "game/players.h"
#include "game/movement_cursor.h"
#include "game/report.h"
#include "game/ai_voice.h"
#include "game/hud_cmd.h"
#include "game/objects.h"

#include <bit>
#include <cmath>

namespace fsw::coop {
namespace {
// PAL CNetCommands 0x224698..0x225268. Marshal fields explicitly, including
// vector components, so no object pointers or native padding cross the wire.
void put(std::string& s, size_t pos, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) s[pos+i] = char((v >> (8*i)) & 255);
}
uint32_t word(std::string_view s, size_t pos) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= uint32_t(uint8_t(s[pos+i])) << (8*i);
    return value;
}
std::string order(int type, int team, size_t length) {
    std::string s(length, 0);
    s[0] = char(type);
    put(s, 4, team);
    return s;
}
void put(std::string& s, size_t pos, scene::Vec3 v) {
    put(s,pos,std::bit_cast<uint32_t>(v.x));
    put(s,pos+4,std::bit_cast<uint32_t>(v.y));
    put(s,pos+8,std::bit_cast<uint32_t>(v.z));
}
bool read(std::string_view s, size_t pos, scene::Vec3& v) {
    v = {std::bit_cast<float>(word(s,pos)), std::bit_cast<float>(word(s,pos+4)),
         std::bit_cast<float>(word(s,pos+8))};
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
void put(std::string& s, size_t pos, const game::CTargetBoxInfo& b) {
    put(s,pos,b.pos);
    put(s,pos+12,b.dir);
    for (int i = 0; i < 4; ++i) put(s,pos+24+12*i,b.corners[i]);
    put(s,pos+72,b.viewerPos);
    put(s,pos+84,b.cameraPos);
    put(s,pos+96,std::bit_cast<uint32_t>(b.cosine));
}
bool read(std::string_view s, size_t pos, game::CTargetBoxInfo& b) {
    for (int i = 0; i < 4; ++i)
        if (!read(s,pos+24+12*i,b.corners[i])) return false;
    b.cosine = std::bit_cast<float>(word(s,pos+96));
    return std::isfinite(b.cosine) && read(s,pos,b.pos) && read(s,pos+12,b.dir) &&
           read(s,pos+72,b.viewerPos) && read(s,pos+84,b.cameraPos);
}
}

std::string Encode(SoldierOrder type, uint32_t actor, scene::Vec3 vector) {
    const bool hasVector = type == SoldierOrder::Turn || type == SoldierOrder::Recon;
    auto s = order(int(type),0,hasVector ? 20 : 8);
    put(s,4,actor);
    if (hasVector) put(s,8,vector);
    return s;
}

std::string Encode(SoldierOrder type, uint32_t actor, const game::CTargetBoxInfo& box) {
    auto s = order(int(type),0,108);
    put(s,4,actor);
    put(s,8,box);
    return s;
}

std::string Encode(const game::CAISoldier& actor, const game::CGrenadeCursor& cursor, int item) {
    // SendGrenadeOrder 0x1f2b10 uses a team CRC and role instead of a pointer.
    if (!actor.team || cursor.count < 2 || cursor.count > cursor.points.size()) return {};
    auto s = order(9,0,64);
    put(s,8,actor.team->crc);
    put(s,12,actor.role);
    put(s,16,cursor.points[1]);
    put(s,32,cursor.velocity);
    put(s,44,cursor.points[cursor.count-1]);
    put(s,56,cursor.tossSlot == 7 ? 2 : cursor.tossSlot == 6 ? 1 : cursor.tossSlot == 5 ? 3 : 0);
    put(s,60,item);
    return s;
}

// SendUIDenyVO 0x2252e8 and operator<< 0x494210: team net ID followed by the voice macro.
std::string UIDenyVO(uint32_t teamCrc, uint32_t event) {
    auto s = order(22,0,12);
    put(s,4,teamCrc);
    put(s,8,event);
    return s;
}

std::string Report(uint32_t teamCrc) {
    auto s = order(19,0,8);
    put(s,4,teamCrc);
    return s;
}

std::string Encode(TeamOrder type, int team) { return order(int(type),team,8); }

std::string Encode(int team, scene::Vec3 heading) {
    auto s = order(13,team,20);
    put(s,8,heading);
    return s;
}

// SendIndirectFire 0x224f18, operator<< 0x493c98: team and confirmed target.
std::string EncodeIndirect(int team, scene::Vec3 target) {
    auto s = order(15,team,20);
    put(s,8,target);
    return s;
}

// CNetCommandFallBack (14): the team and the direction (CNetCommands::ProcessFallBack 0x226df8)
std::string EncodeFallback(int team, scene::Vec3 direction) {
    auto s = order(14,team,20);
    put(s,8,direction);
    return s;
}

std::string Encode(const game::MFireOrder& m) {
    auto s = order(m.type ? 4 : 3,m.team,112);
    put(s,8,m.box);
    s[108] = m.busy;
    return s;
}

std::string Encode(const game::MCommandOrder& m) {
    if (m.special && m.interaction) {
        auto s = order(20,m.team,132);
        put(s,8,static_cast<game::CAISoldier*>(m.interaction)->name);
        put(s,12,m.pos);
        s[24] = m.typeD;
        put(s,28,m.fast ? 2 : int(m.target.suppress));
        put(s,32,m.target.box);
        return s;
    }
    auto s = order(m.fast ? 2 : (m.target.suppress ? 12 : 11),m.team,m.fast ? 40 : 140);
    put(s,8,m.pos);
    if (!m.fast) put(s,20,m.target.box);
    const int offset = m.fast ? 20 : 120;
    s[offset] = m.formOrientSet;
    put(s,offset+4,m.facing);
    s[offset+16] = m.typeD;
    return s;
}

std::string EncodeRagdollPose(uint32_t human, uint32_t activation, bool carry, const std::vector<scene::Mat4>& pose) {
    const size_t length = 16 + 48 * pose.size();
    if (pose.empty() || length > 632) return {};
    auto s = order(32,0,length);
    s[1] = carry ? 1 : 0;
    put(s,4,human);
    put(s,8,activation);
    put(s,12,uint32_t(pose.size()));
    for (size_t i = 0; i < pose.size(); ++i)
        for (int r = 0; r < 4; ++r)
            put(s,16+48*i+12*size_t(r),scene::Vec3{pose[i].m[r][0], pose[i].m[r][1], pose[i].m[r][2]});
    return s;
}

namespace {
bool DispatchRagdollPose(std::string_view s) {
    // The host's own (Alpha's slot) only: a guest never publishes
    if (current != Player::One || s.size() < 16 || uint8_t(s[1]) > 1) return false;
    const uint32_t count = word(s,12);
    if (count == 0 || s.size() != 16 + 48 * size_t(count)) return false;
    std::vector<scene::Mat4> pose(count);
    for (uint32_t i = 0; i < count; ++i) {
        for (int r = 0; r < 4; ++r) {
            scene::Vec3 row;
            if (!read(s,16+48*size_t(i)+12*size_t(r),row)) return false;
            pose[i].m[r][0] = row.x, pose[i].m[r][1] = row.y, pose[i].m[r][2] = row.z;
            pose[i].m[r][3] = r == 3 ? 1.f : 0.f;
        }
    }
    return game::ApplyRagdollPoseOrder(word(s,4), word(s,8), s[1] != 0, pose);
}
}

std::string EncodeRifle(uint32_t actor, uint32_t input) {
    auto s = order(33,0,12);
    put(s,4,actor);
    put(s,8,input);
    return s;
}

bool Dispatch(std::string_view s) {
    if (s.size() < 8) return false;
    if (s[0] == 33) {
        if (s.size()!=12) return false;
        if (!word(s,4)) return game::rifle::receive(nullptr,word(s,8));
        for (auto* actor : game::CAIManager::Get()->AllSoldiers())
            if (actor->name==word(s,4)) return game::rifle::receive(actor,word(s,8));
        return false;
    }
    if (s[0] == 32) return DispatchRagdollPose(s);
    if (s[0] == 19 || s[0] == 22) {
        if (s.size() != (s[0] == 19 ? 8u : 12u)) return false;
        auto* ai = game::CAIManager::Get();
        auto* squad = ai->GetTeamByCRC(word(s,4));
        if (!squad) return false;
        for (int id = 1; id <= 3; ++id) {
            if (CanCommand(id) && ai->GetTeamFromUI(id) == squad) {
                if (s[0] == 19) game::CAIVOReportManager::Get()->PlayReport(squad);
                // ProcessUIDenyVO 0x2272c0 -> MTeamVOOrder 0x1f4fc8, no individual speaker.
                else game::CAIVOManager::Get()->Send({word(s,8), squad, nullptr, nullptr, {}});
                return true;
            }
        }
        return false;
    }
    if (s[0] == 9) {
        if (s.size() != 64 || word(s,56) > 3 || (word(s,60) != 1 && word(s,60) != 2)) return false;
        auto* ai = game::CAIManager::Get();
        auto* squad = ai->GetTeamByCRC(word(s,8));
        if (!squad || !CanCommand(game::UIGetTeamID(squad))) return false;
        scene::Vec3 start, velocity, end;
        if (!read(s,16,start) || !read(s,32,velocity) || !read(s,44,end)) return false;
        for (auto* actor : squad->soldiers) {
            if (actor->role != int(word(s,12))) continue;
            constexpr int slots[] = {4,6,7,5};  // 3: the low toss
            const uint32_t slot = word(s,56);
            ai->HandleGrenadeOrder(*actor,start,int(word(s,60)),slots[slot],velocity);
            break;
        }
        return true;
    }
    if (s[0] >= 21) {
        auto type = SoldierOrder(s[0]);
        scene::Vec3 vector;
        game::CTargetBoxInfo box;
        switch (type) {
        case SoldierOrder::Point: case SoldierOrder::Special:
            if (s.size() != 108 || !read(s,8,box)) return false;
            break;
        case SoldierOrder::Turn: case SoldierOrder::Recon:
            if (s.size() != 20 || !read(s,8,vector)) return false;
            break;
        case SoldierOrder::GPSBegin: case SoldierOrder::GPSEnd:
            if (s.size() != 8) return false;
            break;
        default: return false;
        }
        for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
            if (actor->name != word(s,4)) continue;
            if (!actor->team || !CanCommand(game::UIGetTeamID(actor->team))) return false;
            game::ApplySoldierOrder(*actor,type,vector,box);
            return true;
        }
        return false;
    }
    const int team = int(word(s,4));
    if (!CanCommand(team)) return false;
    auto* ai = game::CAIManager::Get();
    switch (s[0]) {
    case 6: case 7:
        if (s.size() != 8) return false;
        if (s[0] == 6) ai->HandleTakeCoverOrder(team);
        else ai->HandleCancelOrder(team);
        return true;
    case 15: {
        scene::Vec3 target;
        if (team == 3 || s.size() != 20 || !read(s,8,target)) return false;
        auto* squad = ai->GetTeamFromUI(team);
        if (!squad) return false;
        // ProcessIndirectFire 0x226e80. The first confirmation in a turn consumes the shared request.
        auto* areas = game::CMovementCursor::MissionAreas();
        if (areas->supportAvailable && game::CMovementCursor::IsTargetPos(target)) {
            areas->supportCaller = squad->crc;
            areas->supportRequested = true;
            areas->supportAvailable = false;
        }
        return true;
    }
    case 14: {
        scene::Vec3 direction;
        if (s.size() != 20 || !read(s,8,direction)) return false;
        ai->HandleFallbackOrder(team,direction);
        return true;
    }
    case 13: {
        scene::Vec3 heading;
        if (s.size() != 20 || !read(s,8,heading)) return false;
        ai->HandleTurnInPlaceOrder(team,heading);
        return true;
    }
    case 3: case 4: {
        game::MFireOrder m;
        if (s.size() != 112 || !read(s,8,m.box)) return false;
        m.team = team;
        m.type = s[0] == 4;
        m.busy = s[108] != 0;
        ai->HandleFireOrder(m);
        return true;
    }
    case 2: case 11: case 12: case 20: {
        game::MCommandOrder m;
        m.team = team;
        m.special = s[0] == 20;
        if (m.special) {
            if (s.size() != 132 || !read(s,12,m.pos) || !read(s,32,m.target.box)) return false;
            for (auto* actor : ai->AllSoldiers())
                if (actor->name == word(s,8)) m.interaction = actor;
            if (!m.interaction) return false;
            m.typeD = s[24] != 0;
            m.fast = word(s,28) == 2;
            m.target.suppress = word(s,28) == 1;
        } else {
            m.fast = s[0] == 2;
            const size_t offset = m.fast ? 20 : 120;
            if (s.size() != offset+20 || !read(s,8,m.pos) || !read(s,offset+4,m.facing)) return false;
            if (!m.fast && !read(s,20,m.target.box)) return false;
            m.target.suppress = s[0] == 12;
            m.formOrientSet = s[offset] != 0;
            m.typeD = s[offset+16] != 0;
        }
        ai->HandleCommandOrder(m);
        return true;
    }
    default: return false;
    }
}
}
