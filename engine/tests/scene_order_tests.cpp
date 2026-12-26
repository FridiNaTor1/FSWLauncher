// The order of a frame's scenes (render/scene_order.h): fewer interruptions, and the same pictures in every target.
#include <array>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "render/scene_order.h"

using namespace fsw::gpu;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x), ++failures; \
    } while (0)

namespace {
constexpr Handle MAIN = 1, DEPTH = 2, MIRROR = 3, MIRROR_DEPTH = 4, SMALL = 5, PAINT = 9;

struct Recorded {
    Frame frame;
    Tables tables;

    void Target(Handle colour, Handle depth = 0) {
        Command c;
        c.kind = Command::SetTarget;
        c.colour = colour, c.depth = depth;
        frame.commands.push_back(c);
    }
    void View(int x) {
        Command c;
        c.kind = Command::Viewport;
        c.rect.x = x;
        frame.commands.push_back(c);
    }
    void Clear(uint8_t mask) {
        Command c;
        c.kind = Command::Clear;
        c.mask = mask;
        frame.commands.push_back(c);
    }
    void Copy(Handle from, Handle to) {
        Command c;
        c.kind = Command::Copy;
        c.colour = from, c.depth = to;
        frame.commands.push_back(c);
    }
    // `depth`: writes it, too; else it only looks whether it is in front
    void Paint(Handle texture, int stage = 0, bool depth = true) {
        Command c;
        c.kind = Command::DrawIndexed;
        c.index = uint32_t(frame.draws.size());
        Draw d;
        d.state.depthWrite = depth;
        d.texture[size_t(stage)] = texture;
        frame.draws.push_back(d);
        frame.commands.push_back(c);
    }
    // `inSetup`: the texture is one of those that the draws of this kind have in common
    void PaintKept(Handle texture, bool inSetup, bool depth = true) {
        Command c;
        c.kind = Command::DrawKept;
        c.index = uint32_t(frame.kept.size()), c.count = 1;
        KeptDraw k;
        Setup s;
        s.state.depthWrite = depth;
        if (inSetup) s.texture[1] = texture;
        else k.texture = texture;
        k.setup = uint16_t(tables.setups.size());
        tables.setups.push_back(s);
        frame.kept.push_back(k);
        frame.commands.push_back(c);
    }
    std::vector<Span> Order() const {
        SceneOrder order;
        return order.Find(frame, tables);
    }
    std::vector<Span> AsRecorded() const { return {{0, uint32_t(frame.commands.size())}}; }
};

// What each target shows in the end, as the list of all that went into it; and how many scenes that took
struct Replayed {
    std::map<Handle, std::string> shown;
    int scenes = 0;
};
Replayed Replay(const Recorded& r, const std::vector<Span>& order) {
    Replayed out;
    Handle colour = 0, depth = 0, openColour = 0, openDepth = 0;
    int taken = 0, view = 0;
    for (const Span& s : order)
        for (uint32_t i = s.from; i < s.to; ++i, ++taken) {
            const Command& c = r.frame.commands[i];
            const auto draw = [&](const std::string& what, bool writes) {
                if (openColour != colour || (openDepth && depth && openDepth != depth)) ++out.scenes, openColour = colour, openDepth = 0;
                if (depth) openDepth = depth;
                if (colour) out.shown[colour] += what + (depth ? "by" + out.shown[depth] : "");
                if (depth && writes) out.shown[depth] += what;
            };
            const auto textures = [&](const std::array<Handle, kTextures>& list, Handle own) {
                std::string what = "(";
                for (Handle h : list) if (h) what += h == PAINT ? "paint" : out.shown[h];
                if (own) what += own == PAINT ? "paint" : out.shown[own];
                return what + ")" + std::to_string(i) + "at" + std::to_string(view);
            };
            switch (c.kind) {
            case Command::SetTarget: colour = c.colour, depth = c.depth, view = 0; break;
            case Command::Viewport: view = c.rect.x; break;
            case Command::Copy: ++out.scenes, openColour = 0, out.shown[c.depth] = "copy of " + out.shown[c.colour]; break;
            case Command::Clear: draw("clear" + std::to_string(i), c.mask & 6); break;
            case Command::DrawIndexed: draw(textures(r.frame.draws[c.index].texture, 0), r.frame.draws[c.index].state.depthWrite); break;
            case Command::DrawKept: {
                const Setup& s = r.tables.setups[r.frame.kept[c.index].setup];
                draw(textures(s.texture, r.frame.kept[c.index].texture), s.state.depthWrite);
                break;
            }
            default: break;
            }
        }
    CHECK(taken == int(r.frame.commands.size()));
    return out;
}

// The main picture, a mirror in the middle of it, then the water that shows it
Recorded World(Handle mirrorReads, Handle worldReads, Handle copied = 0) {
    Recorded r;
    r.Target(MAIN, DEPTH);
    r.Clear(7);
    r.Paint(PAINT);
    r.PaintKept(PAINT, true);
    if (worldReads) r.PaintKept(worldReads, false);
    if (copied) r.Copy(copied, SMALL);
    r.Target(MIRROR, MIRROR_DEPTH);
    r.Clear(7);
    r.Paint(PAINT);
    if (mirrorReads) r.PaintKept(mirrorReads, true);
    r.Target(MAIN, DEPTH);
    r.Paint(MIRROR, 3);
    r.Target(SMALL);
    r.Paint(MAIN);
    return r;
}
}  // namespace

