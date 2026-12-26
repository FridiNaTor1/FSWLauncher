#include "fswth/script/CStrategicData.h"

#include <cmath>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/path/CAIAStar.h"
#include "fswth/ai/path/CAILocalNodeGraph.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

static const float WEIGHT_UPDATE_DELAY = 1.0f;

namespace {

CAIGraphNode<unsigned short> *GraphNode(unsigned short node) {
    return CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHNODE, node);
}

CAIGraphNodeLink<unsigned short> *GraphLink(unsigned short link) {
    return CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHLINK, link);
}

CAILocalNode *LocalNode(unsigned short node) {
    return CAIResourceManager::Get().GetBlock(AIPOOL_LOCALNODE, node);
}

float GetDistance(const ZeroVector3 &a, const ZeroVector3 &b) {
    const ZeroVector3 v = a - b;
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

}  // namespace

const int CStrategicNode::MAX_TEAMS = 32;

CStrategicData::CStrategicData() {
    // Unset in the original
    _fUpdateCounter = 0.0f;
}

CStrategicData::~CStrategicData() {
    ClearData();
}

void CStrategicData::ClearData() {
    _encounterList.DeleteAll();
    _fUpdateCounter = 0.0f;
}

void CStrategicData::InitializeLocalNodeGraphs() {
    for (auto *pNode = _encounterList.GetFirst(); pNode; pNode = pNode->next) {
        pNode->info->InitializeLocalNodeGraph();
        pNode->info->InitializeNodeIDs();
    }
}

void CStrategicData::UpdateWeights(float fElapsedTime) {
    if (_encounterList.GetCount() <= 0)
        return;
    _fUpdateCounter -= fElapsedTime;
    if (_fUpdateCounter > 0.0f)
        return;
    _fUpdateCounter = WEIGHT_UPDATE_DELAY;
    ClearWeights();
    for (auto *pNode = CSpawnManager::Get()._aiActorList.GetFirst(); pNode; pNode = pNode->next) {
        CAISoldier *pSoldier = pNode->info->GetSoldierPtr();
        if (!pSoldier || pSoldier->IsOut())
            continue;
        const ZeroVector3 vPosition = pSoldier->GetWorldPos();
        if (pSoldier->_pCell)
            AddWeight(static_cast<signed char>(pSoldier->_Side), pSoldier->_pCell->GetName(), vPosition);
    }
}

CStrategicNode *CStrategicData::FindNode(unsigned short iID) {
    for (auto *pNode = _encounterList.GetFirst(); pNode; pNode = pNode->next) {
        if (CStrategicNode *pFound = pNode->info->GetNodeWithID(iID))
            return pFound;
    }
    return nullptr;
}

