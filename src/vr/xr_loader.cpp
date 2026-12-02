// Pseudo Scaler 86 - finding the OpenXR runtime.
//
// Windows: the active runtime (SteamVR, Virtual Desktop's VDXR, Oculus /
// Meta Link, WMR...) is named in the registry by a JSON manifest; the
// runtime library it points to is loaded directly and asked for
// xrGetInstanceProcAddr through the standard loader negotiation. This is
// what the Khronos loader does too, without API layers. XR_RUNTIME_JSON, if
// set, names the manifest instead.
// Android (Quest): the Khronos loader library is linked in.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "core/log.h"
#include "vr/xr_runtime.h"

#if defined(__ANDROID__)
extern "C" XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance instance, const char* name, PFN_xrVoidFunction* function);
#elif !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace vp::vr {

#if defined(_WIN32)

static std::string read_registry_runtime()
{
    HKEY key;
    std::string out;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Khronos\\OpenXR\\1", 0, KEY_READ | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
        char buf[2048];
        DWORD size = sizeof buf, type = 0;
        if (RegQueryValueExA(key, "ActiveRuntime", nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ)) {
            buf[std::min<DWORD>(size, sizeof buf - 1)] = 0;
            out = buf;
        }
        RegCloseKey(key);
    }
    return out;
}

// the string value of "key" in a small JSON file (no full parser needed)
static std::string json_string(const std::string& text, const char* key)
{
    const std::string k = std::string("\"") + key + "\"";
    size_t p = text.find(k);
    if (p == std::string::npos) return {};
    p = text.find(':', p + k.size());
    if (p == std::string::npos) return {};
    p = text.find('"', p);
    if (p == std::string::npos) return {};
    std::string v;
    for (size_t i = p + 1; i < text.size() && text[i] != '"'; ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            ++i;
            v += text[i] == 'n' ? '\n' : text[i];
        } else v += text[i];
    }
    return v;
}

PFN_xrGetInstanceProcAddr load_openxr(std::string& err)
{
    std::string manifest;
    if (const char* e = std::getenv("XR_RUNTIME_JSON")) manifest = e;
    if (manifest.empty()) manifest = read_registry_runtime();
    if (manifest.empty()) {
        err = "No OpenXR runtime is set up. Start SteamVR, Virtual Desktop (with its VDXR runtime) or Meta Quest Link and make it the active OpenXR runtime.";
        return nullptr;
    }
    std::ifstream f(manifest);
    if (!f) { err = "Cannot read the OpenXR runtime manifest " + manifest; return nullptr; }
    std::stringstream ss;
    ss << f.rdbuf();
    std::string lib = json_string(ss.str(), "library_path");
    if (lib.empty()) { err = "No library_path in " + manifest; return nullptr; }
    const bool absolute = (lib.size() > 1 && lib[1] == ':') || lib[0] == '\\' || lib[0] == '/';
    if (!absolute) {
        const size_t slash = manifest.find_last_of("\\/");
        if (slash != std::string::npos) lib = manifest.substr(0, slash + 1) + lib;
    }
    VP_INFO("OpenXR: runtime manifest %s -> %s", manifest.c_str(), lib.c_str());
    HMODULE h = LoadLibraryExA(lib.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!h) h = LoadLibraryA(lib.c_str());
    if (!h) { err = "Cannot load the OpenXR runtime " + lib; return nullptr; }
    auto negotiate = reinterpret_cast<PFN_xrNegotiateLoaderRuntimeInterface>(
        reinterpret_cast<void*>(GetProcAddress(h, "xrNegotiateLoaderRuntimeInterface")));
    if (!negotiate) { err = "The OpenXR runtime has no xrNegotiateLoaderRuntimeInterface"; return nullptr; }
    XrNegotiateLoaderInfo li{};
    li.structType = XR_LOADER_INTERFACE_STRUCT_LOADER_INFO;
    li.structVersion = XR_LOADER_INFO_STRUCT_VERSION;
    li.structSize = sizeof(XrNegotiateLoaderInfo);
    li.minInterfaceVersion = 1;
    li.maxInterfaceVersion = XR_CURRENT_LOADER_RUNTIME_VERSION;
    li.minApiVersion = XR_MAKE_VERSION(1, 0, 0);
    li.maxApiVersion = XR_MAKE_VERSION(1, 0x3ff, 0xfff);
    XrNegotiateRuntimeRequest rr{};
    rr.structType = XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST;
    rr.structVersion = XR_RUNTIME_INFO_STRUCT_VERSION;
    rr.structSize = sizeof(XrNegotiateRuntimeRequest);
    if (XR_FAILED(negotiate(&li, &rr)) || !rr.getInstanceProcAddr) {
        err = "The OpenXR runtime refused the loader negotiation";
        return nullptr;
    }
    return rr.getInstanceProcAddr;
}

#elif defined(__ANDROID__)

static void* g_vm = nullptr;
static void* g_activity = nullptr;
void set_android_context(void* vm, void* activity) { g_vm = vm; g_activity = activity; }

PFN_xrGetInstanceProcAddr load_openxr(std::string& err)
{
    PFN_xrInitializeLoaderKHR init = nullptr;
    xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", reinterpret_cast<PFN_xrVoidFunction*>(&init));
    if (init) {
        XrLoaderInitInfoAndroidKHR li{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
        li.applicationVM = g_vm;
        li.applicationContext = g_activity;
        if (XR_FAILED(init(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&li)))) {
            err = "xrInitializeLoaderKHR failed";
            return nullptr;
        }
    }
    return xrGetInstanceProcAddr;
}

#else

PFN_xrGetInstanceProcAddr load_openxr(std::string& err)
{
    void* h = dlopen("libopenxr_loader.so.1", RTLD_NOW);
    if (!h) h = dlopen("libopenxr_loader.so", RTLD_NOW);
    if (!h) { err = "libopenxr_loader not found"; return nullptr; }
    auto p = reinterpret_cast<PFN_xrGetInstanceProcAddr>(dlsym(h, "xrGetInstanceProcAddr"));
    if (!p) err = "xrGetInstanceProcAddr not found";
    return p;
}

#endif

} // namespace vp::vr