static void Mirror() {
    const Recorded r = World(0, 0);
    const auto order = r.Order();
    CHECK((order == std::vector<Span>{{4, 7}, {0, 4}, {7, 11}}));
    const Replayed before = Replay(r, r.AsRecorded()), after = Replay(r, order);
    CHECK(before.shown == after.shown && before.scenes == 4 && after.scenes == 3);
}

static void Dependent() {
    // One looks at what the other one draws, at its colour or its depth, or both go into the same one: all stays as it was
    for (Handle h : {MAIN, DEPTH}) CHECK(World(h, 0).Order() == World(h, 0).AsRecorded());
    for (Handle h : {MIRROR, MIRROR_DEPTH}) CHECK(World(0, h).Order() == World(0, h).AsRecorded());
    // A copy of the picture so far has to wait for it; the mirror alone gains nothing then
    CHECK(World(0, 0, MAIN).Order() == World(0, 0, MAIN).AsRecorded());
    // One of something else goes first as well
    CHECK(Replay(World(0, 0, PAINT), World(0, 0, PAINT).Order()).scenes == 4);
    Recorded shared;
    shared.Target(MAIN, DEPTH), shared.Paint(PAINT), shared.Target(MIRROR, DEPTH), shared.Paint(PAINT), shared.Target(MAIN, DEPTH), shared.Paint(PAINT);
    CHECK(shared.Order() == shared.AsRecorded());
}

