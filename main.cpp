#include <android/log.h>
#include <dlfcn.h>
#include <link.h>

#include <cstdint>
#include <cstring>
#include <string_view>

#include "capi.h"

namespace {
constexpr char kTag[] = "OfflineCatalog";
constexpr char kVersion[] = "1.0.2";
constexpr int32_t kTimeoutMs = 3000;

// Addresses from bs-cordl 4503.0.0 for the verified ARM64 IL2CPP build.
constexpr uintptr_t kBeginWebRequest = 0x730229c;
constexpr uintptr_t kGetUrl = 0x7302c68;
constexpr uintptr_t kSetTimeoutMsec = 0x7303a34;
constexpr uintptr_t kCompleteView = 0x5e71884;
constexpr uintptr_t kFindChildComponent = 0x6f74a90;
constexpr uintptr_t kSetText = 0x6db0afc;
constexpr uintptr_t kTimeSpanFromSeconds = 0x60b5a44;
constexpr uintptr_t kStartupAgeTimeoutReturn = 0x638d8f0;
constexpr uintptr_t kInternetReachability = 0x6ef6fe4;
constexpr int32_t kNotReachable = 0;
constexpr size_t kContinueButtonOffset = 0x80;
constexpr size_t kRequiresInteractionOffset = 0xb0;
constexpr unsigned char kBuildId[] = {
    0xc4, 0xff, 0xe8, 0xfc, 0x89, 0x9e, 0x8d, 0x02, 0xcb, 0x96,
    0xef, 0xa9, 0x04, 0xf7, 0xb5, 0x1b, 0xf6, 0xdc, 0x2a, 0xc2
};

struct ModInfo {
    const char* id;
    const char* version;
    uint64_t versionLong;
};

struct UnityWebRequest;
struct UnityWebRequestAsyncOperation;
struct Il2CppString;
struct MethodInfo;
struct Il2CppClass;
struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;
struct Il2CppType;
struct ManagedType;

using BeginRequest = UnityWebRequestAsyncOperation* (*)(UnityWebRequest*, const MethodInfo*);
using GetUrl = Il2CppString* (*)(UnityWebRequest*, const MethodInfo*);
using SetTimeout = int32_t (*)(UnityWebRequest*, int32_t, const MethodInfo*);
using StringChars = const char16_t* (*)(Il2CppString*);
using StringLength = int32_t (*)(Il2CppString*);
using CompleteView = void (*)(void*, const MethodInfo*);
using GetObjectClass = Il2CppClass* (*)(void*);
using FindChildComponent = void* (*)(void*, ManagedType*, bool, const MethodInfo*);
using SetText = void (*)(void*, Il2CppString*, const MethodInfo*);
using TimeSpanFromSeconds = int64_t (*)(double, const MethodInfo*);
using GetInternetReachability = int32_t (*)(const MethodInfo*);

BeginRequest originalBegin;
GetUrl getUrl;
SetTimeout setTimeout;
StringChars stringChars;
StringLength stringLength;
CompleteView originalComplete;
GetObjectClass getObjectClass;
FindChildComponent findChildComponent;
SetText setText;
Il2CppString* (*newString)(const char*);
Il2CppClass* healthWarningClass;
ManagedType* textType;
TimeSpanFromSeconds originalFromSeconds;
GetInternetReachability getInternetReachability;
uintptr_t startupAgeTimeoutReturn;

constexpr bool isOptionalCatalog(std::u16string_view url) {
    const auto end = url.find_first_of(u"?#");
    url = url.substr(0, end);
    if (url.ends_with(u'/')) url.remove_suffix(1);
    return url == u"https://www.oculus.com/beat-saber/remote-assets/download/catalog.json"
        || url == u"https://www.oculus.com/beat-saber/remote-assets/download/catalog.hash";
}
static_assert(isOptionalCatalog(u"https://www.oculus.com/beat-saber/remote-assets/download/catalog.json/?key=value"));
static_assert(isOptionalCatalog(u"https://www.oculus.com/beat-saber/remote-assets/download/catalog.hash"));
static_assert(!isOptionalCatalog(u"https://www.oculus.com.example/beat-saber/remote-assets/download/catalog.json"));
static_assert(!isOptionalCatalog(u"https://www.oculus.com/beat-saber/remote-assets/download/catalog.json/extra"));
static_assert(!isOptionalCatalog(u"https://graph.oculus.com/v1.20/me"));

constexpr size_t alignNote(size_t size) {
    return (size + 3u) & ~size_t{3};
}

bool matchesBuild(const dl_phdr_info& info) {
    for (size_t i = 0; i < info.dlpi_phnum; ++i) {
        const auto& segment = info.dlpi_phdr[i];
        if (segment.p_type != PT_NOTE) continue;
        const auto* notes = reinterpret_cast<const unsigned char*>(info.dlpi_addr + segment.p_vaddr);
        size_t remaining = segment.p_filesz;
        while (remaining >= sizeof(ElfW(Nhdr))) {
            ElfW(Nhdr) note;
            std::memcpy(&note, notes, sizeof note);
            notes += sizeof note;
            remaining -= sizeof note;
            const size_t nameBytes = alignNote(note.n_namesz);
            const size_t descriptionBytes = alignNote(note.n_descsz);
            if (nameBytes > remaining || descriptionBytes > remaining - nameBytes) break;
            if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4
                && std::memcmp(notes, "GNU", 4) == 0) {
                return note.n_descsz == sizeof(kBuildId)
                    && std::memcmp(notes + nameBytes, kBuildId, sizeof(kBuildId)) == 0;
            }
            const size_t bodyBytes = nameBytes + descriptionBytes;
            notes += bodyBytes;
            remaining -= bodyBytes;
        }
    }
    return false;
}

