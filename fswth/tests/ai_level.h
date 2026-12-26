#pragma once
// The AI's map of a level without the game around it: cells, the footprints of the placed props, the roads.
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/cellmap/CAIDynamicCellPrototype.h"
#include "fswth/ai/path/CAILocalNodeGraph.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/import/level.h"
#include "fswth/import/leveldata.h"
#include "fswth/import/wld.h"
#include "fswth/import/world.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"

namespace fswth::test {

struct AILevel {
    std::vector<CAIDynamicCellPrototype> prototypes;
    std::vector<std::vector<CAIDynamicCellPrototype::CEdge>> prototypeEdges;
    MemFileSystem files;
    int props = 0;

    static ZeroMatrix ToMatrix(const import::Matrix &m) {
        ZeroMatrix out;
        static_assert(sizeof(m) == 16 * sizeof(float));
        float v[16];
        std::memcpy(v, &m, sizeof(v));
        for (int i = 0; i < 16; i++)
            out.Element(i) = v[i];
        return out;
    }

    void Place(int prototype, const ZeroMatrix &matrix, uint32_t name, bool weak = false, float shift = 0.0f) {
        if (prototype < 0 || prototype >= int(prototypes.size()))
            return;
        CAIDynamicCell *cell = CAICellmap::Get().CreateDynamicCell(&prototypes[size_t(prototype)], matrix, CRC(int(name)), shift);
        if (!cell)
            return;
        props++;
        if (weak)
            cell->MakeWeak();
    }


    // In the order of the game: the world file, the static props of the pak, then the set-up
    bool Load(const import::WldPak &pak, const std::string &name, std::string &error) {
        const auto *cells = pak.findFile("level.cell"), *worldFile = pak.findFile(name);
        import::World world;
        import::DynamicCells dynamic;
        import::ObjectTree tree;
        std::vector<import::StaticProp> statics;
        if (!cells || !worldFile || !world.read(worldFile->data, &error) ||
                !dynamic.read(pak, &error) || !tree.read(pak, &error) || !ReadStaticProps(pak, statics, &error))
            return false;
        for (const auto &cell : dynamic.cells) {
            auto &edges = prototypeEdges.emplace_back();
            for (const auto &source : cell.edges) {
                CAIDynamicCellPrototype::CEdge edge;
                static_assert(sizeof(edge) == sizeof(source));
                std::memcpy(static_cast<void *>(&edge), &source, sizeof(edge));
                edges.push_back(edge);
            }
        }
        prototypes.resize(dynamic.cells.size());
        for (size_t i = 0; i < prototypes.size(); i++) {
            prototypes[i]._crcName = CRC(int(dynamic.cells[i].nameCrc));
            prototypes[i]._nEdges = int(prototypeEdges[i].size());
            prototypes[i]._pEdges = prototypeEdges[i].data();
        }
        CAIDynamicCellPrototype::Setup(prototypes.data(), int(prototypes.size()));
        for (const auto *list : {&pak.tempFiles(), &pak.memFiles()})
            for (const auto &file : *list)
                files._Entries.push_back({CRC(int(file.crc)), int(file.data.size()),
                        const_cast<char *>(reinterpret_cast<const char *>(file.data.data()))});
        ZeroFile::AddMemFiles(&files);
        CAITuning::Get().Setup();
        CAIResourceManager::Get().Setup();
        char cellFile[] = "level.cell";
        if (CAICellmap::Get().Load(cellFile) != CAICellmap::ERR_NONE)
            return error = "level.cell", false;
        for (const auto &chunk : world.chunks) {
            import::WLDProp prop;
            import::WLDAnimProp anim;
            import::WLDStationaryWeapon weapon;
            import::WLDVehicle vehicle;
            if (chunk.tag == import::WorldTag("PROP") && ReadRecord(chunk.data, prop))
                Place(prop.cell, ToMatrix(prop.matrix), prop.name, prop.killCover);
            else if (chunk.tag == import::WorldTag("APRP") && ReadRecord(chunk.data, anim))
                Place(anim.cell, ToMatrix(anim.matrix), anim.name);
            else if (chunk.tag == import::WorldTag("SWPN") && ReadRecord(chunk.data, weapon))
                Place(weapon.cell, ToMatrix(weapon.matrix), weapon.name, weapon.killCover);
            else if (chunk.tag == import::WorldTag("VHCL") && ReadRecord(chunk.data, vehicle)) {
                const int mesh = tree.findMesh(vehicle.mesh);
                const float down = mesh < 0 ? 0.0f : tree.objects[size_t(mesh)].size.y - tree.objects[size_t(mesh)].centre.y;
                Place(vehicle.cell, ToMatrix(vehicle.matrix), vehicle.name,
                        vehicle.killCover || vehicle.physicalVehicle._bIsTank, 0.0f - down);
            } else if (chunk.tag == import::WorldTag("MPAT")) {
                std::vector<uint32_t> copy(chunk.data.size() / 4 + 1);
                std::memcpy(copy.data(), chunk.data.data(), chunk.data.size());
                CMultiPath::ParseAndCreate(reinterpret_cast<WLDMultiPath *>(copy.data()));
            }
        }
        for (const auto &prop : statics) {
            int object = tree.find(prop.objectOffset);
            if (object < 0 || prop.record.cell < 0)
                continue;
            ZeroMatrix matrix = ToMatrix(tree.objects[size_t(object)].local);
            for (int parent = tree.objects[size_t(object)].parent; parent >= 0;
                    parent = tree.objects[size_t(parent)].parent)
                matrix *= ToMatrix(tree.objects[size_t(parent)].local);
            Place(prop.record.cell, matrix, prop.record.name);
        }
        CAICellmap::Get().Setup();
        CRulesManager::Get().LoadHostiltyGrid();
        return CRulesManager::Get().Setup() || (error = "rules.ini", false);
    }