void CStrategicData::ClearWeights() {
    for (auto *pNode = _encounterList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->ClearWeights();
}

void CStrategicData::AddWeight(signed char iSide, CRC cCell, const ZeroVector3 &vPosition) {
    for (auto *pNode = _encounterList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->AddWeight(iSide, cCell, vPosition);
}

void CStrategicData::DebugRender(ZeroCamera *pCamera) {
    // Walks the encounters and draws nothing in the original
}

CStrategicEncounter::CStrategicEncounter() {
    _nodeList.count = 0;
    _nodeList.last = nullptr;
    _nodeList.first = nullptr;
    _cPathName = 0;
    _pLocalNodeGraph = nullptr;
}

CStrategicEncounter::~CStrategicEncounter() {
    _nodeList.DeleteAll();
    delete _pLocalNodeGraph;
}

void CStrategicEncounter::InitializeLocalNodeGraph() {
    CPath *pPath = CScriptManager::Get().GetPath(_cPathName);
    if (_pLocalNodeGraph || !pPath)
        return;
    _pLocalNodeGraph = new CAILocalNodeGraph;
    _pLocalNodeGraph->BuildFromPathNode(static_cast<CMultiPath *>(pPath));
    _pLocalNodeGraph->_PathGraph.BuildSegmentList();
}

CStrategicEncounter *CStrategicData::GetNewEncounter() {
    CStrategicEncounter *pEnc = new CStrategicEncounter;
    _encounterList.Append(pEnc);
    return pEnc;
}

CStrategicEncounter *CStrategicData::FindEncounter(CRC cEncounter) {
    for (auto *pNode = _encounterList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->_cPathName == cEncounter)
            return pNode->info;
    }
    return nullptr;
}

ZeroList<CStrategicEncounter *> &CStrategicData::GetEncounterList() {
    return _encounterList;
}

CRC CStrategicEncounter::GetName() {
    return _cPathName;
}

void CStrategicEncounter::SetName(CRC cName) {
    _cPathName = cName;
}

CStrategicNode *CStrategicEncounter::AddNewNode(int iID) {
    CStrategicNode *pNode = new CStrategicNode;
    _nodeList.Append(pNode);
    return pNode;
}

CStrategicNode *CStrategicEncounter::GetNodeAtIndex(int iIndex) {
    if (iIndex < 0 || iIndex >= _nodeList.GetCount())
        return nullptr;
    auto *pNode = _nodeList.GetFirst();
    while (iIndex-- > 0)
        pNode = pNode->next;
    return pNode->info;
}

CStrategicNode *CStrategicEncounter::GetNode(CCore *pCore) {
    CAISoldier *pSoldier = pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    if (!pSoldier || !pSoldier->_pCell)
        return nullptr;
    const ZeroVector3 vCorePos = pSoldier->GetWorldPos();
    CStrategicNode *pClosest = nullptr;
    float fClosestDistance = -1.0f;
    for (auto *pNode = _nodeList.GetFirst(); pNode; pNode = pNode->next) {
        const CRC cCell = pSoldier->_pCell->GetName();
        for (auto *pCell = pNode->info->_cellList.GetFirst(); pCell; pCell = pCell->next) {
            if (pCell->info != cCell)
                continue;
            const float fDistance = GetDistance(pNode->info->_vPosition, vCorePos);
            if (fDistance < fClosestDistance || !pClosest) {
                pClosest = pNode->info;
                fClosestDistance = fDistance;
            }
            break;
        }
    }
    return pClosest;
}

CStrategicNode *CStrategicEncounter::GetNodeWithID(unsigned short iID) {
    for (auto *pNode = _nodeList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->_iID == iID)
            return pNode->info;
    }
    return nullptr;
}

void CStrategicEncounter::ClearWeights() {
    for (auto *pNode = _nodeList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->ClearWeight();
}

void CStrategicEncounter::AddWeight(signed char iSide, CRC cCell, const ZeroVector3 &vPosition) {
    // The nearest of the nodes that have the cell
    CStrategicNode *pClosest = nullptr;
    float fClosestDistance = 1000000.0f;
    for (auto *pNode = _nodeList.GetFirst(); pNode; pNode = pNode->next) {
        if (!pNode->info->_cellList.Find(cCell))
            continue;
        const float fDistance = GetDistance(pNode->info->_vPosition, vPosition);
        if (fDistance < fClosestDistance || !pClosest) {
            pClosest = pNode->info;
            fClosestDistance = fDistance;
        }
    }
    if (pClosest)
        pClosest->AddWeight(static_cast<unsigned char>(iSide));
}

int GetIndexFromPosition(const ZeroVector3 vPosition, CPath *pPath) {
    for (int i = 0; i < pPath->_kLocatorList.GetCount(); i++) {
        const ZeroVector3 &vLocator = pPath->GetLocator(i)->_position;
        if (vLocator.x == vPosition.x && vLocator.y == vPosition.y && vLocator.z == vPosition.z)
            return i;
    }
    return -1;
}

void CStrategicEncounter::InitializeNodeIDs() {
    CPath *pPath = CScriptManager::Get().GetPath(_cPathName);
    if (!pPath)
        return;
    for (auto *pGraph = _pLocalNodeGraph->_PathGraph._NodeList.GetFirst(); pGraph; pGraph = pGraph->next) {
        const CAILocalNode *pLocal = LocalNode(GraphNode(pGraph->info)->_NodeData);
        auto *pNode = _nodeList.GetFirst();
        for (int iIndex = GetIndexFromPosition(pLocal->_Point, pPath); pNode && iIndex > 0; iIndex--)
            pNode = pNode->next;
        pNode->info->_iID = pGraph->info;
        pNode->info->_vPosition = pLocal->_Point;
    }
}

void CStrategicEncounter::GetAttackNodes(ZeroList<CStrategicNode *> &nodeList, unsigned char iSide) {
    nodeList.RemoveAll();
    for (auto *pNode = _nodeList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->IsAttackNode(iSide))
            nodeList.Append(pNode->info);
    }
}

float CStrategicEncounter::GetWeight(signed char iSide, int iNode) {
    CStrategicNode *pNode = GetNodeAtIndex(iNode);
    return pNode ? pNode->GetWeight(static_cast<unsigned char>(iSide)) : 0.0f;
}