UnityWebRequestAsyncOperation* beginWithCatalogTimeout(UnityWebRequest* request, const MethodInfo* method) {
    if (request) {
        Il2CppString* url = getUrl(request, nullptr);
        if (url && isOptionalCatalog({stringChars(url), static_cast<size_t>(stringLength(url))})) {
            const auto error = setTimeout(request, kTimeoutMs, nullptr);
            if (error == 0) {
                __android_log_print(ANDROID_LOG_INFO, kTag, "Set optional catalog timeout to %d ms", kTimeoutMs);
            } else {
                __android_log_print(ANDROID_LOG_WARN, kTag, "Unity rejected optional catalog timeout: %d", error);
            }
        }
    }
    return originalBegin(request, method);
}

int64_t timeSpanWithOfflineFallback(double seconds, const MethodInfo* method) {
    const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    // The managed request still uses its own cancellation and fallback logic.
    if (caller == startupAgeTimeoutReturn && seconds == 5.0
        && getInternetReachability(nullptr) == kNotReachable) {
        __android_log_print(ANDROID_LOG_INFO, kTag, "Using immediate startup fallback with no network connection");
        return originalFromSeconds(0.0, method);
    }
    return originalFromSeconds(seconds, method);
}

void installOfflineFallback(uintptr_t base) {
    startupAgeTimeoutReturn = base + kStartupAgeTimeoutReturn;
    getInternetReachability = reinterpret_cast<GetInternetReachability>(base + kInternetReachability);
    const auto result = flamingo_install_hook_no_name(reinterpret_cast<void*>(timeSpanWithOfflineFallback),
        reinterpret_cast<uint32_t*>(base + kTimeSpanFromSeconds), reinterpret_cast<void**>(&originalFromSeconds));
    __android_log_print(result.result == FLAMINGO_INSTALL_OK ? ANDROID_LOG_INFO : ANDROID_LOG_WARN,
        kTag, "Offline startup fallback hook installed: %d", result.result == FLAMINGO_INSTALL_OK);
}

void completeWithFeedback(void* view, const MethodInfo* method) {
    if (view && getObjectClass(view) == healthWarningClass) {
        const auto* fields = static_cast<const unsigned char*>(view);
        void* button;
        std::memcpy(&button, fields + kContinueButtonOffset, sizeof button);
        if (fields[kRequiresInteractionOffset] && button) {
            if (void* label = findChildComponent(button, textType, true, nullptr)) {
                setText(label, newString("Loading..."), nullptr);
                __android_log_print(ANDROID_LOG_INFO, kTag, "Acknowledged health warning Continue");
            }
        }
    }
    originalComplete(view, method);
}

