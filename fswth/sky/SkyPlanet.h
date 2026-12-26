#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CSkyPlanetEnvironment {
public:
    ~CSkyPlanetEnvironment();
    static CSkyPlanetEnvironment &Get();
    char *getTextureName(unsigned int);
    float getAzim();
    float getElev();
    float getPitch();
    float getYaw();
    float getRoll();
    float getAngularSize();
    ZeroMesh *getMesh();
    XBVertexShader *getVertexShader();
    XBShader *getShader();
    XBCustomMaterial *getMaterial();
    ZeroRenderDescriptor *getDescriptor();
    ZeroObject *getObject();
    void setTextureName(const char *, unsigned int);
    void setAzim(float);
    void setElev(float);
    void setPitch(float);
    void setYaw(float);
    void setRoll(float);
    void setAngularSize(float);
    void setMesh(ZeroMesh *);
    void setVertexShader(XBVertexShader *);
    void setShader(XBShader *);
    void setMaterial(XBCustomMaterial *);
    void setDescriptor(ZeroRenderDescriptor *);
    void setObject(ZeroObject *);
    CSkyPlanetEnvironment(const CSkyPlanetEnvironment &) = default;
    CSkyPlanetEnvironment();
    void setString(char *lpszDest, const char *lpszSrc, unsigned int len);
    CSkyPlanetEnvironment &operator=(const CSkyPlanetEnvironment &) = default;

    char _lpszTextureNames[3][33];
    float _azim;
    float _elev;
    float _pitch;
    float _yaw;
    float _roll;
    float _angularSize;
    ZeroObject *_lpObj;
    ZeroMesh *_lpMesh;
    XBVertexShader *_lpVertexShader;
    XBShader *_lpShader;
    XBCustomMaterial *_lpMaterial;
    ZeroRenderDescriptor *_lpDesc;
};

class SkyPlanet {
public:
    static void Init();
    static void Build();
    static void Close();
    static void Submit(ZeroCamera *lpCamera);
};

void ProcessPlanetInfo(FScope *fScope);
void SavePlanetInfo(ZeroFile &file);

}  // namespace fswth
