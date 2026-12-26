// The Zero library: mathematics, containers, names, strings, messages, bit streams. No game data needed.
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <new>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include <SDL_main.h>

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/physics/Math.h"
#include "fswth/libraries/zero/ZeroBucket.h"
#include "fswth/libraries/zero/ZeroCircularBuffer.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/large_blocks.h"
#include "fswth/runtime/small_blocks.h"
#include "fswth/utility/CBitStream.h"

using namespace fswth;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static bool Near(const ZeroVector3 &a, const ZeroVector3 &b, float e = 1e-5f) {
    return Zero_abs(a.x - b.x) < e && Zero_abs(a.y - b.y) < e && Zero_abs(a.z - b.z) < e;
}

static bool Near(const ZeroMatrix &a, const ZeroMatrix &b, float e = 1e-5f) {
    for (int i = 0; i < 16; i++)
        if (Zero_abs(a.Element(i) - b.Element(i)) > e)
            return false;
    return true;
}

// MatrixMultiply may take several numbers at a time: bit for bit what comes of them one by one, whatever goes in
static void Products() {
    using Limits = std::numeric_limits<float>;
    static constexpr float KINDS[] = {0.0f, -0.0f, 1.0f, -1.0f, 0x1p-49f, -0x1p-50f, 0x1.fffffep-51f, 0x1p-75f, -Limits::min(),
            Limits::denorm_min(), 0x1p60f, -Limits::max(), Limits::infinity(), Limits::quiet_NaN()};
    std::mt19937 random(5);
    const auto pick = [&](unsigned n) { return static_cast<unsigned>(random()) % n; };
    const auto areSame = [](float x, float y) {
        return std::bit_cast<uint32_t>(x) == std::bit_cast<uint32_t>(y) || (std::isnan(x) && std::isnan(y));
    };
    int wrong = 0;
    for (int round = 0; round < 100000; round++) {
        const unsigned special = pick(3) * 4;  // so many of 16 numbers are of these kinds
        ZeroMatrix a, b, c;
        for (ZeroMatrix *m : {&a, &b})
            for (int i = 0; i < 16; i++)
                m->Element(i) = pick(16) < special ? KINDS[pick(std::size(KINDS))]
                                                   : std::ldexp(static_cast<float>(random()) - 0x1p31f, static_cast<int>(pick(20)) - 40);
        MatrixMultiply(c, a, b);
        ZeroMatrix first = a, second = b;
        MatrixMultiply(first, first, b);  // into one of the two
        MatrixMultiply(second, a, second);
        for (int i = 0; i < 4; i++) {
            const ZeroVector4 row = b.FullTransformVector(a[i]);
            for (int k = 0; k < 4; k++)
                wrong += !areSame(c[i][k], row[k]) || !areSame(first[i][k], row[k]) || !areSame(second[i][k], row[k]);
        }
    }
    CHECK(!wrong);
}

