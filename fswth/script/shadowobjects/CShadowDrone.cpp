#include "fswth/script/shadowobjects/CShadowDrone.h"


namespace fswth {

CShadowDrone::CShadowDrone() {
    CShadowDrone::ClearData();
}

CShadowDrone::CShadowDrone(int iID) : CShadowSoldier(iID) {
    CShadowDrone::ClearData();
}

void CShadowDrone::ClearData() {
    CShadowSoldier::ClearData();
    _objectType = SHADOW_DRONE;
}

void CShadowDrone::Update(float fElapsedTime) {
    CShadowSoldier::Update(fElapsedTime);
}

void CShadowDrone::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CShadowSoldier::LoadSave(pStream, pass);
}

CShadowDrone::~CShadowDrone() {

}

}  // namespace fswth
