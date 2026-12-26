#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"

#include <type_traits>
#include <initializer_list>

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

CUIDataRegistry *CUIDataRegistry::s_dataregistry;
[[maybe_unused]] static int count;

template <typename M>
static void *InitRegistry(M &registry, unsigned int entries) {
    const unsigned int bytes = M::QueryMemSize(entries);
    void *pMemory = ::operator new(bytes);
    registry.Init(pMemory, entries);
    return pMemory;
}

template <typename M>
static auto FindEntry(M &registry, CRC key) -> std::remove_reference_t<decltype(*registry.Find(key))> {
    auto *pEntry = registry.Find(key);
    return pEntry ? *pEntry : nullptr;
}

CUIDataRegistry &CUIDataRegistry::Get() {
    if (!s_dataregistry)
        Init();
    return *s_dataregistry;
}

void CUIDataRegistry::Init() {
    delete s_dataregistry;
    s_dataregistry = new CUIDataRegistry;
}

CUIDataRegistry::CUIDataRegistry() {
    _pdata = InitRegistry(_dataRegistry, NO_ENTRIES);
    _pFloatData = InitRegistry(_floatRegistry, NO_ENTRIES);
    _pStringdata = InitRegistry(_stringRegistry, NO_ENTRIES);
    _pUnicodeStringdata = InitRegistry(_unicodeStringRegistry, NO_ENTRIES2048);
    _pBoolData = InitRegistry(_boolRegistry, NO_ENTRIES);
    _pPtrStringData = InitRegistry(_ptrStringRegistry, NO_ENTRIES);
    _pUpdateCallbackData = InitRegistry(_updateCallbackRegistry, NO_ENTRIES);
    _pVisibleCallbackData = InitRegistry(_visibleCallbackRegistry, NO_ENTRIES);
    _pCallbackData = InitRegistry(_callbackRegistry, NO_ENTRIES);
    _pRenderCallbackData = InitRegistry(_renderCallbackRegistry, NO_ENTRIES);
}

CUIDataRegistry::~CUIDataRegistry() {
    CleanUp();
}

void CUIDataRegistry::CleanUp() {
    for (void **ppData : {&_pdata, &_pFloatData, &_pStringdata, &_pUnicodeStringdata, &_pBoolData, &_pPtrStringData,
                 &_pUpdateCallbackData, &_pVisibleCallbackData, &_pCallbackData, &_pRenderCallbackData}) {
        ::operator delete(*ppData);
        *ppData = nullptr;
    }
    _dataRegistry.Cleanup();
    _floatRegistry.Cleanup();
    _stringRegistry.Cleanup();
    _unicodeStringRegistry.Cleanup();
    _boolRegistry.Cleanup();
    _ptrStringRegistry.Cleanup();
    _updateCallbackRegistry.Cleanup();
    _visibleCallbackRegistry.Cleanup();
    _callbackRegistry.Cleanup();
    _renderCallbackRegistry.Cleanup();
}

void CUIDataRegistry::CleanUnicodeStrings() {
    _unicodeStringRegistry.RemoveAll();
}