static void Mathematics() {
    const ZeroVector3 v(1.0f, -2.0f, 0.5f);
    const float yaw = 0.7f, pitch = -0.4f, roll = 1.1f;
    const ZeroMatrix m = YawPitchRollMatrix(yaw, pitch, roll, ZeroVector4(3.0f, 4.0f, 5.0f));

    // a matrix from the angles, from its quaternion and back to the angles
    CHECK(Near(ZeroMatrix(ZeroQuaternion(m), m.posit___), m));
    CHECK(Near(ZeroQuaternion(m).RotateVector(v), m.RotateVector(v)));
    CHECK(Near(ZeroQuaternion(m).UnrotateVector(m.RotateVector(v)), v));
    for (const ZeroMatrix &turn : {YawMatrix(3.0f), PitchMatrix(3.0f), RollMatrix(3.0f)})  // no positive trace
        CHECK(Near(ZeroMatrix(ZeroQuaternion(turn), turn.posit___), turn));
    CHECK(Near(YawMatrix(0.3f).CalcYawPitchRollAngles(), ZeroVector3(-0.3f, 0.0f, 0.0f)) ||
            Near(YawMatrix(0.3f).CalcYawPitchRollAngles(), ZeroVector3(0.3f, 0.0f, 0.0f)));

    CHECK(Near(m * m.GetInverse(), GetIdentityMatrix()));
    CHECK(Near(m.GetInverse().TransformVector(m.TransformVector(v)), v));
    CHECK(Near(m.UntransformVector(m.TransformVector(v)), v));
    CHECK(Near((m * m).TransformVector(v), m.TransformVector(m.TransformVector(v)), 1e-4f));
    ZeroMatrix scaled = m;
    scaled.Scale(2.0f, 3.0f, 4.0f);
    CHECK(Near(scaled.TransformVector(v), m.TransformVector(ZeroVector3(2.0f, -6.0f, 2.0f))));
    CHECK(Near(scaled * scaled.GetInverse(), GetIdentityMatrix()));
    CHECK(GetNullMatrix().GetInverse().IsIdentity());

    // axis and angle; multiplication of quaternions and matrices
    const ZeroQuaternion a(ZeroVector3(0.0f, 1.0f, 0.0f), 0.8f), b(ZeroVector3(1.0f, 0.0f, 0.0f), -0.5f);
    CHECK(Zero_abs(a.GetAngle() - 0.8f) < 1e-5f && Near(a.GetAxis(), ZeroVector3(0.0f, 1.0f, 0.0f)));
    CHECK(Zero_abs(a.GetRotY() - 0.8f) < 1e-5f);
    CHECK(Near((a * b).RotateVector(v), a.RotateVector(b.RotateVector(v))));
    ZeroQuaternion c = a;
    c *= b;
    CHECK(Near(c.RotateVector(v), (a * b).RotateVector(v)));
    CHECK(Near(Interpolate(a, b, 0.0f).RotateVector(v), a.RotateVector(v)));
    CHECK(Near(Interpolate(a, b.GetNegative(), 1.0f).RotateVector(v), b.RotateVector(v)));
    CHECK(Zero_abs(Interpolate(ZeroQuaternion(), a, 0.25f).GetRotY() - 0.2f) < 1e-5f);

    // the plane through three points
    const ZeroPlane plane(ZeroVector3(0.0f, 2.0f, 0.0f), ZeroVector3(0.0f, 2.0f, 1.0f), ZeroVector3(1.0f, 2.0f, 0.0f));
    CHECK(Zero_abs(plane.Evalue(ZeroVector3(7.0f, 5.0f, 9.0f)) - 3.0f) < 1e-5f);
    CHECK(Zero_abs(m.TransformPlane(plane).Evalue(m.TransformVector(ZeroVector3(7.0f, 5.0f, 9.0f))) - 3.0f) < 1e-5f);
    CHECK(Zero_abs(m.UntransformPlane(m.TransformPlane(plane)).w - plane.w) < 1e-5f);

    // directions; one along up still gives a matrix
    const ZeroMatrix d = DirectionMatrix(ZeroVector4(0.0f, 3.0f, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f), ZeroVector4());
    CHECK(Near(d.front___, ZeroVector3(0.0f, 1.0f, 0.0f)) && Zero_abs(d.up___.Dot(d.front___)) < 1e-5f);
    CHECK(Near(d * d.GetTranspose(), GetIdentityMatrix()) || d.posit___.w == 0.0f);

    // over the end of the circle, the short way
    CHECK(Zero_abs(Zero_abs(CircularInterpolation(3.0f, -3.0f, 6.2831855f, 0.5f)) - 3.1415927f) < 1e-3f);
    CHECK(Zero_abs(CircularInterpolation(1.0f, 2.0f, 6.2831855f, 0.25f) - 1.25f) < 1e-3f);

    ZeroMatrix symmetric = GetIdentityMatrix();
    symmetric[0][1] = symmetric[1][0] = 0.5f;
    symmetric[2][2] = 3.0f;
    ZeroVector4 values;
    symmetric.EigenVectors(values);
    CHECK(Zero_abs(values.x + values.y + values.z - 5.0f) < 1e-4f && Zero_abs(values.x * values.y - 0.75f) < 1e-4f);

    ZeroVector3 p(0.0f, 0.0f, 0.0f), q(2.0f, 0.0f, 0.0f);
    SatisfyStickConstraint(p, q, 1.0f);
    CHECK(Near(p, ZeroVector3(0.5f, 0.0f, 0.0f)) && Near(q, ZeroVector3(1.5f, 0.0f, 0.0f)));
}

