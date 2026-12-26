#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CLightSegment {
public:
    ZeroRenderDescriptor *_pPrimitive;
    float _fMinX;
    float _fMaxX;
    float _fMinY;
    float _fMaxY;
    float _fMinZ;
    float _fMaxZ;
};

class CLightNode {
public:
    bool CollectSphere(CLightSegment **lplpOutSegments, int buffSize, int *lpOutNumSegments,
            const ZeroVector3 &kPosition, float fRadius);
    bool CollectSphere(ZeroList<CLightSegment *> &kSegments, const ZeroVector3 &kPosition, float fRadius);

    unsigned int _bAxisX : 1;
    unsigned int _bAxisZ : 1;
    unsigned int _bLeaf : 1;
    unsigned int _nSegments : 20;
    float _fPos;
    union {
        CLightNode *_apNodes[2];
        CLightSegment **_ppSegments;
    };
};

class CLightTree {
public:
    CLightTree();
    ~CLightTree();
    bool CollectSphere(CLightSegment **lplpOutSegments, int buffSize, int *lpOutNumSegments,
            const ZeroVector3 &kPosition, float fRadius);
    bool CollectSphere(ZeroList<CLightSegment *> &kSegments, const ZeroVector3 &kPosition, float fRadius);
    // pszFilename: "level.ltr" of the loaded pak, whose segments name render descriptors of that pak
    bool Load(const char *pszFilename);
    // Everything that was lit in the last frame is only in the sun again
    static void ClearSegments();
    static int GetMaxSegments();

    int _nSegments;
    CLightSegment *_pSegments;
    int _nNodes;
    CLightNode *_pNodes;
    CLightNode *_pRoot;
};

}  // namespace fswth
