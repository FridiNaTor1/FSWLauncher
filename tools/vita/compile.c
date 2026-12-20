// Development SELF only. The game consumes the resulting GXP files.
#include <psp2/kernel/modulemgr.h>
#include <psp2/shacccg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#define ROOT "ux0:data/FSW/shaders/"
unsigned int _newlib_heap_size_user = 32 * 1024 * 1024;

// All catalog stages are self-contained. Use newlib for the actual I/O.
static SceShaccCgSourceFile source;
static SceShaccCgSourceFile *open_source(const char *name, const SceShaccCgSourceLocation *from,
                                        const SceShaccCgCompileOptions *options, const char **error) {
    (void)options;
    if (from || strcmp(name, source.fileName)) {
        *error = "includes are not supported";
        return NULL;
    }
    return &source;
}

static int compile(FILE *log, const char *name, SceShaccCgTargetProfile profile) {
    char input[512], output[512];
    snprintf(input, sizeof input, ROOT "%s", name);
    snprintf(output, sizeof output, ROOT "%s.gxp", name);
    remove(output);
    SceShaccCgCompileOptions options;
    SceShaccCgCallbackList callbacks;
    sceShaccCgInitializeCompileOptions(&options);
    sceShaccCgInitializeCallbackList(&callbacks, SCE_SHACCCG_TRIVIAL);
    callbacks.openFile = open_source;
    FILE *fp = fopen(input, "rb");
    if (!fp) return 0;
    long size = fseek(fp, 0, SEEK_END) ? -1 : ftell(fp);
    rewind(fp);
    char *text = size > 0 ? malloc((size_t)size + 1) : NULL;
    int read_ok = text && fread(text, size, 1, fp) == 1;
    fclose(fp);
    if (!read_ok) {
        free(text);
        return 0;
    }
    text[size] = 0;
    source = (SceShaccCgSourceFile){input, text, (unsigned)size};
    options.mainSourceFile = input;
    options.targetProfile = profile;
    options.entryFunctionName = "main";
    options.useFastmath = 0;
    const SceShaccCgCompileOutput *result = sceShaccCgCompileProgram(&options, &callbacks, 0);
    if (!result) { free(text); return 0; }
    for (int i = 0; i < result->diagnosticCount; ++i) {
        const SceShaccCgDiagnosticMessage *d = result->diagnostics + i;
        fprintf(log, "%s:%u %s\n", name, d->location ? (unsigned)d->location->lineNumber : 0, d->message);
    }
    int ok = 0;
    if (result->programSize >= 4 && !memcmp(result->programData, "GXP\0", 4)) {
        FILE *file = fopen(output, "wb");
        if (file) {
            ok = fwrite(result->programData, result->programSize, 1, file) == 1;
            if (fclose(file)) ok = 0;
            if (!ok) remove(output);
        }
    }
    fprintf(log, "%s %u bytes %s\n", name, (unsigned)result->programSize, ok ? "ok" : "failed");
    fflush(log);
    sceShaccCgDestroyCompileOutput(result);
    free(text);
    return ok;
}

int main(void) {
    FILE *log = fopen(ROOT "compile.log", "w");
    if (!log) return 1;
    int status = sceKernelLoadStartModule("ur0:data/libshacccg.suprx", 0, NULL, 0, NULL, NULL);
    fprintf(log, "module %08x\n", status);
    fflush(log);
    if (status < 0) return 1;
    sceShaccCgSetDefaultAllocator(malloc, free);
    DIR *dir = opendir(ROOT);
    if (!dir) return 1;
    int count = 0, failures = 0;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        const char *ext = strrchr(entry->d_name, '.');
        if (!ext || (strcmp(ext, ".vp") && strcmp(ext, ".fp"))) continue;
        ++count;
        if (!compile(log, entry->d_name, ext[1] == 'v' ? SCE_SHACCCG_PROFILE_VP : SCE_SHACCCG_PROFILE_FP))
            ++failures;
    }
    closedir(dir);
    sceShaccCgReleaseCompiler();
    fprintf(log, "%d shaders, %d failures\n", count, failures);
    fclose(log);
    return !count || failures;
}
