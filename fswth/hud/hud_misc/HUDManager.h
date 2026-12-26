#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace HUDManager {

void EarlySetup();
bool IsEarlySetup();
void Setup();
void SetupFinalize();
void FinalizeLoad();
void Cleanup();
void Update(float dt);
void Submit();
void SubmitCameraRelative();
void LoadSave(CBitStream *pStream, TLoadSavePass pass);
void InputDigitalEventCallback(InputEventDigital &Event);
void InputAnalogEventCallback(InputEventAnalog &Event);
void InputTickCallback(unsigned int dtMS);

}  // namespace HUDManager

}  // namespace fswth