static void Names() {
    CHECK(CalcCRC("123456789", 9) == 0xfc891918);
    CHECK(CRC("Menu.Main") == CRC("mENU.mAIN") && CRC("").GetCRC() == 0 && !CRC(nullptr).NotEmpty());
    static_assert(CRC("ZeroUnknown").NotEmpty());
    CRC joined("abc");
    joined.Append("DEF");
    CHECK(joined == CRC("abcdef"));
    CHECK(ZeroUnknown().IsTypeIDByName("zerounknown") && ZeroUnknown("x").GetNameCRC() == CRC("X"));

    ZeroID::SetGroupInitialValue(0x05000010);
    CHECK(ZeroID::Create(0x05000000) == ZeroID(0x05000011) && ZeroID::Create(0x05000000).GetGroup() == 0x05000000);
    const ZeroID named = ZeroID::CreateNamed("test.group", 0x05000000);
    CHECK(ZeroID::Find("test.group") == named && ZeroID::Find("test.other") == ZeroID(0));
}

static void Strings() {
    ZeroStrT<16> s("Hello");
    s.Append(' ').Append("World and more");
    CHECK(s == "Hello World and" && s.GetLength() == 15);
    CHECK(s.CompareWildcard("Hello*a?d") && !s.CompareWildcard("hello*") && s.CompareWildcardCaseInsensitive("hello*"));
    CHECK(s.BeginsWithCaseInsensitive("HELLO") && s.EndsWith("and") && !s.EndsWith("And") && s.Contains("World"));
    CHECK(s.ContainsCaseInsensitive("WORLD") && s > "Hello" && s < "Help");
    ZeroStrT<32> token, path("maps/fsw2/level.pak");
    CHECK(path.GetToken(token, '/') && token == "maps");
    CHECK(path.GetNextToken(token, '/', ZeroStrT<32>("maps/")) && token == "maps/fsw2");
    CHECK(path.GetAfterToken(path, '/') && path == "fsw2/level.pak" && path.CountToken('/') == 1);
    CHECK(path.StripSuffix('.', false) && path == "fsw2/level" && !path.StripSuffix('.', false));
    path.Set("  a b ").Trim(' ');
    CHECK(path == "a b" && path.ToUpper().Reverse() == "B A");
    path.Printf("%d%% %5.2f %-4s|%04x %S %ld", 7, 1.5, "ab", 0x1fu, u"wide", 9);
    CHECK(path == "7%  1.50 ab  |001f wide 9");
    CHECK(ZeroStrT<4>("123456") == "123" && ZeroStrT<8>().SetN("abcdef", 3) == "abc");

    ZeroWideStrT<16> w("abc");
    w.Printf(u"%s-%S-%03d", u"x", "y", 5);
    CHECK(w == u"x-y-005" && w.GetLength() == 7 && w.Append(u"0123456789").GetLength() == 15);
    CHECK(w.Set(u"\u00c4b") == u"\u00c4b" && ZeroStrT<8>(w.GetString()) == "\xc4" "b");
}

struct MTest {
    int value;
};
struct MOther {
    void *pointer;
    char name[40];
};

struct Receiver {
    explicit Receiver(ZeroID i) : id(i) {
        test.Init(*this);
        other.Init(*this);
    }
    ZeroID GetID() { return id; }
    ZeroMsgHandlerResult HandleMsg(MTest &msg) {
        sum = sum * 10 + msg.value;
        if (msg.value == 9)
            SendMsg(MTest{1}, id, ZeroID());
        return msg.value == 8 ? CAPTURED_MSGRES : PROCESSED_MSGRES;
    }
    ZeroMsgHandlerResult HandleMsg(MOther &msg, ZeroMsgInfo &info) {
        from = info._Sender;
        msg.name[0] = 'z';
        return PROCESSED_MSGRES;
    }
    ZeroID id, from;
    int sum = 0;
    ZeroMsgHandler<Receiver, MTest> test;
    ZeroMsgHandler<Receiver, MOther> other;
};

