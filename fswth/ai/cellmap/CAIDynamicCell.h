#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAIDynamicCellEdge.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CAIDynamicCell : public CAICell {
public:
    CAIDynamicCell(const CAIDynamicCell &) = default;
    CAIDynamicCell(AICell::TFlags flags = {}, unsigned short group = {}, float plane = {});
    virtual ~CAIDynamicCell();
    virtual void AddEdge(CAICellEdge *pEdge) override;
    bool Update(float dt);
    void SetPos(ZeroVector3 &pos);
    void SetMatrix(const ZeroMatrix &mat, CProp *pProp);
    void SetMatrixFast(const ZeroMatrix &mat);
    virtual bool IsDynamic() override;
    ZeroList<CAICell *> &GetFootprint();
    virtual bool IsActive() override;
    void SetActive(bool b);
    ZeroObject *GetObject();
    void SetObject(ZeroObject *);
    void CalcFootprint(bool bCalcGraphNodes);
    virtual bool ContainsPoint(const ZeroVector3 *pVec, bool bIncludeDynamic, CAICell *pSkip, bool bAllowInactive);
    ZeroDynArray<CAIDynamicCellEdge,1> *GetLocalEdgeArray();
    void CalcGraphNodes();
    void ClearFootprint();
    void ClearGraphNodes();
    bool BuildFromHavok(CHavokBody *pRigidBody, ZeroMatrix *pMatrix);
    CAIDynamicCell &operator=(const CAIDynamicCell &) = default;

    ZeroList<CAICell *> _Footprint;
    ZeroDynArray<CAIDynamicCellEdge,1> _LocalEdgeArray;
    ZeroObject *_pObject;
    bool _bActive;
};

extern unsigned int gFootprintCounter;
extern float gDebugZPos;

}  // namespace fswth
