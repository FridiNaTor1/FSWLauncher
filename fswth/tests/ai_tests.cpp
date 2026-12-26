// The AI without the game around it: made-up maps, and with --data every level of the build. These check the port against the
// map itself; recordings of the original are compared by --trace (tools/th/REFERENCE: path queries of a mission).
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <new>
#include <random>

#include "ai_level.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/runtime/own_work.h"
#include "fswth/tests/installed.h"

using namespace fswth;
using namespace fswth::test;
namespace fs = std::filesystem;

namespace {
int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); ++failures; } } while (false)

typedef CAIAStar<unsigned short> AStar;
typedef import::CellMap Map;

// A closed rectangle whose edge `link` leads to another cell
Map::Cell Room(const char *name, uint16_t flags, float x0, float z0, float x1, float z1, int west, int north, int east, int south) {
    Map::Cell c;
    c.name = name, c.flags = flags, c.plane = 0.0f;
    const auto edge = [&](int cell, float ax, float az, float bx, float bz) {
        Map::Edge e;
        e.cell = cell, e.flags = 0, e.parameter = 0.0f;
        e.a = {ax, az}, e.b = {bx, bz};
        c.edges.push_back(e);
    };
    edge(west, x0, z1, x0, z0);
    edge(north, x0, z0, x1, z0);
    edge(east, x1, z0, x1, z1);
    edge(south, x1, z1, x0, z1);
    return c;
}

AStar::TSearchResult Find(ZeroVector3 from, ZeroVector3 to, CAIPath &path, bool shorting = true) {
    return CAIPathfinder::Get().Pathfind(&from, &to, &path, nullptr, shorting, true, nullptr, nullptr, nullptr, 0.0f,
            GRAPH_PEOPLE, true, nullptr);
}

// The rules' answers and what they keep are the same whether the machine's own player had questions between them or not.
// On Corner()'s map.
void OwnWork() {
    uint32_t answers[2] = {}, kept[2] = {};
    for (int bOwn = 0; bOwn < 2; bOwn++) {
        std::mt19937 random(7), other(8);
        const auto place = [](std::mt19937 &numbers) {
            const float across = static_cast<float>(numbers() % 40) * 0.25f, along = static_cast<float>(numbers() % 80) * 0.25f - 10.0f;
            return along < 0.0f ? ZeroVector3(along, 0, across - 10.0f) : ZeroVector3(across, 0, along);
        };
        CRulesCache::FlushAll();
        ShortRangeCleanCache();
        for (int i = 0; i < 400; i++) {
            const ZeroVector3 a = place(random), b = place(random);
            answers[bOwn] = answers[bOwn] * 31 + CRulesManager::Get().WithinShortRange(a, b);
            CCoverZone *pZone = nullptr;
            answers[bOwn] = answers[bOwn] * 31 + CRulesManager::Get().GetCoverageByPos(a, b, nullptr, &pZone, false, false);
            if (!bOwn)
                continue;
            const own_work::Scope own("a player's questions");
            const ZeroVector3 c = place(other), d = place(other);
            CRulesManager::Get().WithinShortRange(c, d);
            CRulesManager::Get().GetCoverageByPos(c, d, nullptr, &pZone, false, i % 2 != 0);
        }
        kept[bOwn] = ShortRangeHashState() * 31 + CRulesCache::Get().HashState();
    }
    CHECK(answers[0] == answers[1]);
    CHECK(kept[0] == kept[1]);
}

void Corner() {
    // Three yards around a corner: 0 west, 1 in the corner, 2 south of it
    Map map;
    map.cells = {Room("west", 0, -10, -10, 0, 0, -1, -1, 1, -1), Room("corner", 0, 0, -10, 10, 0, 0, -1, -1, 2),
            Room("south", 0, 0, 0, 10, 10, -1, 1, -1, -1)};
    AILevel level;
    CAITuning::Get().FORMATION_LINEFORMATIONSPACING = 0.8f;
    CAIResourceManager::Get().Setup();
    CAICellmap::Get().Create(map);
    CAICellmap &cells = CAICellmap::Get();
    cells.Setup();
    CHECK(cells.GetCellList()->GetCount() == 3);
    const ZeroVector3 west(-8, 0, -2), south(2, 0, 8), corner(5, 0, -5), outside(-5, 0, 5);
    CAICell *a = cells.GetCell(west, nullptr, 2.0f), *b = cells.GetCell(south, nullptr, 2.0f);
    CHECK(a && a->GetName() == CRC("west") && b && b->GetName() == CRC("south"));
    CHECK(!cells.GetCell(outside, nullptr, 2.0f) && !cells.GetCell(ZeroVector3(-8, 5, -2), nullptr, 2.0f));
    CHECK(cells.LineCellCollides(a, &west, &south, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, false));
    CHECK(!cells.LineCellCollides(a, &west, &corner, nullptr, nullptr, nullptr, false, nullptr, nullptr, nullptr, false));
    CAIPath path;
    CHECK(Find(west, corner, path) == AStar::SEARCH_TRIVIAL && path._Path.GetCount() == 2);
    CHECK(Find(west, south, path) == AStar::SEARCH_SUCCESS && path._Path.GetCount() >= 3);
    CHECK(Find(west, outside, path) == AStar::SEARCH_FAILURE);
    CRulesManager::Get().BuildCoverZones();
    OwnWork();
}