CStrategicNode::CStrategicNode() {
    _iID = 0;
    ClearWeight();
}

float CStrategicNode::GetHostility(unsigned char iSide) {
    const unsigned int iMask = iSide < 32 ? 1u << iSide : 0;
    float fHostility = 0.0f;
    for (unsigned char i = 0; i < MAX_TEAMS; i++) {
        const unsigned int iThreat = CRulesManager::Get().GetThreatMask(i);
        if (iMask & iThreat)
            fHostility += GetWeight(i);
        else
            fHostility -= GetWeight(i);
    }
    return fHostility;
}

void CStrategicNode::ClearWeight() {
    for (unsigned char &iWeight : _Weights)
        iWeight = 0;
}

void CStrategicNode::AddWeight(unsigned char iSide) {
    _Weights[iSide]++;
}

float CStrategicNode::GetWeight(unsigned char iSide) {
    int iTotal = 0;
    for (const unsigned char iWeight : _Weights)
        iTotal += iWeight;
    return iTotal > 0 ? static_cast<float>(_Weights[iSide]) / static_cast<float>(iTotal) : 0.0f;
}

void CStrategicNode::DebugRender(ZeroCamera *pCamera) {
    // Asks for side 0's hostility and draws nothing in the original
}

bool CStrategicNode::IsAttackNode(unsigned char iSide) {
    return GetHostility(iSide) <= 0.0f && GetHostileNeighbor(iSide);
}

CStrategicNode *CStrategicNode::GetHostileNeighbor(unsigned char iSide) {
    CAIGraphNode<unsigned short> *pGraph = GraphNode(_iID);
    if (!pGraph)
        return nullptr;
    for (auto *pLink = pGraph->_Neighbours.GetFirst(); pLink; pLink = pLink->next) {
        CStrategicNode *pNode = CGroupManager::Get()._strategicData.FindNode(GraphLink(pLink->info)->_pNode);
        if (pNode->GetHostility(iSide) > 0.0f)
            return pNode;
    }
    return nullptr;
}

bool CStrategicNode::IsFriendlyNode(unsigned char iSide) {
    return GetHostility(iSide) < 0.0f;
}

bool CStrategicNode::IsHostileNode(unsigned char iSide) {
    return GetHostility(iSide) > 0.0f;
}

bool StrategicNodeToNodeValid(unsigned short pA, unsigned short pB, unsigned short pL, void *pUserData) {
    const CStrategicPathfindingData *pData = static_cast<CStrategicPathfindingData *>(pUserData);
    return pData->_pEncounter->GetNodeWithID(pB)->GetHostility(pData->_iSide) <= 0.0f;
}

float StrategicCostToNode(unsigned short pA, unsigned short pB, unsigned short pL, void *pUserData) {
    const ZeroVector3 v = LocalNode(GraphNode(pA)->_NodeData)->_Point - LocalNode(GraphNode(pB)->_NodeData)->_Point;
    return std::sqrt(v.z * v.z + v.y * v.y + v.x * v.x);
}

bool CStrategicEncounter::FindPath(unsigned short startID, unsigned short endID, unsigned char iSide,
        ZeroList<ZeroVector3> &vlistPathOut) {
    ZeroList<unsigned short> nodeList;
    CStrategicPathfindingData pathfindingData;
    pathfindingData._pEncounter = this;
    pathfindingData._iSide = iSide;
    CAIAStar<unsigned short> aStar;
    aStar.ResetNode(startID);
    aStar.ResetNode(endID);
    aStar.SetUserData(&pathfindingData);
    if (aStar.Search(&_pLocalNodeGraph->_PathGraph, startID, endID, &nodeList, StrategicCostToNode,
                StrategicNodeToNodeValid) != CAIAStar<unsigned short>::SEARCH_SUCCESS)
        return false;
    // Without the node the man starts from: he doesn't go back to it
    const auto *pStart = nodeList.GetFirst();
    for (auto *pNode = pStart ? pStart->next : nullptr; pNode; pNode = pNode->next)
        vlistPathOut.Append(LocalNode(GraphNode(pNode->info)->_NodeData)->_Point);
    return true;
}

ZeroVector3 CStrategicNode::GetPosition() {
    return _vPosition;  // inlined
}

void CStrategicEncounter::DebugRender(ZeroCamera *pCamera) {}

}  // namespace fswth
