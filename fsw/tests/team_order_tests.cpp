#include "network/session.h"
#include "managers/random_manager.h"
#include "managers/replay_manager.h"
#include "network/team_order.h"
#include "game/players.h"
#include "game/ai_voice.h"
#include "game/objects.h"
#include "game/movement_cursor.h"
#include "game/hud_cmd.h"
#include "game/hud_dpad.h"
#include "script/script_manager.h"
#include <iostream>

using namespace fsw;
using namespace fsw::coop;
#define CHECK(x) do { if (!(x)) { std::cerr << #x << " failed\n"; return 1; } } while (false)
int main() {
    Configure(Mode::Online, Player::One);
    CHECK(Encode(TeamOrder::Cover,1) == std::string("\6\0\0\0\1\0\0\0",8));
    CHECK(!Dispatch(Encode(TeamOrder::Cancel,2)));
    CHECK(!Dispatch(Encode(TeamOrder::Cancel,0)));
    CHECK(!Dispatch(Report(123)));
    {
        game::CAISoldier leader;
        auto* ai = game::CAIManager::Get();
        ai->AddSoldier(&leader, game::kTeam0);
        auto denial = UIDenyVO(game::kTeam0, 0x7903df66u);
        CHECK(denial == std::string("\x16\0\0\0\x71\x42\x40\x61\x66\xdf\x03\x79", 12));
        CHECK(Dispatch(denial));
        CHECK(!Dispatch(denial.substr(0, 11)) && !Dispatch(denial + "x"));
        CHECK(!Dispatch(UIDenyVO(123, 0x7903df66u)));
        game::CGrenadeCursor arc;
        arc.count = 2;
        arc.tossSlot = 5;
        auto low = Encode(leader, arc, 1);
        CHECK(low.size() == 64 && low[56] == 3 && Dispatch(low));
        low[56] = 4;
        CHECK(!Dispatch(low));
        auto* areas = game::CMovementCursor::MissionAreas();
        game::LevelTriggerBox region;
        region.nameCrc = 101;
        region.halfX = region.halfZ = 2;
        script::CScriptManager::Get()->AddTriggerBox(region);
        areas->supportArea = region.nameCrc;
        areas->supportAvailable = true;
        auto strike = EncodeIndirect(1, {});
        CHECK(strike.size() == 20 && strike[0] == 15 && strike[4] == 1);
        CHECK(!Dispatch(strike.substr(0, 19)));
        CHECK(Dispatch(EncodeIndirect(1, {10,0,0})) && !areas->supportRequested);
        CHECK(Dispatch(strike) && areas->supportRequested && !areas->supportAvailable);
        CHECK(areas->supportCaller == game::kTeam0);
        // A valid pick and ACTION up (LMOUSE) take the same path through the HUD and split-screen queue.
        Configure(Mode::Split);
        auto* hud = game::CHUDCmd::Get();
        hud->state = &game::CHUDGrenadeState::s_Instance;
        hud->flags = 0x2001;
        game::CHUDDPad::Get()->SetSelectedGrenade(3);
        areas->supportAvailable = areas->valid = true;
        areas->supportRequested = false;
        areas->supportCaller = 0;
        areas->loc.pos = {1,0,1};
        hud->OnButtonUp({0, 0x140, 0});
        CHECK(areas->supportRequested && !areas->supportAvailable && areas->supportCaller == game::kTeam0);
        CHECK(hud->state == &game::CHUDInactiveState::s_Instance && !(hud->flags & 0x2000));
        Configure(Mode::Online, Player::One);
        script::CScriptManager::Get()->Reset();
        areas->Reset();
        PlayerScope bravo(Player::Two);
        CHECK(!Dispatch(strike));
        CHECK(!Dispatch(denial));
        game::CAIVOManager::Get()->Reset();
        ai->Reset();
    }
    CHECK(!Dispatch(""));
    {
        // order 32: the host's ragdoll rest / carry pose (12 floats per part, 11 parts fit one turn's order)
        std::vector<scene::Mat4> pose(11);
        pose[3].m[3][0] = 2.5f;
        pose[3].m[0][1] = -1;
        auto rest = EncodeRagdollPose(7, 3, true, pose);
        CHECK(rest.size() == 16 + 48 * 11 && rest[0] == 32 && rest[1] == 1 && rest[4] == 7 && rest[8] == 3 &&
              rest[12] == 11);
        CHECK(EncodeRagdollPose(7, 3, false, std::vector<scene::Mat4>(13)).empty());
        CHECK(EncodeRagdollPose(7, 3, false, {}).empty());
        CHECK(!Dispatch(rest));  // no mission humans
        game::CHuman a, b;
        std::vector<game::CHuman*> humans{&a, &b};
        game::SetRagdollHumans(&humans);
        CHECK(!Dispatch(rest));  // human 7 out of range
        rest[4] = 1;
        CHECK(Dispatch(rest));
        for (size_t n = 0; n < rest.size(); ++n) CHECK(!Dispatch(rest.substr(0, n)));
        CHECK(!Dispatch(rest + std::string(48, '\0')));
        {
            PlayerScope bravo(Player::Two);
            CHECK(!Dispatch(rest));  // a guest never publishes
        }
        rest[1] = 2;
        CHECK(!Dispatch(rest));
        game::SetRagdollHumans(nullptr);
    }
    game::MCommandOrder move;
    move.pos = {1, 2, 3};
    move.formOrientSet = move.typeD = true;
    auto data = Encode(move);
    CHECK(data.size() == 40 && data[0] == 2 && data[20] && data[36]);
    CHECK(data.substr(8,4) == std::string("\0\0\x80\x3f",4));
    CHECK(Dispatch(data));
    for (size_t n = 0; n < data.size(); ++n) CHECK(!Dispatch(data.substr(0,n)));
    data[11] = char(0x7f);
    CHECK(!Dispatch(data)); // +infinity
    move.fast = false;
    CHECK(Encode(move).size() == 140 && Encode(move)[0] == 11);
    move.target.suppress = true;
    CHECK(Encode(move)[0] == 12 && Dispatch(Encode(move)));
    game::CAISoldier actor;
    actor.name = 123;
    move.special = true;
    move.interaction = &actor;
    CHECK(Encode(move).size() == 132 && Encode(move)[8] == 123 && !Dispatch(Encode(move)));
    game::MFireOrder fire;
    fire.busy = true;
    CHECK(Encode(fire).size() == 112 && Encode(fire)[0] == 3 && Encode(fire)[108]);
    fire.type = 1;
    CHECK(Encode(fire)[0] == 4);
    auto gps = Encode(SoldierOrder::GPSBegin, 123);
    CHECK(gps.size() == 8 && gps[0] == 29 && gps[4] == 123 && !Dispatch(gps));
    CHECK(Encode(SoldierOrder::GPSEnd, 123)[0] == 30);
    CHECK(Encode(SoldierOrder::Turn, 123, scene::Vec3{1,0,0}).size() == 20);
    CHECK(Encode(SoldierOrder::Recon, 123, scene::Vec3{1,0,0})[0] == 21);
    CHECK(Encode(SoldierOrder::Point, 123, fire.box).size() == 108);
    CHECK(Encode(SoldierOrder::Special, 123, fire.box)[0] == 28);
    game::CGrenadeCursor cursor;
    CHECK(Encode(actor,cursor,1).empty());
    game::CAITeam squad;
    squad.crc = 123;
    actor.team = &squad;
    cursor.count = 2;
    cursor.tossSlot = 7;
    auto item = Encode(actor,cursor,1);
    CHECK(item.size() == 64 && item[8] == 123 && item[56] == 2 && item[60] == 1);
    CHECK(!Dispatch(item));
    {
        PlayerScope scope(Player::Two);
        CHECK(!Dispatch(Encode(fire)));
        CHECK(!Dispatch(Encode(TeamOrder::Cover,3)));
        auto heading = Encode(2, {1,0,0});
        CHECK(heading.size() == 20 && heading[0] == 13 && Dispatch(heading));
        // the fallback command (14): Bravo (player two's team) accepted, Alpha refused, a bad length refused
        auto fallback = EncodeFallback(2, {0,0,-1});
        CHECK(fallback.size() == 20 && fallback[0] == 14 && Dispatch(fallback));
        CHECK(!Dispatch(EncodeFallback(1, {0,0,-1})));
        CHECK(!Dispatch(fallback.substr(0,16)));
    }
    // Jump into a host recording after two sync markers. The remaining
    // 640 ms count toward the next marker, including the exact 1000 ms boundary.
    {
        CReplayManager host, viewer;
        CRandomManager random;
        host.StartRecording(random, true);
        for (unsigned ms = 66; ms <= 2640; ms += 66) {
            CHECK(host.UpdateRecord(66, ms, random));
            CHECK(host.RecordInput({}, true, true));
        }
        host.Freeze();
        CHECK(viewer.StartPlayback(host.Save(2640), random));
        for (unsigned ms = 0; ms < 2640; ms += 66)
            CHECK(viewer.ReadFrame(ms, random) == CReplayManager::Result::Frame);
        CHECK(viewer.ReadFrame(2640, random) == CReplayManager::Result::End);
        CHECK(viewer.ContinueRecording());
        for (unsigned ms = 2640; ms <= 3020; ms += 20) {
            const auto start = viewer.Stream().Position();
            CHECK(viewer.UpdateRecord(20, ms + 20, random));
            // First live frame has the mode switch and explicit step.
            const unsigned header = ms == 2640 ? 15 : 4;
            CHECK(viewer.Stream().Position() == start + header + (ms > 3000 ? 48 : 0));
            CHECK(viewer.RecordInput({}, true, true));
        }
    }
    // Interleave a remote command with unchanged and changed pad frames.
    // A wrong team must fail at execution, never at receipt.
    for (bool wrongTeam : {false, true}) {
        CReplayManager writer, reader;
        CRandomManager random;
        writer.StartRecording(random, true);
        const CommandSet remote{UINT32_MAX, 3, 1, 123, Encode(wrongTeam ? 1 : 2, {1,0,0})};
        CHECK(CommandSet::decode(remote.encode()) == remote);
        CHECK(!CommandSet::decode(remote.encode() + "x"));
        size_t packetBit = 0;
        for (unsigned i = 0; i < 11; ++i) {
            if (i == 4) {
                packetBit = writer.Stream().Position();
                CHECK(writer.RecordRemote(remote));
                CHECK(writer.Stream().Position() == packetBit + 387);
                auto probe = writer.Stream();
                CHECK(probe.SeekBit(packetBit) && probe.ReadBits(3) == 7);
                CHECK(probe.Read32Bits() == 40 && probe.Read32Bits() == 40);
                for (unsigned char byte : remote.encode()) CHECK(probe.ReadBits(8) == byte);
            }
            CHECK(writer.UpdateRecord(66, (i + 1) * 66, random));
            CReplayManager::Input input;
            if (i == 5) input.axes[1] = 25;
            CHECK(writer.RecordInput(input, true, true));
        }
        writer.Freeze();
        const auto stream = writer.Save(726);
        CHECK(reader.StartPlayback(stream, random) && reader.Multiplayer() && reader.EndTime() == 726);
        BeginReplay();
        CHECK(!Active() && !Cooperative() && QueuedOrders() && CanCommand(1) && !CanCommand(2));
        Queue(Encode(1, {1,0,0}));
        for (unsigned i = 0; i < 11; ++i) {
            if (wrongTeam && i == 9) {
                CHECK(!AdvanceReplay(i * 66, reader));
                break;
            }
            CHECK(AdvanceReplay(i * 66, reader));
            CHECK(reader.ReadFrame(i * 66, random) == CReplayManager::Result::Frame);
            CHECK(reader.PlaybackInput().axes[1] == (i == 5 ? 25 : 0));
        }
        if (!wrongTeam) CHECK(reader.ReadFrame(726, random) == CReplayManager::Result::End);
        EndReplay();
        CHECK(!QueuedOrders() && CanCommand(1) && CanCommand(2));
        if (!wrongTeam) {
            CHECK(reader.ContinueRecording() && !reader.Multiplayer());
            CHECK(reader.UpdateRecord(20, 746, random) && reader.RecordInput({}, true, true));
            reader.Freeze();
            CReplayManager extended;
            CHECK(extended.StartPlayback(reader.Save(746), random) && extended.EndTime() == 746);
            BeginReplay();
            for (unsigned i = 0; i < 12; ++i) {
                CHECK(AdvanceReplay(i * 66, extended));
                CHECK(extended.NextFrameSolo() == (i == 11));
                CHECK(extended.ReadFrame(i * 66, random) == CReplayManager::Result::Frame);
                CHECK(extended.Multiplayer() == (i < 11));
            }
            EndReplay();
            CHECK(extended.Step() == 20 && extended.ReadFrame(746, random) == CReplayManager::Result::End);
        }
        for (size_t bit : {packetBit + 3, packetBit + 35, packetBit + 67}) {
            auto damaged = stream;
            damaged[bit / 8] ^= 0x80 >> (bit % 8);
            CHECK(reader.StartPlayback(damaged, random));
            CHECK(reader.Stream().SeekBit(packetBit));
            std::vector<CommandSet> group;
            CHECK(!reader.ReadRemote(group) && group.empty() && reader.Stream().Position() == packetBit);
        }
    }
    Configure(Mode::Split);
    CHECK(!Dispatch(Encode(TeamOrder::Cancel, 2)));
    {
        PlayerScope bravo(Player::Two);
        CHECK(Dispatch(Encode(2, {1,0,0})));
        CHECK(!Dispatch(Encode(1, {1,0,0})));
        int visits[2]{};
        ForEachView([&] { ++visits[Index()]; });
        CHECK(visits[0] == 1 && visits[1] == 1 && DefaultTeam() == 2);
    }
    for (auto player : {Player::One, Player::Two}) {
        Configure(Mode::Online, player);
        CHECK(CanCommand(1) != CanCommand(2));
        ContinueSolo();
        CHECK(ContinuingSolo() && current == player && !Split());
        CHECK(CanCommand(1) && CanCommand(2) && CanCommand(3));
        Finish();
        CHECK(!ContinuingSolo() && Index() == 0);
    }
}