// A man at the place in memory of one who is gone: nothing that was kept of the dead man may be his. Whether a new man gets such
// a place is up to the machine, and one gone the other way ended sessions over the network.
void SamePlace() {
    CRulesCache::FlushAll();
    CRulesCache &cache = CRulesCache::Get();
    alignas(CAISoldier) static std::byte s_Place[sizeof(CAISoldier)];
    const ZeroVector3 point(1, 0, 2), threat(5, 0, 7);
    CCoverZone *pZone = nullptr;
    TCoverage coverage = COVERAGE_UNKNOWN;
    CAISoldier *pMan = new (s_Place) CAISoldier;
    const ZeroID first = pMan->GetID();
    cache.CacheCoverCalculation(point, threat, pMan, nullptr, COVERAGE_FULL);
    cache.CacheCoverCalculation(point, threat, nullptr, nullptr, COVERAGE_PRONE);
    CHECK(cache.CoverCacheQuery(point, threat, pMan, &pZone, coverage, false) && coverage == COVERAGE_FULL);
    pMan->~CAISoldier();
    CHECK(std::count_if(std::begin(cache._CoverCache), std::end(cache._CoverCache), [](const auto &entry) { return entry._bValid; }) == 1);
    pMan = new (s_Place) CAISoldier;
    CHECK(pMan->GetID() != first);
    CHECK(!cache.CoverCacheQuery(point, threat, pMan, &pZone, coverage, false));
    CHECK(cache.CoverCacheQuery(point, threat, nullptr, &pZone, coverage, false) && coverage == COVERAGE_PRONE);
    pMan->~CAISoldier();
    CRulesCache::FlushAll();
}

// Points and the path between them, the same for every run and platform
struct Query {
    ZeroVector3 from, to;
    AStar::TSearchResult result;
    std::vector<ZeroVector3> path;
};
uint32_t Hash(const std::vector<Query> &queries) {
    uint32_t hash = 0;
    const auto add = [&](uint32_t v) { hash = CalcCRC(&v, 4, hash); };
    for (const auto &q : queries) {
        add(uint32_t(q.result));
        for (const auto &p : q.path)
            add(FloatBits(p.x)), add(FloatBits(p.y)), add(FloatBits(p.z));
    }
    return hash;
}

std::vector<Query> Queries(int count) {
    std::vector<CAICell *> cells;
    for (auto it = CAICellmap::Get().GetCellList()->GetHead(); it; it++)
        cells.push_back(*it);
    std::mt19937 random(5);
    std::vector<Query> out;
    for (int i = 0; i < count; i++) {
        Query q;
        q.from = cells[random() % cells.size()]->GetPos();
        q.to = cells[random() % cells.size()]->GetPos();
        CAIPath path;
        q.result = Find(q.from, q.to, path);
        for (auto it = path._Path.GetHead(); it; it++)
            q.path.push_back((*it)._Point);
        out.push_back(q);
    }
    return out;
}

bool ReadPak(const fs::path &file, std::vector<uint8_t> &bytes, import::WldPak &pak, std::string &error) {
    bytes = test::ReadInstalledFile(file);
    return pak.load(bytes, &error);
}