void CUIDataRegistry::UIRegisterInt(CRC key, const int *data) {
    _dataRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterInt(const char *string, const int *data) {
    UIRegisterInt(CRC(string), data);
}

const int *CUIDataRegistry::GetInt(CRC key) {
    return FindEntry(_dataRegistry, key);
}

const int *CUIDataRegistry::GetInt(const char *string) {
    return GetInt(CRC(string));
}

void CUIDataRegistry::UIRegisterFloat(CRC key, const float *data) {
    _floatRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterFloat(const char *string, const float *data) {
    UIRegisterFloat(CRC(string), data);
}

const float *CUIDataRegistry::GetFloat(CRC key) {
    return FindEntry(_floatRegistry, key);
}

const float *CUIDataRegistry::GetFloat(const char *string) {
    return GetFloat(CRC(string));
}

void CUIDataRegistry::UIRegisterString(CRC key, char *data) {
    _stringRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterString(const char *string, char *data) {
    UIRegisterString(CRC(string), data);
}

char *CUIDataRegistry::GetString(CRC key) {
    return FindEntry(_stringRegistry, key);
}

char *CUIDataRegistry::GetString(const char *string) {
    return GetString(CRC(string));
}

void CUIDataRegistry::UIRegisterUnicodeString(CRC key, const wchar *data) {
    _unicodeStringRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterUnicodeString(const char *string, const wchar *data) {
    UIRegisterUnicodeString(CRC(string), data);
}

const wchar *CUIDataRegistry::GetUnicodeString(CRC key) {
    return FindEntry(_unicodeStringRegistry, key);
}

const wchar *CUIDataRegistry::GetUnicodeString(const char *string) {
    return GetUnicodeString(CRC(string));
}

void CUIDataRegistry::UIRegisterPtrUnicodeString(CRC key, wchar **data) {
    _ptrStringRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterPtrUnicodeString(const char *string, wchar **data) {
    UIRegisterPtrUnicodeString(CRC(string), data);
}

wchar **CUIDataRegistry::GetPtrUnicodeString(CRC key) {
    return FindEntry(_ptrStringRegistry, key);
}

wchar **CUIDataRegistry::GetPtrUnicodeString(const char *string) {
    return GetPtrUnicodeString(CRC(string));
}

void CUIDataRegistry::UIRegisterBool(CRC key, bool *data) {
    _boolRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterBool(const char *string, bool *data) {
    UIRegisterBool(CRC(string), data);
}

bool *CUIDataRegistry::GetBool(CRC key) {
    return FindEntry(_boolRegistry, key);
}

bool *CUIDataRegistry::GetBool(const char *string) {
    return GetBool(CRC(string));
}

void CUIDataRegistry::UIRegisterUpdateCallback(CRC key, void (*data)(unsigned int, CUIControl *, bool, unsigned int)) {
    _updateCallbackRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterUpdateCallback(const char *string, void (*data)(unsigned int, CUIControl *, bool, unsigned int)) {
    UIRegisterUpdateCallback(CRC(string), data);
}

void (*CUIDataRegistry::GetUpdateCallback(CRC key))(unsigned int, CUIControl *, bool, unsigned int) {
    return FindEntry(_updateCallbackRegistry, key);
}

void (*CUIDataRegistry::GetUpdateCallback(const char *string))(unsigned int, CUIControl *, bool, unsigned int) {
    return GetUpdateCallback(CRC(string));
}

void CUIDataRegistry::UIRegisterVisibleCallback(CRC key, bool (*data)(unsigned int, CUIControl *)) {
    _visibleCallbackRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterVisibleCallback(const char *string, bool (*data)(unsigned int, CUIControl *)) {
    UIRegisterVisibleCallback(CRC(string), data);
}

bool (*CUIDataRegistry::GetVisibleCallback(CRC key))(unsigned int, CUIControl *) {
    return FindEntry(_visibleCallbackRegistry, key);
}

bool (*CUIDataRegistry::GetVisibleCallback(const char *string))(unsigned int, CUIControl *) {
    return GetVisibleCallback(CRC(string));
}

void CUIDataRegistry::UIRegisterCallback(CRC key, void (*data)()) {
    _callbackRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterCallback(const char *string, void (*data)()) {
    UIRegisterCallback(CRC(string), data);
}

void (*CUIDataRegistry::GetCallback(CRC key))() {
    return FindEntry(_callbackRegistry, key);
}

void (*CUIDataRegistry::GetCallback(const char *string))() {
    return GetCallback(CRC(string));
}

void CUIDataRegistry::UIRegisterRenderCallback(CRC key, void (*data)(CUIControl *, ZeroMatrix &, ZeroCamera *, float)) {
    _renderCallbackRegistry.Insert(key, data);
}

void CUIDataRegistry::UIRegisterRenderCallback(const char *string, void (*data)(CUIControl *, ZeroMatrix &, ZeroCamera *, float)) {
    UIRegisterRenderCallback(CRC(string), data);
}

void (*CUIDataRegistry::GetRenderCallback(CRC key))(CUIControl *, ZeroMatrix &, ZeroCamera *, float) {
    return FindEntry(_renderCallbackRegistry, key);
}

void (*CUIDataRegistry::GetRenderCallback(const char *string))(CUIControl *, ZeroMatrix &, ZeroCamera *, float) {
    return GetRenderCallback(CRC(string));
}

CUIDataRegistryObj::CUIDataRegistryObj(CRC name, void *pObj, TRegistryType type) {
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    switch (type) {
    case eRegInt:
        registry.UIRegisterInt(name, static_cast<int *>(pObj));
        break;
    case eRegFloat:
        registry.UIRegisterFloat(name, static_cast<float *>(pObj));
        break;
    case eRegASCIIString:
        registry.UIRegisterString(name, static_cast<char *>(pObj));
        break;
    case eRegUnicodeString:
        registry.UIRegisterUnicodeString(name, static_cast<wchar *>(pObj));
        break;
    case eRegBool:
        registry.UIRegisterBool(name, static_cast<bool *>(pObj));
        break;
    case ePtrString:
        registry.UIRegisterPtrUnicodeString(name, static_cast<wchar **>(pObj));
        break;
    case eRegUpdateFunction:
        registry.UIRegisterUpdateCallback(name, reinterpret_cast<void (*)(unsigned int, CUIControl *, bool, unsigned int)>(pObj));
        break;
    case eRegVisibleFunction:
        registry.UIRegisterVisibleCallback(name, reinterpret_cast<bool (*)(unsigned int, CUIControl *)>(pObj));
        break;
    case eRegCallback:
        registry.UIRegisterCallback(name, reinterpret_cast<void (*)()>(pObj));
        break;
    case eRegRenderFunction:
        registry.UIRegisterRenderCallback(name, reinterpret_cast<void (*)(CUIControl *, ZeroMatrix &, ZeroCamera *, float)>(pObj));
        break;
    }
}

}  // namespace fswth
