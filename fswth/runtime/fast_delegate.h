#pragma once
// Bound member functions (the original uses Don Clugston's FastDelegate).
#include <functional>
#include <utility>

namespace fastdelegate {

template <typename... A>
class Delegate {
public:
    Delegate() {}
    template <typename X, typename Y>
    Delegate(Y *pThis, void (X::*pFunc)(A...)) : _Call([pThis, pFunc](A... a) { (pThis->*pFunc)(a...); }) {}
    Delegate(void (*pFunc)(A...)) {
        if (pFunc)
            _Call = pFunc;
    }
    void operator()(A... a) const { _Call(std::forward<A>(a)...); }
    explicit operator bool() const { return static_cast<bool>(_Call); }
    bool empty() const { return !_Call; }
    void clear() { _Call = nullptr; }

private:
    std::function<void(A...)> _Call;
};

template <typename R = void>
using FastDelegate0 = Delegate<>;
template <typename A, typename B, typename C, typename R = void>
using FastDelegate3 = Delegate<A, B, C>;

}  // namespace fastdelegate
