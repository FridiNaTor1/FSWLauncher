#include "fswth/libraries/menu/menu/CUIPool.h"

namespace fswth {

CUIPool::CUIPool() {
    _size = 0;
    _pmem = nullptr;
    _used = 0;
}

CUIPool::~CUIPool() {
    _pmem = nullptr;
    _size = 0;
    _used = 0;
}

void CUIPool::FreeMem(unsigned int num_bytes) {
    _used -= num_bytes;
}

void CUIPool::AssignMem(void *ptr, int size) {
    _pmem = ptr;
    _size = ptr ? size : 0;
    _used = 0;
}

void *CUIPool::GetMem(unsigned int num_bytes) {
    const unsigned int used = _used + ((num_bytes + 15) & ~15u);
    if (_size <= used)
        return nullptr;
    void *pMem = static_cast<char *>(_pmem) + _used;
    _used = used;
    return pMem;
}

bool CUIPool::BeingUsed() {
    return _used != 0;
}

}  // namespace fswth
