// The pictures' pack inside the program (ui/map_pictures.h): 40 MB as it is in the file, paged in only while a picture
// is built. In the game's program alone, so that the tools and tests don't carry it. On Android it is a file of the
// package (android/build.py stores it as it is, so it is paged in too): a library in the package has it once per ABI.
#include "runtime/map_pack.h"

#ifdef __ANDROID__
#include <SDL_system.h>
#include <android/asset_manager_jni.h>

namespace fsw {
std::span<const uint8_t> MapPack() {
    static const std::span<const uint8_t> pack = [] {
        auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
        if (!env) return std::span<const uint8_t>();  // a program of a shell, without a package (FSW_LEVEL_CYCLER)
        auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
        const jclass type = env->GetObjectClass(activity);
        const jobject manager = env->CallObjectMethod(activity, env->GetMethodID(type, "getAssets", "()Landroid/content/res/AssetManager;"));
        env->NewGlobalRef(manager);  // the asset stays open, and its manager with it
        AAsset* file = AAssetManager_open(AAssetManager_fromJava(env, manager), "maps.pack", AASSET_MODE_BUFFER);
        env->DeleteLocalRef(manager);
        env->DeleteLocalRef(type);
        env->DeleteLocalRef(activity);
        const void* data = file ? AAsset_getBuffer(file) : nullptr;
        return data ? std::span(static_cast<const uint8_t*>(data), size_t(AAsset_getLength64(file))) : std::span<const uint8_t>();
    }();
    return pack;
}
}  // namespace fsw
#else
#if defined(__APPLE__)
#define FSW_SYMBOL(name) "_" name
__asm__(".section __TEXT,__const\n"
#elif defined(_WIN32)
#define FSW_SYMBOL(name) name
__asm__(".section .rdata,\"dr\"\n"
#else
#define FSW_SYMBOL(name) name
__asm__(".section .rodata\n"
#endif
        ".balign 16\n"
        ".globl " FSW_SYMBOL("fsw_map_pack") "\n" FSW_SYMBOL("fsw_map_pack") ":\n"
        ".incbin \"" FSW_MAP_PACK "\"\n"
        ".globl " FSW_SYMBOL("fsw_map_pack_end") "\n" FSW_SYMBOL("fsw_map_pack_end") ":\n"
        ".byte 0\n"
#if defined(__APPLE__)
        ".text\n"
#else
        ".section .text\n"
#endif
);
extern "C" const unsigned char fsw_map_pack[], fsw_map_pack_end[];

namespace fsw {
std::span<const uint8_t> MapPack() { return {fsw_map_pack, size_t(fsw_map_pack_end - fsw_map_pack)}; }
}  // namespace fsw
#endif
