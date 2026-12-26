#include "fswth/script/shadowobjects/CShadowCommander.h"


namespace fswth {

CShadowCommander::CShadowCommander() {
    CShadowCommander::ClearData();
}

CShadowCommander::CShadowCommander(int iID) : CShadowSoldier(iID) {
    CShadowCommander::ClearData();
}

void CShadowCommander::ClearData() {
    CShadowSoldier::ClearData();
    _objectType = SHADOW_COMMANDER;
}

void CShadowCommander::Update(float fElapsedTime) {
    CShadowSoldier::Update(fElapsedTime);
}

void CShadowCommander::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CShadowSoldier::LoadSave(pStream, pass);
}

CShadowCommander::~CShadowCommander() {

}

}  // namespace fswth
