#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroHash.h"

namespace fswth {

enum TRegistryType : int {
    eRegInt, eRegFloat, eRegASCIIString, eRegUnicodeString, eRegBool, ePtrString, eRegUpdateFunction,
    eRegVisibleFunction, eRegCallback, eRegRenderFunction,
};

class CUIDataRegistry {
public:
    enum : int {
        NO_ENTRIES = 200, NO_ENTRIES512 = 512, NO_ENTRIES1024 = 1024, NO_ENTRIES2048 = 2048,
    };

    static CUIDataRegistry &Get();
    static void Init();
    void UIRegisterInt(CRC, const int *);
    void UIRegisterInt(const char *string, const int *data);
    const int *GetInt(CRC);
    const int *GetInt(const char *string);
    void UIRegisterFloat(CRC, const float *);
    void UIRegisterFloat(const char *string, const float *data);
    const float *GetFloat(CRC);
    const float *GetFloat(const char *string);
    void UIRegisterString(CRC, char *);
    void UIRegisterString(const char *string, char *data);
    char *GetString(CRC);
    char *GetString(const char *string);
    void UIRegisterUnicodeString(CRC, const wchar *);
    void UIRegisterUnicodeString(const char *string, const wchar *data);
    const wchar *GetUnicodeString(CRC);
    const wchar *GetUnicodeString(const char *string);
    void CleanUnicodeStrings();
    void UIRegisterPtrUnicodeString(CRC, wchar **);
    void UIRegisterPtrUnicodeString(const char *string, wchar **data);
    wchar **GetPtrUnicodeString(CRC);
    wchar **GetPtrUnicodeString(const char *string);
    void UIRegisterBool(CRC, bool *);
    void UIRegisterBool(const char *string, bool *data);
    bool *GetBool(CRC);
    bool *GetBool(const char *string);
    void UIRegisterUpdateCallback(CRC, void (*)(unsigned int, CUIControl *, bool, unsigned int));
    void UIRegisterUpdateCallback(const char *string, void (*data)(unsigned int, CUIControl *, bool, unsigned int));
    void (*GetUpdateCallback(CRC))(unsigned int, CUIControl *, bool, unsigned int);
    void (*GetUpdateCallback(const char *string))(unsigned int, CUIControl *, bool, unsigned int);
    void UIRegisterCallback(CRC, void (*)());
    void UIRegisterCallback(const char *string, void (*data)());
    void (*GetCallback(CRC))();
    void (*GetCallback(const char *string))();
    void UIRegisterVisibleCallback(CRC, bool (*)(unsigned int, CUIControl *));
    void UIRegisterVisibleCallback(const char *string, bool (*data)(unsigned int, CUIControl *));
    bool (*GetVisibleCallback(CRC))(unsigned int, CUIControl *);
    bool (*GetVisibleCallback(const char *string))(unsigned int, CUIControl *);
    void UIRegisterRenderCallback(CRC, void (*)(CUIControl *, ZeroMatrix &, ZeroCamera *, float));
    void UIRegisterRenderCallback(const char *string, void (*data)(CUIControl *, ZeroMatrix &, ZeroCamera *, float));
    void (*GetRenderCallback(CRC))(CUIControl *, ZeroMatrix &, ZeroCamera *, float);
    void (*GetRenderCallback(const char *string))(CUIControl *, ZeroMatrix &, ZeroCamera *, float);
    CUIDataRegistry();
    ~CUIDataRegistry();
    void CleanUp();

    ZeroHashMap<CRC,int const *,ZeroDoNothingHash<CRC> > _dataRegistry;
    ZeroHashMap<CRC,float const *,ZeroDoNothingHash<CRC> > _floatRegistry;
    ZeroHashMap<CRC,char *,ZeroDoNothingHash<CRC> > _stringRegistry;
    ZeroHashMap<CRC,bool *,ZeroDoNothingHash<CRC> > _boolRegistry;
    ZeroHashMap<CRC,const wchar *,ZeroDoNothingHash<CRC> > _unicodeStringRegistry;
    ZeroHashMap<CRC,wchar **,ZeroDoNothingHash<CRC> > _ptrStringRegistry;
    ZeroHashMap<CRC,void (*)(unsigned int,CUIControl *,bool,unsigned int),ZeroDoNothingHash<CRC> > _updateCallbackRegistry;
    ZeroHashMap<CRC,bool (*)(unsigned int,CUIControl *),ZeroDoNothingHash<CRC> > _visibleCallbackRegistry;
    ZeroHashMap<CRC,void (*)(void),ZeroDoNothingHash<CRC> > _callbackRegistry;
    ZeroHashMap<CRC,void (*)(CUIControl *,ZeroMatrix &,ZeroCamera *,float),ZeroDoNothingHash<CRC> > _renderCallbackRegistry;
    void *_pdata;
    void *_pFloatData;
    void *_pStringdata;
    void *_pUnicodeStringdata;
    void *_pBoolData;
    void *_pPtrStringData;
    void *_pUpdateCallbackData;
    void *_pVisibleCallbackData;
    void *_pCallbackData;
    void *_pRenderCallbackData;
    static CUIDataRegistry *s_dataregistry;
};

class CUIDataRegistryObj {
public:
    CUIDataRegistryObj(CRC, void *, TRegistryType);
};

}  // namespace fswth