static void Messages() {
    ZeroMsgManager::CInitData init{100, 1024, 8, 100, 64};
    ZeroMsgManager &manager = MsgManager();
    std::vector<unsigned char> memory(manager.QueryMemSize(init) + 16);
    CHECK(manager.Init(init, memory.data(), static_cast<unsigned int>(memory.size())));
    {
        Receiver a(0x100), b(0x101);
        // queued: nothing happens before the update; what a handler sends comes in the same one
        SendMsg(MTest{9}, a.id, b.id);
        SendMsg(MTest{2}, a.id, b.id);
        CHECK(a.sum == 0);
        manager.Update(110);
        CHECK(a.sum == 921);
        // at once, with an answer in the message
        MOther question{nullptr, "a"};
        CHECK(DispatchMsg(question, a.id, b.id) == PROCESSED_MSGRES && question.name[0] == 'z' && a.from == b.id);
        CHECK(DispatchMsg(question, ZeroID(0x999), b.id) == NO_HANDLER_MSGRES);
        // later, in the order of the time
        for (unsigned int time : {200u, 150u, 300u}) {
            ZeroMsg<MTest> msg(MTest{static_cast<int>(time / 50)}, b.id, a.id);
            msg._Info._DelayedDeliveryTime = time;
            manager.SendDelayed(msg);
        }
        manager.Update(140);
        CHECK(b.sum == 0);
        manager.Update(250);
        CHECK(b.sum == 34);
        manager.Update(300);
        CHECK(b.sum == 346);
        // a group, until one captures the message
        ZeroMsgGroup group;
        manager.RegisterGroup(&group, ZeroID(0x200));
        group.Attach(a.id, false);
        group.Attach(b.id, true);
        a.sum = b.sum = 0;
        MTest seven{7}, eight{8};
        CHECK(DispatchMsg(seven, ZeroID(0x200), ZeroID()) == PROCESSED_MSGRES && a.sum == 7 && b.sum == 7);
        CHECK(DispatchMsg(eight, ZeroID(0x200), ZeroID()) == CAPTURED_MSGRES && a.sum == 7 && b.sum == 78);
        group.Detach(b.id);
        CHECK(DispatchMsg(eight, ZeroID(0x200), ZeroID()) == CAPTURED_MSGRES && a.sum == 78 && b.sum == 78);
        manager.UnregisterGroup(ZeroID(0x200));
        // far more than the queue holds at a time
        a.sum = 0;
        for (int round = 0; round < 50; round++) {
            for (int i = 0; i < 7; i++)
                SendMsg(MTest{0}, a.id, b.id);
            SendMsg(MTest{1}, a.id, b.id);
            manager.Update(300);
            CHECK(a.sum == 1);
            a.sum = 0;
        }
        // the end of a mission drops the messages, not the handlers
        SendMsg(MTest{1}, a.id, b.id);
        manager.Cleanup();
        manager.Update(300);
        CHECK(a.sum == 0);
        SendMsg(MTest{2}, a.id, b.id);
        manager.Update(300);
        CHECK(a.sum == 2);
    }
    MTest gone{1};
    CHECK(DispatchMsg(gone, ZeroID(0x100), ZeroID()) == NO_HANDLER_MSGRES);
    ZeroMsgManagerImp::Get()._HandlerMap.Cleanup();  // its memory ends here

    ZeroCircularBuffer queue(256);
    unsigned int size = 0, sent = 0, got = 0;
    for (int i = 0; i < 1000; i++) {
        unsigned int data[11] = {sent};  // 4 to 43 bytes of it
        while (queue.Push(data, 4 + sent % 40))
            data[0] = ++sent;
        for (int k = 0; k < 1 + i % 3; k++)
            if (void *item = queue.GetHeadItem(size)) {
                CHECK(*static_cast<unsigned int *>(item) == got && size == 4 + got % 40);
                got++;
                queue.Pop();
            }
    }
    CHECK(got > 1000);
}

