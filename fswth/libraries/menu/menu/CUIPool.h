#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CUIPool {
public:
    enum : int {
        DEFAULTSIZE = 32786,
    };

    CUIPool();
    ~CUIPool();
    void FreeMem(unsigned int num_bytes);
    void AssignMem(void *ptr, int size);
    void *GetMem(unsigned int num_bytes);
    bool BeingUsed();

    unsigned int _size;
    void *_pmem;
    unsigned int _used;
};

}  // namespace fswth
