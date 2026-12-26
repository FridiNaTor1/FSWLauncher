#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

namespace Debug {

struct Line2DData {
    ZeroVector2 akPoints[2];
    ZeroColor kColor;
};

struct LineData {
    ZeroVector3 akPoints[2];
    ZeroColor kColor;
};

struct TriangleData {
    ZeroVector3 akPoints[3];
    ZeroColor kColor;
};

struct SphereData {
    ZeroVector4 kSphere;
    ZeroColor kColor;
};

struct SphereSet {
    SphereSet();
    void Cleanup();
    void Add(const ZeroVector3 &, float, const ZeroColor &);
    void Draw(ZeroCamera *pCamera, ZeroMaterial *pMaterial);

    int _nSpheres;
    int _nAllocatedSpheres;
    Debug::SphereData *_pSpheres;
};

struct TriangleSet {
    TriangleSet();
    void Cleanup();
    void Add(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroVector3 &kP3, const ZeroColor &kColor);
    void Draw(ZeroCamera *pCamera, ZeroMaterial *pMaterial);

    int _nTriangles;
    int _nAllocatedTriangles;
    Debug::TriangleData *_pTriangles;
};

struct LineSet {
    LineSet();
    void Cleanup();
    void Add(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroColor &kColor);
    void Draw(ZeroCamera *pCamera, ZeroMaterial *pMaterial);

    int _nLines;
    int _nAllocatedLines;
    Debug::LineData *_pLines;
};

struct Line2DSet {
    Line2DSet();
    void Cleanup();
    void Add(const ZeroVector2 &, const ZeroVector2 &, const ZeroColor &);
    void Draw(ZeroCamera *pCamera, ZeroMaterial *pMaterial);

    int _nLines;
    int _nAllocatedLines;
    Debug::Line2DData *_pLines;
};

void Setup();
void RenderText(ZeroCamera *pCamera);
void Line2D(const ZeroVector2 &kP1, const ZeroVector2 &kP2, const ZeroColor &kColor);
void Line(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroColor &kColor, bool bOverlay);
void Triangle(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroVector3 &kP3, const ZeroColor &kColor);
void Sphere(const ZeroVector3 &kOrigo, float fRadius, const ZeroColor &kColor, bool bOverlay);
void Box(const ZeroMatrix &kMatrix, const ZeroVector3 &kHalfExtents, const ZeroColor &kColor, bool bOverlay);
void ObjectSphere(ZeroObject *pObject, const ZeroColor &kColor, bool bOverlay);
void ObjectBox(ZeroObject *pObject, const ZeroColor &kColor, bool bOverlay);
void ObjectMatrix(ZeroObject *pObject, bool bOverlay);
void Render(ZeroCamera *pCamera);
void Discard();  // forgets what would be drawn; not in the original
float GetPrintCursorY();
void Printf(const ZeroColor &kColor, const char *pszString, ...);
bool ProjectPosition(ZeroCamera *pCamera, const ZeroVector3 &kWorldPos, ZeroVector3 &kScreenPos);
void Cleanup();

}  // namespace Debug

}  // namespace fswth
