#pragma once
// A vector that a scene and its frozen views share. Reading is free on any thread, a copy is a pointer, and the owner's
// first change after a copy gets it a vector of its own.
#include <algorithm>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace fsw::scene {

template<class T>
class SharedVector {
public:
    SharedVector() = default;
    SharedVector(std::initializer_list<T> v) : m(std::make_shared<std::vector<T>>(v)) {}
    SharedVector& operator=(std::initializer_list<T> v) { return *this = std::vector<T>(v); }
    SharedVector& operator=(std::vector<T> v) {
        m = std::make_shared<std::vector<T>>(std::move(v));
        return *this;
    }
    bool same(const SharedVector& o) const { return m == o.m; }  // the very same vector, not only equal elements
    bool operator==(const std::vector<T>& v) const { return std::equal(begin(), end(), v.begin(), v.end()); }
    bool operator==(const SharedVector& o) const { return same(o) || std::equal(begin(), end(), o.begin(), o.end()); }

    size_t size() const { return m ? m->size() : 0; }
    bool empty() const { return size() == 0; }
    const T* data() const { return m ? m->data() : nullptr; }
    const T* begin() const { return data(); }
    const T* end() const { return data() + size(); }
    const T& operator[](size_t i) const { return (*m)[i]; }
    // for (T& v : vector): the owner's loop may write, so a shared vector becomes its own here
    T* begin() { return m ? edit().data() : nullptr; }
    T* end() { return begin() + size(); }

    std::vector<T>& edit() {
        if (!m) m = std::make_shared<std::vector<T>>();
        else if (m.use_count() > 1) m = std::make_shared<std::vector<T>>(*m);
        return *m;
    }
    void clear() { m.reset(); }
    void assign(size_t n, const T& v) { *this = std::vector<T>(n, v); }
    void resize(size_t n) { edit().resize(n); }
    void push_back(const T& v) { edit().push_back(v); }
    T& emplace_back() { return edit().emplace_back(); }

private:
    std::shared_ptr<std::vector<T>> m;
};

}  // namespace fsw::scene
