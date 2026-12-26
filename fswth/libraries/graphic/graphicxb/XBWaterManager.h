#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/managers/occlusion.h"

namespace fswth {

struct XBWaterParms {
    ZeroVector4 uvscroll;
    ZeroColorValue specularColor;
    float specularMask;
    ZeroColorValue waterColors[2];
    ZeroVector4 sFreq;
    ZeroVector4 tFreq;
    ZeroVector4 waveSpeed;
    ZeroVector4 waveHeight;
    float distortionAmt;
    uint32_t dwFlags;
};

struct XBWaterElement {
    XBWaterParms parms;
    XBMaterial *lpMtl;
    bool bDirty;
    bool bInit;
    char lpszName[33];
};

class XBWaterManager {
public:
    ~XBWaterManager();
    static XBWaterManager &Get();
    void reset();
    void addMaterial(XBMaterial *lpMaterial);
    XBWaterElement *findElement(const XBMaterial *lpMaterial);
    XBWaterElement *findElement(CRC);
    uint32_t getNumElements();
    void update();
    void patchElements();
    void patchShaders();
    void setClipHeight(float);
    float getClipHeight();
    void enableReflections(bool);
    bool reflectionsEnabled();
    void setSpecularMask(float);
    float getSpecularMask();
    void dirtyElements();
    void cleanElements();
    void uninitElements();
    void commitElement(XBWaterElement *lpElement);
    const XBWaterElement *getElements();
    void animatePosition(const ZeroVector3 *lpPosIn, ZeroVector3 *lpPosOut);
    void addReflection();
    uint32_t getNumReflections();
    // Of the port: where in the picture that comes water is seen that mirrors the scene (managers/occlusion.h). Water without a
    // pixel in it isn't drawn
    void findWater();
    // Whether it left some out, and whether one of them shows the scene behind it: with a copy of the screen
    bool isLeftOut() const { return _bLeftOut; }
    bool showsBehind() const;
    XBWaterManager(const XBWaterManager &) = default;
    XBWaterManager();
    XBWaterManager &operator=(const XBWaterManager &) = default;

    XBWaterElement _elements[32];
    uint32_t _dwNumElements;
    float _clipHeight;
    float _specularMask;
    bool _bEnableReflections;
    ZeroVector4 _c_cosCoeff;
    ZeroVector4 _c_sinCoeff;
    ZeroVector4 _c_misc;
    ZeroVector4 _c_clip;
    XBWaterElement *_lpRecentElement;
    uint32_t _dwNumReflections;

private:
    // The calm water of a descriptor in the world: how high it reaches and the boxes around its parts, eight by eight of them.
    // Without them nobody knows where it is
    struct Surface {
        const ZeroRenderDescriptor *desc;
        const ZeroRenderCookie *cookie;
        ZeroMatrix world;
        float top;
        std::vector<occlusion::Bounds> parts;
    };
    const Surface &getSurface(const ZeroRenderItem &Item);
    static void measure(Surface &surface, const ZeroObject &object);
    std::vector<Surface> _surfaces;
    bool _bLeftOut = false;
};

extern ZeroVector4 g__sFreq;
extern ZeroVector4 g__tFreq;
extern ZeroVector4 g__waveSpeed;
extern ZeroVector4 g__misc;
extern ZeroVector4 g__sinCoeff;
extern ZeroVector4 g__waveHeight;

}  // namespace fswth
