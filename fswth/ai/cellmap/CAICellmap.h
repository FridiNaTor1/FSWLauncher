#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

namespace import {
struct CellMap;
}

class CAICellmap {
public:
    enum TPosCode : int {
        POS_WALL, POS_CORNER, POS_OPEN, POS_WINDOW, POS_DOOR, POS_STAIRS, POS_NOORDER, POS_CUBBY, POS_COUNT,
    };
    enum TLoadError : int {
        ERR_NONE, ERR_CELLNAMETOOLONG, ERR_FILEFORMATSYNTAX, ERR_OUTOFMEMORY, ERR_FILENOTFOUND, ERR_NOCELLS,
        ERR_COUNT,
    };

    CAICellmap(const CAICellmap &) = default;
    CAICellmap();
    void Setup();
    void Cleanup();
    CAICellmap::TLoadError Load(char *pFilename);
    void Create(const import::CellMap &map);  // Load's cells and edges
    void FillGrid();  // Setup's grid
    CAIDynamicCell *CreateDynamicCell(CAIDynamicCellPrototype *pPrototype, const ZeroMatrix &kMatrix, CRC, float);
    bool LoadDynamicCell(char *pMeshName, char *pCellName, ZeroMatrix &matrix, CAIDynamicCell **ppOutCell);
    void Update(float dt);
    void UpdateDirtyCells();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CAICell *GetCell(const ZeroVector3 &point, CAICell *pSkip, float fHeightThresh);
    ZeroList<CAICell *> *GetCellList();
    ZeroList<CAIDynamicCell *> &GetDynamicCellList();
    CAILocalNodeGraph *GetNodeGraph(TGraphType);
    static CAICellmap &Get();
    CAICell *FindCellByName(CRC);
    CAICellEdge *FindEdgeByName(CRC);
    void GetBounds(ZeroVector3 &outTL, ZeroVector3 &outBR);
    void GetFullCellList(ZeroList<CAICell *> &outList);
    void GetEdgeProximityData(ZeroVector3 &point, CAICellEdge *pEdge, bool *pbOutHighVertex,
            ZeroVector3 **ppOutClosestVertex, float &outDistanceToVertex);
    bool GetEdgeDataNearPoint(const ZeroVector3 &point, const ZeroVector3 *pSource, CAICell *pCell,
            float *pOutDistanceToVert, ZeroVector3 **ppOutVert, CAICellEdge **ppOutConnectedEdge,
            float *pOutDistanceToEdge, CAICellEdge **ppOutEdge, CAICellmap::TPosCode *pOutPositionCode,
            bool *pbOutHighVertex, ZeroVector3 *pOutPointOnEdge);
    CAICellEdge *FindSharedClosedEdge(CAICell *pCell, CAICellEdge *pEdge, bool hiV, CAICell **ppOutCell,
            ZeroVector3 *pDynamicSource);
    bool IsPotentialLowerCoverPos(ZeroVector3 &pos, bool *pbMedCover);
    bool IsCorner(CAICellEdge *pEdgeA, CAICellEdge *pEdgeB, bool hiV);
    bool IsPortalCorner(CAICellEdge *pEdgeA, CAICellEdge *pEdgeB, bool hiV);
    char *ErrorStringFromCode(CAICellmap::TLoadError err);
    float MeasureAngle(CAICellEdge *pEdge1, CAICellEdge *pEdge2, bool hiV);
    bool BlockEdge(CRC, CRC, bool, bool);
    bool ReserveCell(CAICell *pCell, CAITeam *pTeam);
    CAITeam *GetCellReservation(CAICell *pCell);
    bool LineCellCollides(CAICell *pCell, const ZeroVector3 *lS, const ZeroVector3 *lE, ZeroVector3 *pOutIp,
            ZeroVector3 *pOutNormal, CAICellEdge **ppOutEdge, bool bAllowPortals, ZeroList<CAICell *> *pOutCellList,
            CAICell *pCellToSkipInAssert, CCore *pEdgePermission, bool bSkipDynamics);
    bool LineCellCollides_(CAICell *pCell, const ZeroVector3 *lS, const ZeroVector3 *lE, CAICell *pLastCell,
            bool bAllowPortals, ZeroList<CAICell *> *pOutCellList);
    bool IntersectCircle(const ZeroVector3 &Center, float Radius, ZeroList<CAICellEdge *> &outList,
            CAICell *pSourceCell);
    bool IntersectOBB(ZeroOBB &kOBB, ZeroList<CAICellEdge *> &outList, CAICell *pSourceCell);
    bool IntersectOBBAccurate(ZeroOBB &kOBB, ZeroList<CAICellEdge *> &outList);
    bool TraceWall(CAICellEdge *pSourceEdge, ZeroVector3 *pSourcePoint, CAICellEdge *pDestEdge,
            ZeroVector3 *pDestPoint, float maxDistance, bool bAllowWindows, bool bAllowDoors, bool *pOutShortestDir,
            bool bStraightOnly);
    bool TraceToCorner(CAICellEdge *pSourceEdge, bool hiV, CAICellEdge **pOutEdge, ZeroVector3 *pOutCorner);
    bool FreeCircleFromClosedEdges(ZeroVector3, float, ZeroVector3 &, CAICell *, ZeroList<ZeroVector3> *, bool,
            CCore *, bool);
    bool FreeCircleFromDynamicCellList(CPhysicalCharacter *pChar, ZeroVector3, float, ZeroVector3 &,
            ZeroList<CAIDynamicCell *> &, ZeroList<ZeroVector3> *);
    bool FatLineCellCollides(CAICell *pCell, ZeroVector3 *lS, ZeroVector3 *lE, float width, CAICellEdge **ppOutEdge,
            CCore *pEdgePermission);
    void HideWeakCells();
    void UnHideWeakCells();
    bool IsHidingWeakCells();
    void FindGridSquaresInOBB(const ZeroOBB &kOBB, ZeroList<ZeroPoint<int> > &outList);
    CAICellmap::TPosCode CalculatePositionCode(const ZeroVector3 *pSource, CAICell *pCell, CAICellEdge *pEdge,
            float dToEdge, bool hiV, float dToV, CAICellEdge **ppOutEdge);
    void FindEdgesInCircle(CAICell *pCurrCell);
    void FindEdgesInCircleSingleCell(CAICell *pCurrCell);
    void FindEdgesInOBB(CAICell *pCurrCell, bool bRecurse);
    CAICellmap &operator=(const CAICellmap &) = default;

    ZeroList<CAICell *> *_CellList;
    CAICell *_pCells;
    CAICellEdge *_pEdges;
    CAILocalNodeGraph *_pPeopleNodeGraph;
    CAILocalNodeGraph *_pVehicleNodeGraph;
    ZeroList<CAIDynamicCell *> _DynamicCellList;
    ZeroList<CAIDynamicCellEdge *> _DynamicCellEdges;
    ZeroTree<CRC,CRC> _ReservedCells;
    bool _bDecommitted;
    bool _bHideWeakCells;
    ZeroList<CAICell *> _CellGrid[32][32];
    float _LevelHeight;
    float _LevelWidth;
};

extern bool g_bUseCellGrid;
extern int g_CellmapDebugDisplay;
extern bool g_AIDynamicCellActive;
extern int g_CellEdges;
extern bool g_bAIGetCellProfile;
extern bool g_bCellmapOBBTest;
extern bool g_bCellmapGraphDisplay;
extern bool g_bCellmapGridDisplay;
extern bool g_bFloodFillDisplay;

}  // namespace fswth
