#include "fswth/script/debugmenu/CCoreDataFrame.h"

namespace fswth {

CCoreDataFrame::CCoreDataFrame() : _pSelectedCore(nullptr) {}

CCoreDataFrame::~CCoreDataFrame() {}

// Only the box: what the original wrote into it is empty in the build (the three functions below). Our own table of the
// chosen man is in runtime/debug_menu.cpp.
void CCoreDataFrame::Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    CFrame::Render(pCamera, mParentMatrix);
}

void CCoreDataFrame::Update(float fElapsedTime) {}

void CCoreDataFrame::HandleKeyEvent(InputKeyEvent &Event) {}

void CCoreDataFrame::SetCore(CCore *pCore) {
    _pSelectedCore = pCore;  // inlined
}

CCore *CCoreDataFrame::GetCore() {
    return _pSelectedCore;  // inlined
}

void CCoreDataFrame::RenderCivilianCore(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {}

void CCoreDataFrame::RenderVehicleCore(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {}

void CCoreDataFrame::RenderSoldierCore(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {}

}  // namespace fswth