static void Streams() {
    CBitStream s(256);
    s.WriteBits(5, 3);
    s.WriteBits(0x12345678, 32);
    s.WriteString("level");
    s.WriteVector3(ZeroVector3(1.0f, -2.0f, 3.5f));
    s.WriteI64(0x1122334455667788ull);
    s.WriteStreamCommand(SC_COMMAND);
    CHECK(static_cast<unsigned char *>(s.GetBuffer())[0] == (5 << 5 | 0x12 >> 3));
    s.SeekBit(0);
    char text[4];
    CHECK(s.ReadBits(3) == 5 && s.ReadI32() == 0x12345678);
    s.ReadString(text, 4);
    CHECK(!std::strcmp(text, "lev"));
    s.SeekBit(3 + 32 + 8 * 6);
    CHECK(s.ReadVector3() == ZeroVector3(1.0f, -2.0f, 3.5f) && s.ReadI64() == 0x1122334455667788ull);
    CHECK(s.PeekCommand() == SC_COMMAND && s.ReadStreamCommand() == SC_COMMAND);
    CHECK(s.AlignByte() && !(s.TellBit() & 7) && s.SeekBit(2048) && s.ReadBits(8) == 0 && !s.SeekBit(2049));
    CHECK(CBitStream::CalcBitSize(0) == 0 && CBitStream::CalcBitSize(8) == 4 && CBitStream::CalcBitSize(~0u) == 32);

    CRandomManager random, other;
    random.ResetSeeds(1234);
    random.Reset();
    random.GetAIRand().GetRand();
    const ZeroVector3 v = random.GetMissionRand().GetRandVec();
    CHECK(v.x >= -1.0f && v.x <= 1.0f && random != other);
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("fswth-zero-tests-" + std::to_string(std::rand()) +
            std::to_string(ZeroTime::GetCounter()));
    files::SetUserFolder(folder);
    {
        CBitFile file(512);
        CHECK(file.Create("U:\\Replays\\A.bin"));
        random.Write(&file);
    }
    {
        CBitFile file(512);
        CHECK(file.Open("u:\\replays\\a.BIN") && file.GetByteSize() == 32);
        other.Read(&file);
    }
    CHECK(random == other && random.HashState() == other.HashState());
    CHECK(!files::Exists("U:\\Replays\\..\\nothing") && !files::Write("D:\\x", {}));
    std::filesystem::remove_all(folder);

    ZeroTime time;
    time.Update(33);
    time.Update(500);
    time.Update(5000);
    CHECK(time.GetTimeMs() == 163 && time.GetStepMs() == 30 && time.GetStep() == 0.030000001f);
    time.Pause(true);
    time.Update(33);
    CHECK(time.GetTimeMs() == 163 && time.GetStepMs() == 0);
}

// The number of black nodes down to the leaves; -1 when a red-black rule is broken.
static int BlackHeight(const RedBlackNode *n) {
    if (!n)
        return 1;
    if ((n->left && n->left->parent != n) || (n->right && n->right->parent != n))
        return -1;
    if (n->color == RedBlackNode::RED && ((n->left && n->left->color == RedBlackNode::RED) ||
                (n->right && n->right->color == RedBlackNode::RED)))
        return -1;
    const int l = BlackHeight(n->left), r = BlackHeight(n->right);
    return l < 0 || l != r ? -1 : l + int(n->color == RedBlackNode::BLACK);
}

static void Trees() {
    ZeroTree<int, int> tree;
    std::vector<int> present(500);
    unsigned int seed = 1;
    for (int i = 0; i < 4000; i++) {
        seed = seed * 1103515245 + 12345;
        const int key = int(seed >> 16) % 500;
        if (present[key])
            tree.Remove(key);
        else
            CHECK(tree.Insert(key * 2, key) != nullptr);
        present[key] = !present[key];
        CHECK(BlackHeight(tree.GetRoot()) > 0);
    }
    unsigned int count = 0;
    int last = -1;
    for (auto *n = tree.Minimum(); n; n = n->Next(), count++) {
        CHECK(n->key > last && present[n->key] && n->info == n->key * 2);
        last = n->key;
    }
    unsigned int expected = 0;
    for (int p : present)
        expected += unsigned(p);
    CHECK(count == expected && tree.GetCount() == expected && tree.Maximum()->key == last);
    tree.RemoveAll();
    CHECK(!tree.GetRoot() && tree.GetCount() == 0);
}

// What was just written to a vector is there for an index that only the run knows (tools/check_indexing.py). The function that
// showed it: some direction that stands on d
template <class V>
static V Across(const V &d) {
    const int more = std::fabs(d.x) <= std::fabs(d.y) ? 1 : 0;
    int least = 1 - more, other = 2;
    if (std::fabs(d.z) < std::fabs(d[least]))
        std::swap(least, other);
    V n;
    n[more] = d[other];
    n[other] = -d[more];
    return n;
}