void LevelMap(const fs::path &file) {
    const std::string name = file.stem().string();
    std::vector<uint8_t> bytes;
    import::WldPak pak;
    std::string error;
    if (!ReadPak(file, bytes, pak, error)) {
        std::fprintf(stderr, "%s: %s\n", name.c_str(), error.c_str());
        ++failures;
        return;
    }
    if (pak.shell())
        return;
    uint32_t hashes[2] = {};
    for (uint32_t &hash : hashes) {
        AILevel level;
        const auto start = std::chrono::steady_clock::now();
        if (!level.Load(pak, name, error)) {
            std::fprintf(stderr, "%s: %s\n", name.c_str(), error.c_str());
            ++failures;
            return;
        }
        const auto loaded = std::chrono::steady_clock::now();
        const auto queries = Queries(500);
        const auto done = std::chrono::steady_clock::now();
        hash = Hash(queries);
        if (&hash != hashes)
            continue;
        CAICellmap &cells = CAICellmap::Get();
        size_t failed = 0, trivial = 0, points = 0, blocked = 0;
        for (const auto &q : queries) {
            failed += q.result == AStar::SEARCH_FAILURE;
            trivial += q.result == AStar::SEARCH_TRIVIAL;
            points += q.path.size();
            for (size_t i = 0; i + 1 < q.path.size(); i++) {
                CAICell *cell = cells.GetCell(q.path[i], nullptr, 2.0f);
                blocked += !cell || cells.LineCellCollides(cell, &q.path[i], &q.path[i + 1], nullptr, nullptr, nullptr,
                                            false, nullptr, nullptr, nullptr, false);
            }
        }
        const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
        std::printf("%s: %d cells, %d footprints, %d + %d path nodes, %d road pieces, set up in %.0f ms; 500 paths in %.0f ms: %zu "
                    "straight, %zu none, %zu points, %zu blocked steps, hash %08x\n",
                name.c_str(), cells.GetCellList()->GetCount(), level.props, cells._pPeopleNodeGraph->_NodeList.GetCount(),
                cells._pVehicleNodeGraph->_NodeList.GetCount(),
                cells._pVehicleNodeGraph->_PathGraph._SegmentList.GetCount(), ms(loaded - start), ms(done - loaded),
                trivial, failed, points, blocked, hash);
    }
    CHECK(hashes[0] == hashes[1]);
}
// Looks for the paths the original looked for (tools/th/aimap.py --paths) in the maps it had at that moment.
bool SamePaths(const char *file) {
    std::ifstream in(file);
    std::vector<std::string> map;
    int queries = 0, same = 0, results = 0, maps = 0;
    AILevel level;
    const auto real = [](const std::string &w) { return std::bit_cast<float>(uint32_t(std::stoul(w, nullptr, 16))); };
    bool fresh = false, given = false;
    for (std::string line; std::getline(in, line);) {
        if (!line.starts_with("path ")) {
            if (given)
                map.clear();
            given = false, fresh = true;
            map.push_back(line);
            continue;
        }
        if (fresh)
            Restore(map), maps++;
        fresh = false, given = true;
        std::istringstream words(line);
        std::vector<std::string> w;
        for (std::string s; words >> s;)
            w.push_back(s);
        ZeroVector3 from(real(w[1]), real(w[2]), real(w[3])), to(real(w[4]), real(w[5]), real(w[6]));
        CAIPath path;
        const auto result = CAIPathfinder::Get().Pathfind(&from, &to, &path, nullptr, w[8] == "1", w[10] == "1", nullptr,
                nullptr, nullptr, real(w[12]), TGraphType(w[14] == "GRAPH_VEHICLES" || w[14] == "1"), w[16] == "1", nullptr);
        std::string ours = "points " + std::to_string(path._Path.GetCount());
        int index = 0;
        for (auto it = path._Path.GetHead(); it; it++, index++) {
            if (index >= 5 && index < path._Path.GetCount() - 5)  // the trace has five points from each end
                continue;
            char text[64];
            std::snprintf(text, sizeof(text), " %08x %08x %08x %d", FloatBits((*it)._Point.x), FloatBits((*it)._Point.y),
                    FloatBits((*it)._Point.z), int((*it)._Flags));
            ours += text;
        }
        const char *names[] = {"SEARCH_FAILURE", "SEARCH_SUCCESS", "SEARCH_TRIVIAL"};
        queries++;
        const std::string theirs = line.substr(line.find("points "));
        const std::string number = std::to_string(int(result));
        results += w[22] == number || w[22] == names[int(result) % 3];
        if (ours == theirs)
            same++;
        else if (queries - same < 6)
            std::printf("%s\n  %d %s\n", line.c_str(), int(result), ours.c_str());
    }
    std::printf("%s: %d paths in %d maps: %d with the same result, %d the same to the bit\n", file, queries, maps, results, same);
    return queries == same;
}
// The same questions as the original was asked (tools/th/aimap.py --ask)
bool SameAnswers(const char *file) {
    std::ifstream in(file);
    std::vector<std::string> map;
    std::map<std::string, std::pair<int, int>> counts;  // asked, the same
    AILevel level;
    CAICellmap &cells = CAICellmap::Get();
    const auto edgeName = [&](CAICellEdge *edge) {
        if (!edge)
            return std::string("-");
        CAICell *cell = edge->_pParentCell;
        int index = 0;
        for (auto it = cells._DynamicCellList.GetHead(); it && *it != cell; it++)
            index++;
        return (cell->IsDynamic() ? "d" + std::to_string(index) : std::to_string(cell - cells._pCells)) + "." +
               std::to_string(edge->_Index);
    };
    const auto zoneName = [](CCoverZone *zone) {
        int index = 0;
        for (auto it = CRulesManager::Get()._CoverZones.GetHead(); it; it++, index++)
            if (*it == zone)
                return std::to_string(index);
        return std::string("-");
    };
    for (std::string line; std::getline(in, line);) {
        if (!line.starts_with("ask ")) {
            map.push_back(line);
            continue;
        }
        if (!map.empty())
            Restore(map), map.clear();
        std::istringstream words(line);
        std::vector<std::string> w;
        for (std::string s; words >> s && s != ":";)
            w.push_back(s);
        size_t at = 2;
        const auto real = [&] { return std::bit_cast<float>(uint32_t(std::stoul(w[at++], nullptr, 16))); };
        const auto vector = [&] {
            const float x = real(), y = real(), z = real();
            return ZeroVector3(x, y, z);
        };
        const auto cellArgument = [&]() -> CAICell * {
            const std::string &name = w[at++];
            if (name[0] != 'd')
                return &cells._pCells[std::stoul(name)];
            auto it = cells._DynamicCellList.GetHead();
            for (unsigned long i = std::stoul(name.substr(1)); i; i--)
                it++;
            return *it;
        };
        std::string ours;
        const auto put = [&](const std::string &s) { ours += " " + s; };
        const auto putReal = [&](float v) {
            char text[16];
            std::snprintf(text, sizeof(text), "%08x", FloatBits(v));
            put(text);
        };
        const auto putVector = [&](const ZeroVector3 &v) { putReal(v.x), putReal(v.y), putReal(v.z); };
        ZeroVector3 a = vector();
        if (w[1] == "GetCell") {
            CAICell *cell = cells.GetCell(a, nullptr, 2.0f);
            put(cell ? edgeName(cell->_EdgeArray[0]).substr(0, edgeName(cell->_EdgeArray[0]).find('.')) : "-");
        } else if (w[1] == "LineCellCollides") {
            const ZeroVector3 b = vector();
            CAICell *cell = cellArgument();
            const bool portals = w[at++] == "1", still = w[at++] == "1";
            ZeroVector3 ip, normal;
            CAICellEdge *edge = nullptr;
            const bool hit = cells.LineCellCollides(cell, &a, &b, &ip, &normal, &edge, portals, nullptr, nullptr, nullptr, still);
            put(hit ? "1" : "0");
            if (hit)
                putVector(ip), putVector(normal), put(edgeName(edge));
        } else if (w[1] == "FatLineCellCollides") {
            ZeroVector3 b = vector();
            CAICell *cell = cellArgument();
            put(cells.FatLineCellCollides(cell, &a, &b, real(), nullptr, nullptr) ? "1" : "0");
        } else if (w[1] == "GetEdgeDataNearPoint") {
            CAICell *cell = cellArgument();
            float toVert = 0.0f, toEdge = 0.0f;
            ZeroVector3 *vert = nullptr, onEdge;
            CAICellEdge *connected = nullptr, *edge = nullptr;
            CAICellmap::TPosCode code = CAICellmap::POS_WALL;
            bool high = false;
            const bool found = cells.GetEdgeDataNearPoint(a, nullptr, cell, &toVert, &vert, &connected, &toEdge, &edge, &code,
                    &high, &onEdge);
            put(found ? "1" : "0");
            if (found) {
                putReal(toVert);
                if (vert)
                    putVector(*vert);
                else
                    put("- - -");
                put(edgeName(connected)), putReal(toEdge), put(edgeName(edge)), put(std::to_string(int(code)));
                put(high ? "1" : "0"), putVector(onEdge);
            }
        } else if (w[1] == "FreeCircleFromClosedEdges") {
            const float radius = real();
            CAICell *cell = cellArgument();
            ZeroVector3 moved;
            const bool move = cells.FreeCircleFromClosedEdges(a, radius, moved, cell, nullptr, w[at++] == "1", nullptr, false);
            put(move ? "1" : "0");
            if (move)
                putVector(moved);
        } else if (w[1] == "WithinShortRange") {
            put(CRulesManager::Get().WithinShortRange(a, vector()) ? "1" : "0");
        } else if (w[1] == "GetCoverZoneFromPoint") {
            float distance = 0.0f;
            CAICellEdge *edge = nullptr;
            CCoverZone *zone = CRulesManager::Get().GetCoverZoneFromPoint(a, &distance, &edge);
            put(zoneName(zone));
            if (zone)
                putReal(distance), put(edgeName(edge));
        } else if (w[1] == "GetCoverageByPos") {
            CCoverZone *zone = nullptr;
            put(std::to_string(int(CRulesManager::Get().GetCoverageByPos(a, vector(), nullptr, &zone, false, true))));
            put(zoneName(zone));
        } else if (w[1] == "Pathfind") {
            ZeroVector3 b = vector();
            const bool shorting = w[at++] == "1", cross = w[at++] == "1";
            const float width = real();
            const auto graph = TGraphType(std::stoi(w[at++]));
            CAIPath path;
            const auto result = CAIPathfinder::Get().Pathfind(&a, &b, &path, nullptr, shorting, cross, nullptr, nullptr, nullptr,
                    width, graph, w[at++] == "1", nullptr);
            put(std::to_string(int(result))), put(std::to_string(path._Path.GetCount()));
            for (auto it = path._Path.GetHead(); it; it++)
                putVector((*it)._Point), put(std::to_string((*it)._Flags));
        } else if (w[1] == "AdjustPathForObstacles") {
            ZeroVector3 b = vector();
            CAIPath path;
            CAIPathfinder::Get().Pathfind(&a, &b, &path, nullptr, true, true, nullptr, nullptr, nullptr, 0.0f, GRAPH_PEOPLE,
                    true, nullptr);
            ZeroList<CAIObstacle> obstacles;
            for (int left = std::stoi(w[at++]); left; left--) {
                const auto type = CAIObstacle::TType(std::stoi(w[at++]));
                ZeroVector3 pos = vector(), dir = vector();
                obstacles.Append(CAIObstacle(type, pos, real(), dir, nullptr));
            }
            CAIPathfinder::Get().AdjustPathForObstacles(path, obstacles);
            std::string used;
            for (auto it = obstacles.GetHead(); it; it++)
                used += (*it)._bUsedUp ? "1" : "0";
            put(used), put(std::to_string(path._Path.GetCount()));
            for (auto it = path._Path.GetHead(); it; it++)
                putVector((*it)._Point), put(std::to_string((*it)._Flags));
        }
        auto &[asked, same] = counts[w[1]];
        asked++;
        std::string theirs = line.substr(line.find(" :") + 2);
        while (theirs.ends_with(' '))
            theirs.pop_back();
        if (ours == theirs)
            same++;
        else if (asked - same <= 3)
            std::printf("%s\n  ours%s\n", line.c_str(), ours.c_str());
    }
    bool all = true;
    for (const auto &[name, count] : counts) {
        std::printf("%s: %d of %d answers the same to the bit\n", name.c_str(), count.second, count.first);
        all &= count.first == count.second;
    }
    return all;
}
}  // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::string(argv[1]) == "--data") {
        const char *root = std::getenv("FSW_TEST_TH_INSTALL");
        if (!root)
            return 77;
        std::vector<fs::path> files;
        for (const auto &path : test::InstalledLevels(root))
            if (argc < 3 || path.stem() == argv[2])
                files.push_back(path);
        for (const auto &file : files)
            LevelMap(file);
    } else if (argc == 4 && std::string(argv[1]) == "--dump") {  // LEVEL.pak OUT.txt
        std::vector<uint8_t> bytes;
        import::WldPak pak;
        std::string error;
        AILevel level;
        if (!ReadPak(argv[2], bytes, pak, error) || !level.Load(pak, fs::path(argv[2]).stem().string(), error) ||
                !Dump(argv[3])) {
            std::fprintf(stderr, "%s: %s\n", argv[2], error.c_str());
            return 1;
        }
    } else if (argc == 3 && std::string(argv[1]) == "--paths") {
        CHECK(SamePaths(argv[2]));
    } else if (argc == 3 && std::string(argv[1]) == "--ask") {
        CHECK(SameAnswers(argv[2]));
    } else {
        SamePlace();
        Corner();
    }
    std::printf("ai_tests: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