static void Small() {
    Recorded none;
    CHECK(none.Order().empty());
    // The same target set again, once without the depth buffer, is one scene already
    Recorded same;
    same.Target(MAIN, DEPTH), same.Clear(7), same.Target(MAIN), same.Paint(PAINT), same.Target(MAIN, DEPTH), same.Paint(PAINT);
    CHECK(same.Order() == same.AsRecorded());
    // A picture's first part that goes on where a copy interrupted it has no target of its own to begin with
    Recorded copied;
    copied.Target(MAIN, DEPTH), copied.Paint(PAINT), copied.Copy(PAINT, SMALL), copied.Paint(SMALL);
    CHECK((copied.Order() == std::vector<Span>{{2, 3}, {0, 2}, {3, 4}}));
    // A target that nothing is drawn into interrupts nothing
    Recorded empty;
    for (Handle h : {MAIN, MIRROR, SMALL, MIRROR, SMALL, MAIN}) {
        empty.Target(h, h == MAIN ? DEPTH : 0);
        if (h != SMALL) empty.Paint(PAINT);
    }
    CHECK((empty.Order() == std::vector<Span>{{2, 7}, {0, 2}, {7, 10}}));
    // A scene that is joined already waits as a whole
    Recorded twice;
    for (Handle h : {MAIN, MIRROR, MAIN, SMALL, MAIN}) twice.Target(h), twice.Paint(PAINT);
    CHECK((twice.Order() == std::vector<Span>{{2, 4}, {6, 8}, {0, 2}, {4, 6}, {8, 10}}));
    // Two small pictures that are made of each other in turns
    Recorded blur;
    for (Handle h : {MIRROR, SMALL, MIRROR, SMALL}) blur.Target(h), blur.Paint(h == SMALL ? MIRROR : SMALL);
    CHECK(blur.Order() == blur.AsRecorded());
}

// The end of a picture: something small is made of the depth of what is finished (heat), while what is drawn over it only
// looks at that depth
static void Finished() {
    for (int writes : {0, 1, 2, 3}) {
        Recorded r;
        r.Target(MAIN, DEPTH), r.Clear(7), r.Paint(PAINT);
        r.Target(SMALL), r.Paint(MAIN);
        r.Target(MAIN, DEPTH), r.Clear(writes == 1 ? 3 : 1), r.Paint(SMALL, 0, writes == 2), r.PaintKept(PAINT, true, writes == 3);
        r.Target(MIRROR), r.Paint(DEPTH);
        r.Target(MAIN, DEPTH), r.Paint(MIRROR, 0, false);
        const auto order = r.Order();
        CHECK((order == (writes ? r.AsRecorded() : std::vector<Span>{{0, 5}, {9, 11}, {5, 9}, {11, 13}})));
        CHECK(Replay(r, r.AsRecorded()).scenes == 5 && Replay(r, order).scenes == (writes ? 5 : 4));
        CHECK(Replay(r, r.AsRecorded()).shown == Replay(r, order).shown);
    }
}

// Any frame: every target shows the same in the end, in as many scenes or fewer
static void Random() {
    std::mt19937 random(12);
    const auto pick = [&](int n) { return int(random() % unsigned(n)); };
    constexpr Handle colours[] = {MAIN, MIRROR, SMALL, 7}, depths[] = {0, DEPTH, MIRROR_DEPTH, DEPTH};
    int better = 0;
    for (int n = 0; n < 20000; ++n) {
        Recorded r;
        const int pieces = 2 + pick(7);
        for (int p = 0; p < pieces; ++p) {
            const int t = pick(4);
            if (pick(6)) r.Target(colours[t], pick(5) ? depths[t] : 0);
            for (int d = pick(4); d-- > 0;) {
                const Handle texture = pick(5) ? PAINT : Handle(1 + pick(7));
                switch (pick(7)) {
                case 0: r.Clear(uint8_t(1 + pick(7))); break;
                case 6: r.View(1 + pick(9)); break;
                case 1: r.PaintKept(texture, true, pick(2)); break;
                case 2: r.PaintKept(texture, false, pick(2)); break;
                default: r.Paint(texture, pick(4), pick(2)); break;
                }
            }
            if (!pick(5)) {
                const Handle from = colours[pick(4)], to = colours[pick(4)];
                if (from != to) r.Copy(from, to);
            }
        }
        const auto order = r.Order();
        const Replayed before = Replay(r, r.AsRecorded()), after = Replay(r, order);
        CHECK(before.shown == after.shown);
        CHECK(after.scenes <= before.scenes);
        better += after.scenes < before.scenes;
        if (failures) return;
    }
    CHECK(better > 100);
}

int main() {
    Mirror();
    Dependent();
    Small();
    Finished();
    Random();
    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures != 0;
}