    ~AILevel() {
        CRulesManager::Get().Cleanup();
        CAICellmap::Get().Cleanup();
        CAIResourceManager::Get().Cleanup();
        CScriptManager::Get()._PathList.DeleteAll();
        CAIDynamicCellPrototype::Setup(nullptr, 0);
        ZeroFile::DelMemFiles(&files);
    }
};

inline size_t RulesSize() {
    const CRulesManager &rules = CRulesManager::Get();
    return size_t(reinterpret_cast<const char *>(&rules.ARMOR_WOUND_MULTPLIER_STEP + 1) -
            reinterpret_cast<const char *>(&rules.FIRING_SUPPRESSION_POTSHOTTIME));
}

inline size_t SidesSize() {
    const CRulesManager &rules = CRulesManager::Get();
    return sizeof(rules._hostilityMatrix) + sizeof(rules._bSlowDeath) + sizeof(rules._RuleTypes);
}

// The map a dump describes, at the same places in the pools: for what the original did with that map
inline bool Restore(const std::vector<std::string> &lines) {
    CAICellmap &map = CAICellmap::Get();
    CAIResourceManager &resources = CAIResourceManager::Get();
    map.Cleanup();
    CRulesManager &rules = CRulesManager::Get();
    rules.Cleanup();
    CSettings *before = CSettings::_pSettings;
    CSettings::_pSettings = nullptr;
    resources.Setup();
    CSettings::_pSettings = before;
    const auto words = [](const std::string &line) {
        std::vector<std::string> out;
        std::istringstream in(line);
        for (std::string w; in >> w;)
            out.push_back(w);
        return out;
    };
    const auto hex = [](const std::string &w) { return uint32_t(std::stoul(w, nullptr, 16)); };
    const auto real = [&](const std::string &w) { return std::bit_cast<float>(hex(w)); };
    size_t cells = 0, edges = 0;
    for (const auto &line : lines) {
        if (line.starts_with("cell ") && line[5] != 'd')
            cells = std::max(cells, size_t(std::stoul(line.substr(5))) + 1);
        edges += line.starts_with("  edge ");
    }
    map._CellList = new ZeroList<CAICell *>;
    map._pCells = new CAICell[cells];
    map._pEdges = new CAICellEdge[edges];
    map._pPeopleNodeGraph = new CAILocalNodeGraph;
    map._pVehicleNodeGraph = new CAILocalNodeGraph;
    std::vector<CAIDynamicCell *> dynamic;
    for (const auto &line : lines)
        if (line.starts_with("cell d")) {
            dynamic.push_back(new CAIDynamicCell);
            map._DynamicCellList.Append(dynamic.back());
        }
    const auto cellOf = [&](const std::string &name) -> CAICell * {
        if (name[0] == '-')
            return nullptr;
        return name[0] == 'd' ? dynamic.at(std::stoul(name.substr(1))) : &map._pCells[std::stoul(name)];
    };
    const auto edgeOf = [&](const std::string &name) -> CAICellEdge * {
        CAICell *cell = cellOf(name);
        return cell ? cell->_EdgeArray[std::stoi(name.substr(name.find('.') + 1))] : nullptr;
    };
    // First the cells with their edges, then what points at them
    CAICell *cell = nullptr;
    CAICellEdge *nextEdge = map._pEdges;
    for (const auto &line : lines) {
        const auto w = words(line);
        if (w[0] == "cell") {
            cell = cellOf(w[1]);
            cell->_Name = CRC(int(hex(w[2])));
            cell->_Flags = AICell::TFlags(hex(w[4]));
            cell->_Group = static_cast<unsigned short>(std::stoul(w[6]));
            cell->_Plane = real(w[8]);
            if (cell->IsDynamic())
                static_cast<CAIDynamicCell *>(cell)->_bActive = w[10] == "1";
            else
                map._CellList->Append(cell);
        } else if (w[0] == "edge") {
            CAICellEdge *edge = nextEdge;
            if (cell->IsDynamic())
                map._DynamicCellEdges.Append(static_cast<CAIDynamicCellEdge *>(edge = new CAIDynamicCellEdge));
            else
                nextEdge++;
            edge->_pParentCell = cell;
            cell->_EdgeArray.Add(edge);
            edge->_Index = static_cast<unsigned char>(std::stoul(w[1]));
            edge->_Name = CRC(int(hex(w[2])));
            edge->_typeBits = AICellEdge::TFlags(hex(w[3]));
            edge->_typeParm = real(w[4]);
            edge->_pOtherCell = cellOf(w[6]);
            edge->_OtherEdgeIndex = static_cast<unsigned char>(std::stoul(w[6].substr(w[6].find('.') + 1)));
            edge->_BlockedGroup = CRC(int(hex(w[8])));
            edge->_v1 = ZeroVector3(real(w[9]), real(w[10]), real(w[11]));
            edge->_v2 = ZeroVector3(real(w[12]), real(w[13]), real(w[14]));
        }
    }
    CAILocalNodeGraph *graph = nullptr;
    for (const auto &line : lines) {
        const auto w = words(line);
        if (w[0] == "tuning") {
            static_assert(std::is_trivially_copyable_v<CAITuning>);
            std::vector<unsigned char> bytes;
            for (size_t i = 0; i + 1 < w[1].size(); i += 2)
                bytes.push_back(static_cast<unsigned char>(hex(w[1].substr(i, 2))));
            if (bytes.size() != sizeof(CAITuning))
                return false;
            std::memcpy(static_cast<void *>(&CAITuning::Get()), bytes.data(), bytes.size());
        } else if (w[0] == "cell") {
            cell = cellOf(w[1]);
            for (size_t i = cell->IsDynamic() ? 12 : 10; i < w.size(); i++)
                if (cell->IsDynamic())
                    static_cast<CAIDynamicCell *>(cell)->_Footprint.Append(cellOf(w[i]));
                else
                    cell->_DynamicCellList.Append(static_cast<CAIDynamicCell *>(cellOf(w[i])));
        } else if (w[0] == "full") {
            for (size_t i = 1; i < w.size(); i++)
                cell->_FullEdgeList.Append(edgeOf(w[i]));
        } else if (w[0] == "parents") {
            auto *edge = static_cast<CAIDynamicCellEdge *>(cell->_EdgeArray[std::stoi(w[1])]);
            for (size_t i = 2; i < w.size(); i++)
                edge->_ParentCells.Append(cellOf(w[i]));
        } else if (w[0] == "nodes" || w[0] == "all") {
            for (size_t i = 1; i < w.size(); i++)
                (w[0] == "all" ? cell->_pFullNodeList : cell->_pNodeList)->Append(static_cast<unsigned short>(std::stoul(w[i])));
        } else if (w[0] == "graph") {
            graph = w[1] == "people" ? map._pPeopleNodeGraph : map._pVehicleNodeGraph;
        } else if (w[0] == "node") {
            const auto node = static_cast<unsigned short>(std::stoul(w[1])), data = static_cast<unsigned short>(std::stoul(w[2]));
            resources._GraphNodePool._pAllocated[node] = resources._LocalNodePool._pAllocated[data] = true;
            CAILocalNode &local = resources._LocalNodePool._pData[data];
            local._Point = ZeroVector3(real(w[3]), real(w[4]), real(w[5]));
            local._pEdge = edgeOf(w[7]);
            local._Twin = static_cast<unsigned short>(std::stoul(w[9]));
            CAIGraphNode<unsigned short> &graphNode = resources._GraphNodePool._pData[node];
            graphNode._NodeData = data;
            for (size_t i = 11; i < w.size(); i++) {
                const unsigned short link = resources._GraphLinkPool.AllocBlock();
                resources._GraphLinkPool._pData[link]._pNode = static_cast<unsigned short>(std::stoul(w[i]));
                resources._GraphLinkPool._pData[link]._bBlocked = w[i].back() == 'x';
                graphNode._Neighbours.Append(link);
            }
            graph->_PathGraph._NodeList.Append(node);
        } else if (w[0] == "rules" || w[0] == "sides") {
            std::vector<char> bytes;
            for (size_t i = 0; i + 1 < w[1].size(); i += 2)
                bytes.push_back(static_cast<char>(hex(w[1].substr(i, 2))));
            if (bytes.size() != (w[0] == "rules" ? RulesSize() : SidesSize()))
                return false;
            std::memcpy(w[0] == "rules" ? reinterpret_cast<char *>(&rules.FIRING_SUPPRESSION_POTSHOTTIME)
                                        : rules._hostilityMatrix[0], bytes.data(), bytes.size());
        } else if (w[0] == "zone") {
            ZeroVector3 v1(real(w[1]), real(w[2]), real(w[3])), v2(real(w[4]), real(w[5]), real(w[6]));
            auto *zone = new CCoverZone(v1, v2, nullptr);
            for (size_t i = 7; i < w.size(); i++) {
                zone->_Edges.Append(edgeOf(w[i]));
                edgeOf(w[i])->_pCoverZone = zone;
            }
            rules._CoverZones.Append(zone);
        }
    }
    // Every link's twin is the one back
    for (CAILocalNodeGraph *g : {map._pPeopleNodeGraph, map._pVehicleNodeGraph})
        for (auto it = g->_PathGraph._NodeList.GetHead(); it; it++)
            for (auto l = resources.GetBlock(AIPOOL_GRAPHNODE, *it)->_Neighbours.GetHead(); l; l++) {
                auto *link = resources.GetBlock(AIPOOL_GRAPHLINK, *l);
                for (auto back = resources.GetBlock(AIPOOL_GRAPHNODE, link->_pNode)->_Neighbours.GetHead(); back; back++)
                    if (resources.GetBlock(AIPOOL_GRAPHLINK, *back)->_pNode == *it)
                        link->_pTwin = *back;
            }
    map._pVehicleNodeGraph->_PathGraph.BuildSegmentList();
    // The squares of the grid, as Setup does it
    ZeroVector3 tl, br;
    map.GetBounds(tl, br);
    map._LevelHeight = br.z - tl.z;
    map._LevelWidth = br.x - tl.x;
    map.FillGrid();
    return true;
}

// The map as text, as tools/th/aimap.py writes the original's
inline bool Dump(const char *out) {
    std::FILE *f = std::fopen(out, "w");
    if (!f)
        return false;
    CAICellmap &map = CAICellmap::Get();
    CAIResourceManager &resources = CAIResourceManager::Get();
    std::vector<CAIDynamicCell *> dynamic;
    for (auto it = map._DynamicCellList.GetHead(); it; it++)
        dynamic.push_back(*it);
    const auto cellName = [&](CAICell *cell) {
        if (!cell)
            return std::string("-");
        if (cell->IsDynamic())
            return "d" + std::to_string(std::find(dynamic.begin(), dynamic.end(), cell) - dynamic.begin());
        return std::to_string(cell - map._pCells);
    };
    const auto edgeName = [&](const CAICellEdge *edge) {
        return cellName(edge->_pParentCell) + "." + std::to_string(edge->_Index);
    };
    const auto number = [](unsigned short n) { return " " + std::to_string(n); };
    const auto line = [&](std::string text) {
        while (!text.empty() && text.back() == ' ')
            text.pop_back();
        std::fprintf(f, "%s\n", text.c_str());
    };
    const auto format = [](const char *form, auto... v) {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer), form, v...);
        return std::string(buffer);
    };
    const auto vector = [&](const ZeroVector3 &v) {
        return format("%08x %08x %08x", FloatBits(v.x), FloatBits(v.y), FloatBits(v.z));
    };
    const auto writeCell = [&](CAICell *cell) {
        std::string head = "cell " + cellName(cell) + format(" %08x flags %x group %u plane %08x", cell->GetName().crc,
                unsigned(cell->_Flags) & ~0x20u, unsigned(cell->_Group), FloatBits(cell->_Plane));
        if (cell->IsDynamic()) {
            auto *own = static_cast<CAIDynamicCell *>(cell);
            head += format(" active %d over ", int(own->_bActive));
            for (auto it = own->_Footprint.GetHead(); it; it++)
                head += cellName(*it) + " ";
        } else {
            head += " under ";
            for (auto it = cell->_DynamicCellList.GetHead(); it; it++)
                head += cellName(*it) + " ";
        }
        line(head);
        for (int i = 0; i < cell->_EdgeArray.GetCount(); i++) {
            const CAICellEdge *e = cell->_EdgeArray[i];
            line(format("  edge %d %08x %04x %08x to %s.%d group %08x ", int(e->_Index), e->_Name.crc,
                         unsigned(e->_typeBits), FloatBits(e->_typeParm), cellName(e->_pOtherCell).c_str(),
                         e->_pOtherCell ? int(e->_OtherEdgeIndex) : 0, e->_BlockedGroup.crc) +
                    vector(e->_v1) + " " + vector(e->_v2));
        }
        std::string full = "  full";
        for (auto it = cell->_FullEdgeList.GetHead(); it; it++)
            full += " " + edgeName(*it);
        line(full);
        for (int i = 0; cell->IsDynamic() && i < cell->_EdgeArray.GetCount(); i++) {
            std::string parents = "  parents " + std::to_string(i);
            for (auto it = static_cast<CAIDynamicCellEdge *>(cell->_EdgeArray[i])->_ParentCells.GetHead(); it; it++)
                parents += " " + cellName(*it);
            line(parents);
        }
        for (const auto &[text, list] : {std::pair("  nodes", cell->_pNodeList), std::pair("  all", cell->_pFullNodeList)}) {
            std::string nodes = text;
            if (list)
                for (auto it = list->GetHead(); it; it++)
                    nodes += number(*it);
            line(nodes);
        }
    };
    std::string tuning = "tuning ";
    for (size_t i = 0; i < sizeof(CAITuning); i++)
        tuning += format("%02x", unsigned(reinterpret_cast<const unsigned char *>(&CAITuning::Get())[i]));
    line(tuning);
    for (auto it = map._CellList->GetHead(); it; it++)
        writeCell(*it);
    for (CAICell *cell : dynamic)
        writeCell(cell);
    line(format("pools %d %d %d", resources._LocalNodePool._NumAllocations, resources._GraphNodePool._NumAllocations,
            resources._GraphLinkPool._NumAllocations));
    for (const auto &[text, graph] : {std::pair("people", map._pPeopleNodeGraph), std::pair("vehicles", map._pVehicleNodeGraph)}) {
        line(format("graph %s %d", text, graph->_PathGraph._NodeList.GetCount()));
        std::string segments = "segments";
        for (auto it = graph->_PathGraph._SegmentList.GetHead(); it; it++)
            segments += number((*it)._pA) + "-" + std::to_string((*it)._pB);
        line(segments);
        for (auto it = graph->_PathGraph._NodeList.GetHead(); it; it++) {
            const auto *node = resources.GetBlock(AIPOOL_GRAPHNODE, *it);
            const auto *local = resources.GetBlock(AIPOOL_LOCALNODE, node->_NodeData);
            std::string text2 = "node" + number(*it) + number(node->_NodeData) + " " + vector(local->_Point) + " edge ";
            text2 += local->_pEdge ? edgeName(local->_pEdge) : "-";
            text2 += " twin" + number(local->_Twin) + " links";
            for (auto *l = node->_Neighbours.GetFirst(); l; l = l->next) {
                const auto *link = resources.GetBlock(AIPOOL_GRAPHLINK, l->info);
                text2 += number(link->_pNode) + (link->_bBlocked ? "x" : "");
            }
            line(text2);
        }
    }
    CRulesManager &rules = CRulesManager::Get();
    const auto hexBytes = [&](const void *data, size_t size) {
        std::string text;
        for (size_t i = 0; i < size; i++)
            text += format("%02x", unsigned(static_cast<const unsigned char *>(data)[i]));
        return text;
    };
    line("rules " + hexBytes(&rules.FIRING_SUPPRESSION_POTSHOTTIME, RulesSize()));
    line("sides " + hexBytes(rules._hostilityMatrix, SidesSize()));
    for (auto it = rules._CoverZones.GetHead(); it; it++) {
        std::string zone = "zone " + vector((*it)->_v1) + " " + vector((*it)->_v2);
        for (auto e = (*it)->_Edges.GetHead(); e; e++)
            zone += " " + edgeName(*e);
        line(zone);
    }
    std::fclose(f);
    return true;
}

}  // namespace fswth::test