template <class V>
static void Index() {
    unsigned int seed = 1;
    const auto next = [&] {
        seed = seed * 1103515245 + 12345;
        return static_cast<float>(seed >> 16 & 0x7fff) * 0.001f;
    };
    int wrong = 0;
    for (int i = 0; i < 1000; i++) {
        const float a[3] = {next(), next(), next()}, b[3] = {next(), next(), next()};
        volatile float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}, n[3] = {0.0f, 0.0f, 0.0f};
        const int more = std::fabs(d[0]) <= std::fabs(d[1]) ? 1 : 0;
        int least = 1 - more, other = 2;
        if (std::fabs(d[2]) < std::fabs(d[least]))
            std::swap(least, other);
        n[more] = d[other];
        n[other] = -d[more];
        const V way = V(a[0], a[1], a[2]) - V(b[0], b[1], b[2]), across = Across(way);
        wrong += across.x != n[0] || across.y != n[1] || across.z != n[2];
        ZeroMatrix m;
        for (int k = 0; k < 16; k++)
            m.Element(k) = static_cast<float>(k);
        const int row = static_cast<int>(seed >> 16 & 3), column = static_cast<int>(seed >> 18 & 3);
        wrong += m[row][column] != static_cast<float>(row * 4 + column);
    }
    CHECK(wrong == 0);
}

// What is as far away as something else keeps its place beside it, whatever else enters or leaves the picture
static void Buckets() {
    std::mt19937 random(7);
    for (int round = 0; round < 200; round++) {
        struct Thing {
            uint32_t key;
            uint64_t order;
        };
        std::vector<Thing> things(3 + random() % 90);
        for (Thing &thing : things)
            thing = {static_cast<uint32_t>(random() % 6), random() % 3};
        ZeroBucket bucket;
        const auto sorted = [&](size_t without) {
            bucket.Clear(false);
            for (size_t i = 0; i < things.size(); i++)
                if (i != without)
                    bucket.Add(things[i].key, things[i].order)._nPrim = static_cast<short>(i);
            bucket.Sort();
            std::vector<short> order;
            for (short i = 0; i < bucket.GetCount(); i++)
                order.push_back(bucket[i]._nPrim);
            return order;
        };
        std::vector<short> all = sorted(things.size());
        CHECK(all.size() == things.size());
        for (size_t i = 1; i < all.size(); i++) {
            const Thing &a = things[static_cast<size_t>(all[i - 1])], &b = things[static_cast<size_t>(all[i])];
            CHECK(a.key < b.key || (a.key == b.key && (a.order < b.order || (a.order == b.order && all[i - 1] < all[i]))));
        }
        const size_t without = random() % things.size();
        std::erase(all, static_cast<short>(without));
        CHECK(sorted(without) == all);
        bucket.Clear(false);
    }
}

// Each block is as long as it was asked for and nobody else's, also when another thread gives it back
static void SmallBlocks() {
    struct Block {
        unsigned char *p;
        size_t size;
        unsigned char mark;
    };
    std::mutex lock;
    std::vector<Block> exchange;
    std::atomic<size_t> wrong = 0;
    std::atomic<uint32_t> taken = 0, asked = 0;
    const auto Return = [&](const Block &block, bool bSize) {
        for (size_t i = 0; i < block.size; i++)
            wrong += block.p[i] != block.mark;
        bSize ? small_blocks::Delete(block.p, block.size) : small_blocks::Delete(block.p);
    };
    const auto Run = [&](unsigned seed, bool bLists) {
        if (bLists)
            small_blocks::Open();
        std::mt19937 random(seed);
        std::vector<Block> own;
        for (int n = 0; n < 200000; n++) {
            if (own.empty() || (own.size() < 100 && random() % 2)) {
                const size_t size = random() % 8 ? random() % 200 : random() % 1200;
                const Block block = {static_cast<unsigned char *>(small_blocks::New(size)), size, static_cast<unsigned char>(random())};
                std::memset(block.p, block.mark, size);
                own.push_back(block);
                continue;
            }
            std::swap(own.back(), own[random() % own.size()]);
            if (random() % 16 == 0) {
                const std::lock_guard held(lock);
                if (exchange.size() < 64) {
                    exchange.push_back(own.back());
                    own.pop_back();
                } else {
                    std::swap(own.back(), exchange[random() % exchange.size()]);
                }
                continue;
            }
            Return(own.back(), random() % 2);
            own.pop_back();
        }
        for (const Block &block : own)
            Return(block, true);
        const std::lock_guard held(lock);
        for (const Block &block : std::exchange(exchange, {}))
            Return(block, false);
        const small_blocks::Count count = small_blocks::GetCount();
        taken += count.taken, asked += count.asked;
    };
    std::thread threads[] = {std::thread(Run, 1, true), std::thread(Run, 2, true), std::thread(Run, 3, false)};
    for (std::thread &thread : threads)
        thread.join();
    std::printf("small blocks: %u from a list, %u from malloc, %zu bytes wrong\n", taken.load(), asked.load(), wrong.load());
    CHECK(!wrong && taken > 3 * asked);
}

