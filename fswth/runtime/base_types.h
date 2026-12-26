#pragma once
// What every file of the game may use without including anything else.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>

namespace fswth {

using wchar = char16_t;  // the console's wchar_t; text files, saves and packets hold it

using HRESULT = int32_t;

template <typename T> class ZeroList;
template <typename T> class ZeroOnlineList;
template <typename T> class ZeroNode;
template <typename T, typename K> class ZeroTree;
template <typename K> class ZeroDoNothingHash;
template <typename K, typename V, typename H> class ZeroHashMap;
template <typename V, typename H> class ZeroHashSet;
template <typename T, int Step> class ZeroDynArray;
template <typename T, int Step> class ZeroDynArrayBig;
template <typename T> class ZeroArray;
template <typename T> class ZeroStack;
template <typename T, typename K> class ZeroHeap;
template <int N> class ZeroStrT;
template <int N> class ZeroWideStrT;
template <typename M> struct ZeroMsg;
template <typename C, typename M> class ZeroMsgHandler;
template <typename T, typename D> class ZeroCache;
template <typename T> class ZeroPoint;
template <typename T> class ZeroArea;
template <typename T> class ZeroConsoleVariable;
template <typename T> class ResourceLoader;
template <typename T> class InputArray;
template <typename T> class HUDArray;
template <typename T> class HUDCircularListNode;
template <typename T> class CSoundList;
template <typename T> class CAIAStar;
template <typename T> class CAIPathGraph;
template <typename T> class CAIGraphNode;
template <typename T> class CAIGraphNodeLink;
template <typename T> class CAIMemoryPool;

}  // namespace fswth