void installContinueFeedback(uintptr_t base, void* il2cpp) {
    const auto getDomain = reinterpret_cast<Il2CppDomain* (*)()>(dlsym(il2cpp, "il2cpp_domain_get"));
    const auto getAssemblies = reinterpret_cast<const Il2CppAssembly** (*)(const Il2CppDomain*, size_t*)>(dlsym(il2cpp, "il2cpp_domain_get_assemblies"));
    const auto getImage = reinterpret_cast<const Il2CppImage* (*)(const Il2CppAssembly*)>(dlsym(il2cpp, "il2cpp_assembly_get_image"));
    const auto findClass = reinterpret_cast<Il2CppClass* (*)(const Il2CppImage*, const char*, const char*)>(dlsym(il2cpp, "il2cpp_class_from_name"));
    const auto getType = reinterpret_cast<const Il2CppType* (*)(Il2CppClass*)>(dlsym(il2cpp, "il2cpp_class_get_type"));
    const auto getTypeObject = reinterpret_cast<ManagedType* (*)(const Il2CppType*)>(dlsym(il2cpp, "il2cpp_type_get_object"));
    getObjectClass = reinterpret_cast<GetObjectClass>(dlsym(il2cpp, "il2cpp_object_get_class"));
    newString = reinterpret_cast<decltype(newString)>(dlsym(il2cpp, "il2cpp_string_new"));
    if (!getDomain || !getAssemblies || !getImage || !findClass || !getType || !getTypeObject || !getObjectClass || !newString) return;

    size_t count = 0;
    const auto* assemblies = getAssemblies(getDomain(), &count);
    Il2CppClass* labelClass = nullptr;
    for (size_t i = 0; i < count && (!healthWarningClass || !labelClass); ++i) {
        const auto* image = getImage(assemblies[i]);
        if (!healthWarningClass) healthWarningClass = findClass(image, "", "HealthWarningViewController");
        if (!labelClass) labelClass = findClass(image, "TMPro", "TMP_Text");
    }
    if (!healthWarningClass || !labelClass) return;

    textType = getTypeObject(getType(labelClass));
    if (!textType) return;
    findChildComponent = reinterpret_cast<FindChildComponent>(base + kFindChildComponent);
    setText = reinterpret_cast<SetText>(base + kSetText);
    const auto result = flamingo_install_hook_no_name(reinterpret_cast<void*>(completeWithFeedback),
        reinterpret_cast<uint32_t*>(base + kCompleteView), reinterpret_cast<void**>(&originalComplete));
    __android_log_print(result.result == FLAMINGO_INSTALL_OK ? ANDROID_LOG_INFO : ANDROID_LOG_WARN,
        kTag, "Continue feedback hook installed: %d", result.result == FLAMINGO_INSTALL_OK);
}
}

extern "C" __attribute__((visibility("default"))) void setup(ModInfo* info) {
    *info = {"OfflineCatalog", kVersion, 0};
}

extern "C" __attribute__((visibility("default"))) void late_load() {
    uintptr_t base = 0;
    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* data) {
        if (!std::string_view(info->dlpi_name).ends_with("/libil2cpp.so")) return 0;
        if (matchesBuild(*info)) *static_cast<uintptr_t*>(data) = info->dlpi_addr;
        return 1;
    }, &base);
    if (!base) {
        __android_log_print(ANDROID_LOG_WARN, kTag, "Unsupported IL2CPP build");
        return;
    }

    getUrl = reinterpret_cast<GetUrl>(base + kGetUrl);
    setTimeout = reinterpret_cast<SetTimeout>(base + kSetTimeoutMsec);
    void* il2cpp = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
    if (!il2cpp) {
        __android_log_print(ANDROID_LOG_WARN, kTag, "Could not access IL2CPP exports");
        return;
    }
    stringChars = reinterpret_cast<StringChars>(dlsym(il2cpp, "il2cpp_string_chars"));
    stringLength = reinterpret_cast<StringLength>(dlsym(il2cpp, "il2cpp_string_length"));
    installContinueFeedback(base, il2cpp);
    installOfflineFallback(base);
    dlclose(il2cpp);
    if (!stringChars || !stringLength) {
        __android_log_print(ANDROID_LOG_WARN, kTag, "IL2CPP string exports unavailable");
        return;
    }

    auto result = flamingo_install_hook_no_name(reinterpret_cast<void*>(beginWithCatalogTimeout),
        reinterpret_cast<uint32_t*>(base + kBeginWebRequest), reinterpret_cast<void**>(&originalBegin));
    if (result.result == FLAMINGO_INSTALL_OK) {
        __android_log_print(ANDROID_LOG_INFO, kTag, "Installed optional catalog timeout for Beat Saber 1.45.3_30054");
        return;
    }
    char error[192]{};
    flamingo_format_error(result.value.data, error, sizeof error);
    __android_log_print(ANDROID_LOG_WARN, kTag, "Hook installation failed: %s", error);
}
