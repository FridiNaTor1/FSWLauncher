#include "fswth/network/CLiveDownloadableContentHelper.h"

// STAND-IN: Xbox Live's offers of further missions. There is no such shop.
namespace fswth {

CLiveDownloadableContentHelper::CLiveDownloadableContentHelper() : _contentStatus(NONE_AVAILABLE), _hTask(nullptr) {
}

void CLiveDownloadableContentHelper::Reset() {
}

void CLiveDownloadableContentHelper::Check() {
}

void CLiveDownloadableContentHelper::Update() {
}

CLiveDownloadableContentHelper::STATUS CLiveDownloadableContentHelper::GetContentStatus() const {
    return _contentStatus;  // inlined
}

}  // namespace fswth
