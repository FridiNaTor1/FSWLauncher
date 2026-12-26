#pragma once
#include "fswth/fwd.h"

namespace fswth {

// Binary heap with the largest key on top. Of equal keys the one pushed later comes out first.
template <typename T, typename K>
class ZeroHeap {
public:
    struct RECORD {
        K key;
        T obj;
    };

    ZeroHeap(int size, K maxKey) : count(0), maxcount(size), pool(new RECORD[size + 1]()) { pool[0].key = maxKey; }
    ZeroHeap(const ZeroHeap &) = delete;
    ZeroHeap &operator=(const ZeroHeap &) = delete;
    ~ZeroHeap() { delete[] pool; }
    void Flush() { count = 0; }
    K MaxValue() const { return pool[1].key; }
    K Value(int i) const { return pool[i].key; }
    int GetCount() const { return count; }
    int GetMaxSize() const { return maxcount; }
    T operator[](int i) { return pool[i].obj; }
    void Push(const T &obj, K key) {
        int i = ++count;
        for (; pool[i >> 1].key <= key && i > 1; i >>= 1)
            pool[i] = pool[i >> 1];
        pool[i].key = key;
        pool[i].obj = obj;
    }
    void Pop() {
        RECORD moved = pool[count--];
        int i = 1;
        while (i <= count >> 1) {
            int child = i * 2;
            if (child < count && pool[child].key < pool[child + 1].key)
                child++;
            if (pool[child].key <= moved.key)
                break;
            pool[i] = pool[child];
            i = child;
        }
        pool[i] = moved;
    }

    int count;
    int maxcount;
    RECORD *pool;
};

}  // namespace fswth
