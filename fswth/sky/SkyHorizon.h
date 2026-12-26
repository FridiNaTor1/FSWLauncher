#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/managers/SceneManager.h"

namespace fswth {

class ZeroLight : public ZeroObject {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    ZeroLight(const ZeroLight &) = default;
    ZeroLight(const ZeroLightDescriptor &);
    virtual ~ZeroLight() = default;
    virtual ZeroUnknown *CreateClone() override;
    virtual void PostProcess(ZeroBaseNode *) override;
    virtual void SetProperties(const ZeroLightDescriptor &);
    virtual void SetProperties();
    const ZeroLightDescriptor &GetProperties() const;
    virtual void SetEnable(bool);
    virtual bool GetEnable();
    virtual void SetActive(ZeroVideo *, bool);
    virtual void SetActive(bool);
    virtual bool GetActive();
    ZeroLight &operator=(const ZeroLight &) = default;

    ZeroLightDescriptor desc;
    static ZeroRttiInfo rtti;
};

void Init_Sky();
void Build_Sky();
void Import_Sky(const char *name);
const char *Import_SkyFile();
void Export_Sky(const char *name);
const char *Export_SkyFile();
void Load_Sky(const char *name);
const char *Load_SkyFile();
void Close_Sky();
void Draw_Sky(bool bOnlyGlow = false);  // of the port: only the alpha is wanted

extern char envBitmapName[32];
extern ZeroSurface *envTexture;
extern ZeroLight *Sun_Light;
extern char skyName[16];
extern ZeroVector3 Sun_Vector;

}  // namespace fswth
