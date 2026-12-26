#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"

namespace fswth {

class ZeroBucket {
public:
    struct BucketKey {
        uint32_t _Key;
        short _Index;
        // Of the port: at last the order in which they came. With the original's sort alone two sheets of smoke at one distance
        // change places whenever something else enters or leaves the picture
        uint16_t _nCame;
        uint64_t _Order;  // of those with the same key, 0: any
        bool operator<(const BucketKey &other) const {
            if (_Key != other._Key)
                return _Key < other._Key;
            return _Order != other._Order ? _Order < other._Order : _nCame < other._nCame;
        }
    };
    typedef ZeroDynArray<ZeroRenderItem,512> BucketItems;
    typedef ZeroDynArray<short,512> BucketFreeList;
    typedef ZeroDynArray<ZeroBucket::BucketKey,256> BucketKeys;

    void SetCapacity(short);
    void Clear(bool bFlush);
    ZeroRenderItem &Add(uint32_t Key, uint64_t Order = 0);
    void Remove(short i);
    short GetCount();
    void Sort();
    uint32_t GetKey(short);
    ZeroRenderItem &operator[](short);
    static void FlushItems();
    static void ResetItems();
    void QuickSort(short l, short r);
    void InsertSort(short l, short r);

    ZeroDynArray<ZeroBucket::BucketKey,256> _Keys;
    uint16_t _nCame = 0;  // since the last Clear
    bool _bCallbacks = false;  // something in it draws itself (ZeroVideo::SubmitCallback)
    // Of all buckets. While two threads draw (XBTwoLists) it stays where it is, and what is in it as well
    static ZeroDynArray<ZeroRenderItem,512> s_Items;
    static ZeroDynArray<short,512> s_Free;
};

}  // namespace fswth
