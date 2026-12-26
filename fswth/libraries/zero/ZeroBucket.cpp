#include "fswth/libraries/zero/ZeroBucket.h"

#include <utility>

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"

namespace fswth {

ZeroDynArray<ZeroRenderItem,512> ZeroBucket::s_Items;
ZeroDynArray<short,512> ZeroBucket::s_Free;

void ZeroBucket::QuickSort(short l, short r) {
    for (;;) {
        BucketKey *k = _Keys.GetData();
        const auto m = static_cast<short>((r + l) / 2);
        if (k[m] < k[l])
            std::swap(k[l], k[m]);
        if (k[r] < k[l])
            std::swap(k[l], k[r]);
        if (k[r] < k[m])
            std::swap(k[m], k[r]);
        const BucketKey pivot = k[m];
        std::swap(k[m], k[r - 1]);
        short i = l;
        auto j = static_cast<short>(r - 1);
        for (;;) {
            do
                i++;
            while (k[i] < pivot);
            do
                j--;
            while (pivot < k[j]);
            if (j <= i)
                break;
            std::swap(k[i], k[j]);
        }
        std::swap(k[i], k[r - 1]);
        if (j - l > 4)
            QuickSort(l, j);
        l = static_cast<short>(i + 1);
        if (r - l <= 4)
            return;
    }
}

void ZeroBucket::InsertSort(short l, short r) {
    BucketKey *k = _Keys.GetData();
    for (short n = l; n < r; n++) {
        const BucketKey key = k[n + 1];
        short i = n;
        for (; i >= l && key < k[i]; i--)
            k[i + 1] = k[i];
        k[i + 1] = key;
    }
}

void ZeroBucket::Sort() {
    const auto last = static_cast<short>(_Keys.GetCount() - 1);
    if (last > 4)
        QuickSort(0, last);
    InsertSort(0, last);
}

void ZeroBucket::Clear(bool bFlush) {
    if (!bFlush && !XBTwoLists::IsSplit())
        for (short i = 0; i < _Keys.GetCount(); i++)
            s_Free.Add(_Keys[i]._Index);
    // The original also gives the memory back here; the capacity is kept instead.
    _Keys._Count = 0;
    _nCame = 0;
    _bCallbacks = false;
}

// Of the port: this one isn't drawn after all
void ZeroBucket::Remove(short i) {
    s_Free.Add(_Keys[i]._Index);
    const auto last = static_cast<short>(_Keys.GetCount() - 1);
    for (; i < last; i++)
        _Keys[i] = _Keys[static_cast<short>(i + 1)];
    _Keys.SetCount(last);
}

// The memory stays here as well: each picture has about as many. What is in it is an earlier item's, all who submit one set it
// up completely.
void ZeroBucket::ResetItems() {
    if (XBTwoLists::IsSplit())
        return;
    s_Items._Count = 0;
    s_Free._Count = 0;
}

void ZeroBucket::SetCapacity(short capacity) {
    _Keys.SetCapacity(capacity);  // inlined
}

short ZeroBucket::GetCount() {
    return _Keys.GetCount();  // inlined
}

uint32_t ZeroBucket::GetKey(short i) {
    return _Keys[i]._Key;  // inlined
}

ZeroRenderItem &ZeroBucket::operator[](short i) {
    return s_Items[_Keys[i]._Index];  // inlined
}

void ZeroBucket::FlushItems() {
    s_Items.SetCount(0);  // inlined
    s_Free.SetCount(0);
}

ZeroRenderItem &ZeroBucket::Add(uint32_t Key, uint64_t Order) {
    const short key = _Keys.AddEmpty();
    short item;
    if (s_Free.GetCount() == 0) {
        if (s_Items.GetCount() == s_Items.GetCapacity())
            XBTwoLists::Settle();
        item = s_Items.AddEmpty();
    } else {
        const auto last = static_cast<short>(s_Free.GetCount() - 1);
        item = s_Free[last];
        s_Free.SetCount(last);
    }
    _Keys[key]._Key = Key;
    _Keys[key]._Index = item;
    _Keys[key]._nCame = _nCame++;
    _Keys[key]._Order = Order;
    return s_Items[item];
}

}  // namespace fswth