// Between two levels nothing stays in the lists
static void SmallBlocksGoBack() {
    small_blocks::Open();
    const auto TakesFromList = [] {
        const uint32_t taken = small_blocks::GetCount().taken;
        small_blocks::Delete(small_blocks::New(100));
        return small_blocks::GetCount().taken == taken + 1;
    };
    TakesFromList();
    CHECK(TakesFromList());
    small_blocks::GiveBack();
    CHECK(!TakesFromList() && TakesFromList());
}

// A level's large pieces: from the system and back to it only while one loads
static void LargeBlocks() {
    using namespace large_blocks;
    CHECK(!New(LEAST) && !Delete(nullptr) && !GetUse().blocks);
    void *const small = New(100, true);  // the heap has nothing left
    CHECK(small && GetUse().now == PAGE && GetUse().blocks == 1);
    {
        const Level level;
        CHECK(!New(LEAST - 1));
        std::mt19937 random(3);
        std::map<void *, std::pair<size_t, int>> pieces;
        size_t now = PAGE, most = PAGE;
        for (int n = 0; n < 400; n++) {
            if (pieces.size() < 20 && random() % 3) {
                const size_t size = LEAST + random() % LEAST;
                void *const p = New(size);
                CHECK(p && reinterpret_cast<uintptr_t>(p) % PAGE == 0);
                std::memset(p, n & 0xff, size);
                pieces[p] = {size, n & 0xff};
                now += (size + PAGE - 1) / PAGE * PAGE;
                most = std::max(most, now);
            } else if (!pieces.empty()) {
                const auto piece = std::next(pieces.begin(), static_cast<std::ptrdiff_t>(random() % pieces.size()));
                const auto [size, mark] = piece->second;
                const auto *bytes = static_cast<const unsigned char *>(piece->first);
                CHECK(std::all_of(bytes, bytes + size, [&](unsigned char byte) { return byte == mark; }));
                CHECK(Delete(piece->first));
                pieces.erase(piece);
                now -= (size + PAGE - 1) / PAGE * PAGE;
            }
            CHECK(GetUse().now == now && GetUse().most == most && GetUse().blocks == pieces.size() + 1);
        }
        for (const auto &[p, piece] : pieces)
            CHECK(Delete(p));
        CHECK(GetUse().now == PAGE);
        // Of the heap, and at the beginning of a page as well
        void *const heap = ::operator new(LEAST, std::align_val_t{PAGE});
        CHECK(!Delete(heap));
        ::operator delete(heap, std::align_val_t{PAGE});
        // There are only so many
        std::vector<void *> all;
        while (void *p = New(LEAST))
            all.push_back(p);
        CHECK(all.size() == 255);
        for (void *p : all)
            CHECK(Delete(p));
    }
    void *late = nullptr;
    {
        const Level level;
        late = New(LEAST);
    }
    // In play a piece only waits for the next level
    CHECK(Delete(small) && Delete(late) && GetUse().blocks == 2 && !New(LEAST));
    BeginLevel();
    CHECK(!GetUse().blocks && !GetUse().now && !GetUse().most);
    EndLevel();
}

int main(int, char **) {
    SmallBlocks();
    SmallBlocksGoBack();
    LargeBlocks();
    Buckets();
    Index<hkVector4>();
    Index<ZeroVector3>();
    Trees();
    Mathematics();
    Products();
    Names();
    Strings();
    Messages();
    Streams();
    std::printf("zero_tests: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
