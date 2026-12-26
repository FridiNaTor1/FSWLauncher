#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CUIControl {
public:
    CUIControl(const CUIControl &) = default;
    CUIControl();
    virtual ~CUIControl();
    void SetNameCRC(CRC);
    virtual void SetPosition(ZeroVector3 &pos);
    void SetRotation(ZeroQuaternion &q);
    void SetRotation(ZeroVector3 &rotVector, float angle);
    void SetScale(float xScale, float yScale, float zScale);
    void SetScale(float scale);
    virtual void SetWidth(float width);
    virtual void SetHeight(float height);
    virtual void SetColor(ZeroColor &color);
    virtual void SetAlpha(unsigned char alpha);
    void SetMatrix(ZeroMatrix &matrix);
    virtual void SetSelected(bool flag, int x, int y);
    void SetTypeName(CRC);
    void SetVisibleFlag(unsigned char);
    void SetYaw(float);
    void SetPitch(float);
    void SetRoll(float);
    void SetVisibleCallback(bool (*pvisibleCallback)(unsigned int, CUIControl *));
    void SetUpdateCallback(void (*pupdateCallback)(unsigned int, CUIControl *, bool, unsigned int));
    void SetRenderCallback(void (*)(CUIControl *, ZeroMatrix &, ZeroCamera *, float));
    void SetVisibleCRC(CRC);
    void SetUpdateCRC(CRC);
    void SetRenderCRC(CRC);
    void SetParent(CUIControl *);
    void SetHorizJustification(unsigned char justify);
    void SetVertJustification(unsigned char justify);
    void SetID(short);
    void SetChildOffset(float);
    void SetChildXOffset(float);
    void SetHorizAnchor(unsigned char);
    void SetVertAnchor(unsigned char);
    ZeroColor GetColor();
    ZeroMatrix &GetMatrix();
    void GetCurrentMatrix(ZeroMatrix &currentMatrix);
    float GetMyChildOffset();
    float GetMyChildXOffset();
    ZeroVector3 ToRelative(ZeroVector3);
    ZeroMatrix ToWorldSpace(ZeroMatrix &mat, float fScreenWidth, float fScreenHeight, float fWidth, float fHeight);
    ZeroVector3 ToWorldSpace(ZeroVector3, float, float, float, float);
    virtual float GetWidth();
    virtual float GetHeight();
    unsigned char GetType();
    CRC GetTypeName();
    CRC GetNameCRC();
    CRC GetVisibleCRC();
    CRC GetUpdateCRC();
    CRC GetRenderCRC();
    CUIControl *GetParent();
    short GetID();
    unsigned char GetVisibleFlag();
    float GetChildOffset();
    float GetChildXOffset();
    bool GetReadOnly();
    bool GetChanged();
    unsigned char GetHorizJustification();
    unsigned char GetVertJustification();
    int GetIndex();
    int GetIndexOfChild(CUIControl *pControl);
    unsigned char GetHorizAnchor();
    unsigned char GetVertAnchor();
    ZeroVector3 &GetPosition();
    float GetXPosition();
    float GetYPosition();
    float GetZPosition();
    float GetXScale();
    float GetYScale();
    float GetZScale();
    float GetYaw();
    float GetPitch();
    float GetRoll();
    void GetExtents(ZeroVector3 &Min, ZeroVector3 &Max);
    CUIControl *GetSelectedControl(ZeroVector3);
    const ZeroList<CUIControl *> &GetChildren();
    CUIControl *GetChild(int index);
    static ZeroMaterial *GetLineZDisableMaterial();
    static void CleanZDisableMaterial();
    bool IsSelected();
    virtual bool Visible(unsigned int dt, bool bUpdate);
    virtual void Update(unsigned int dt);
    virtual void UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset,
            bool bCallBack);
    void InitAnimation();
    void UpdateAnimation(unsigned int dt);
    void SetPositionOffset(const ZeroVector3 &pos);
    const ZeroVector3 GetPositionOffset() const;
    void SetPositionalAnimationFlag(bool flag);
    bool GetPositionalAnimationFlag() const;
    void SetPositionalAnimationSpeed(unsigned int speed);
    unsigned int GetPositionalAnimationSpeed();
    void SetColorOffset(const ZeroColor &col);
    const ZeroColor GetColorOffset() const;
    void SetColorAnimationFlag(bool flag);
    bool GetColorAnimationFlag() const;
    void SetColorAnimationSpeed(unsigned int speed);
    unsigned int GetColorAnimationSpeed();
    virtual void AddChild(CUIControl *pChild);
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &Matrix);
    virtual void RenderHeirarchy(ZeroCamera *pCam, bool bFromRenderfunction);
    virtual void RenderOutline(ZeroCamera *pCam, ZeroMatrix &parentMatrix);
    bool InBox(ZeroVector3 &Pos);
    ZeroVector3 &HandleJustification(ZeroVector3 &vect, const ZeroMatrix &parentMatrix);
    ZeroVector3 &HandleAnchoring(ZeroVector3 &vect, const ZeroMatrix &parentMatrix);
    void MultiplyMatrices(ZeroMatrix &returnMatrix, const ZeroMatrix &parentMatrix, float currentChildOffset);
    void MultiplyDown(ZeroMatrix &parentMatrix, CUIControl *pTargetChild, ZeroMatrix &currentMatrix);
    virtual void DrawMyLine(ZeroCamera *pCam, ZeroColor, ZeroVector3 &, ZeroVector3 &);
    virtual void Load(ZeroFile *file, CUIControl *pParent);
    virtual void Duplicate(CUIControl *pControl);
    virtual void DuplicateMembers(CUIControl *pControl);
    virtual void RemoveChild(CUIControl *pControl);
    virtual void RemoveAllChildren();
    void ResetTimes();
    void SetChanged(bool bChanged);
    void SetReadOnly(bool bReadOnly);
    const ZeroMatrix &GetModelToScreen();
    void SetSelectableFlag(bool);
    bool GetSelectableFlag();
    void SetDataID(uint32_t);
    uint32_t GetDataID();
    void SetDragSelect(bool);
    bool GetDragSelect();
    CUIControl &operator=(const CUIControl &) = default;

    ZeroMatrix _mat;
    ZeroMatrix _ModelToScreen;
    ZeroColor _color;
    CRC _typeName;
    CRC _nameCRC;
    float _width;
    float _height;
    float _childOffset;
    float _childXOffset;
    ZeroList<CUIControl *> _ControlList;
    bool (*_visibleCallBack)(unsigned int, CUIControl *);
    void (*_updateCallBack)(unsigned int, CUIControl *, bool, unsigned int);
    void (*_renderCallBack)(CUIControl *, ZeroMatrix &, ZeroCamera *, float);
    CRC _visibleCallbackCRC;
    CRC _updateCallbackCRC;
    CRC _renderCallbackCRC;
    unsigned char _visibleFlag;
    unsigned char _type;
    unsigned char _horizJustification;
    unsigned char _vertJustification;
    unsigned char _horizAnchor;
    unsigned char _verticalAnchor;
    CUIControl *_pParent;
    short _ID;
    unsigned int _times;
    bool _bReadOnly : 1;
    bool _bChanged : 1;
    bool _bSelected : 1;
    bool _bPositionalAnimation : 1;
    bool _bColorAnimation : 1;
    bool _bSelectable : 1;
    bool _bDragSelect : 1;
    bool _bVisible : 1;
    bool _bHidden : 1;
    bool _bDirtyMatrix : 1;
    ZeroVector3 _scaleVector;
    uint32_t _dataID;
    static short _currentID;
};

// Fonts and images are named in the file by a length and that many letters.
CRC ReadUIName(ZeroFile *file);

}  // namespace fswth
