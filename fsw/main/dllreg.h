#pragma once
// The chapter DLL seam. The original loads one SN Systems relocatable DLL per level (RunLevel 0x16d170: GetDLLToLoad
// 0x16cff8 -> "chapdlls/<name>.rel" from FSW.BLT; sndata.bin over .sndata, snInitDllSystem 0x43e540, snDllLoaded
// 0x43e5c0 links it against the main program's SNR2 table and runs its static constructors; FreeLevel 0x16dc58 undoes
// it by reloading the main program's .data / .sdata from fsw*.bin, zeroing .bss / .sbss and re-running the main
// program's static constructors, redo_ctors 0x16db68). A DLL hooks into the game only through its static
// constructors: script factories (CObjectFactoryT<CScript, CScriptDescriptor, X> nodes on
// CBaseFactoryT<CScript, CScriptDescriptor>::_List, keyed by CalcStrCRC of the script name) and script actions
// (RegisterScriptAction<Class>(&Class::Method, CalcStrCRC("Class::Method"))). Nothing in a DLL is called on unload.
//
// Native code cannot load MIPS DLLs, so each DLL's code is ported as a native module compiled into the runtime and
// registered here under the DLL's file name. LoadChapterDLL(name) does what snDllLoaded does for the game: it runs
// the module's constructors (`ctors`, in the order of the DLL's .ctors table) once per level load. FreeChapterDLL
// does FreeLevel's part: the registrations go away (`dtors` undoes them in reverse order; the original gets the same
// effect by restoring the main program's data). sndata.bin is not read: it is the SN linker's symbol table, which
// native linking replaces.
//
// shell.rel (index -1, the front end run) holds only DNAS (libdnas2, BSAFE, SSL; its one entry the ELF calls is
// DoTheDNASThing through the relocated jal at 0x1c44bc in MB_DNASAuthenticateCallback). DNAS is cut from the port, so
// shell.rel is registered as cut: LoadChapterDLL returns without loading anything.
#include <string>
#include <vector>

struct NativeModule {
    const char* dllName;        // file name as GetDLLToLoad builds it, without the folder ("training.rel")
    const char* moduleName;     // the DLL header's module path (+0x14), for logs
    bool cut;                   // never loaded (DNAS)
    std::vector<void (*)()> ctors;  // the DLL's static constructors, in .ctors order
    std::vector<void (*)()> dtors;  // undo, run in reverse at FreeChapterDLL
};

// The registry: every module the runtime knows. Later tasks fill training / chapter1..6 ctors.
std::vector<NativeModule>& NativeModules();
// "chapdlls/training.rel" -> its module (case-insensitive, folder ignored); null when unknown.
NativeModule* FindNativeModule(const char* path);
enum class DllLoad { Loaded, Cut, Unknown };
DllLoad LoadChapterDLL(const char* path);
void FreeChapterDLL();
const NativeModule* LoadedChapterDLL();
