#pragma once
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

template <typename T>
class CSoundList : public ZeroList<T> {
public:
    typedef typename ZeroList<T>::Node CNode;
    using ZeroList<T>::ZeroList;
};

}  // namespace fswth
