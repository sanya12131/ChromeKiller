#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cmath>

struct RwRaster {
    RwRaster* parent;
    std::uint8_t* cpPixels;
    std::uint8_t* palette;
    std::int32_t width, height, depth;
    std::int32_t stride;
    std::int16_t nOffsetX, nOffsetY;
    std::uint8_t cType;
    std::uint8_t cFlags;
    std::uint8_t privateFlags;
    std::uint8_t cFormat;
    std::uint8_t* originalPixels;
    std::int32_t originalWidth;
    std::int32_t originalHeight;
    std::int32_t originalStride;
};

struct RwTexture {
    RwRaster* raster;
    void* dict;
    void* lInDictionary[2];
    char name[32];
    char mask[32];
    std::uint32_t filterAddressing;
    std::int32_t refCount;
};

struct RwObject {
    std::uint8_t type;
    std::uint8_t subType;
    std::uint8_t flags;
    std::uint8_t privateFlags;
    void* parent;
};

struct RpAtomic {
    RwObject object;
    void* repEntry;
    void* geometry;
    float boundingSphere[4];
    float worldBoundingSphere[4];
    void* clump;
    void* inClumpLink[2];
    void* renderCallBack;
    void* interpolator;
    std::uint16_t renderFrame;
    std::uint16_t pad;
    void* llWorldSectorsInAtomic[2];
    void* pipeline;
};

// Нативные функции GTA SA 1.0 US
static auto CTxdStore_FindTxdSlot = reinterpret_cast<int(__cdecl*)(const char*)>(0x731850);
static auto CTxdStore_PushCurrentTxd = reinterpret_cast<void(__cdecl*)()>(0x7316A0);
static auto CTxdStore_SetCurrentTxd = reinterpret_cast<void(__cdecl*)(int)>(0x7319C0);
static auto CTxdStore_PopCurrentTxd = reinterpret_cast<void(__cdecl*)()>(0x7316B0);
static auto RwTextureRead = reinterpret_cast<RwTexture*(__cdecl*)(const char*, const char*)>(0x7F3AC0);
static auto RwTextureCreate = reinterpret_cast<RwTexture*(__cdecl*)(RwRaster*)>(0x7F37C0);
static auto RwTextureDestroy = reinterpret_cast<int(__cdecl*)(RwTexture*)>(0x7F3820);
static auto RwRasterCreate = reinterpret_cast<RwRaster*(__cdecl*)(std::int32_t, std::int32_t, std::int32_t, std::int32_t)>(0x7FB230);
static auto RwRasterLock = reinterpret_cast<std::uint8_t*(__cdecl*)(RwRaster*, std::uint8_t, std::int32_t)>(0x7FB2D0);
static auto RwRasterUnlock = reinterpret_cast<RwRaster*(__cdecl*)(RwRaster*)>(0x7FAEC0);
static auto GetFrameNodeName = reinterpret_cast<const char*(__cdecl*)(void*)>(0x72FB30);

static auto CCustomCarEnvMapPipeline_m_pSpecTex = reinterpret_cast<RwTexture**>(0xC02358);
static auto CStreaming_ms_memoryAvailable = reinterpret_cast<std::uint32_t*>(0x8A5A80);
static RwTexture* g_pFallbackSpecTex = nullptr;

static bool IsActualWheelFrame(void* frame) {
    if (!frame) return false;
    const char* name = GetFrameNodeName(frame);
    if (!name || !name[0]) return false;

    return (_stricmp(name, "wheel_lf_dummy") == 0 ||
            _stricmp(name, "wheel_rf_dummy") == 0 ||
            _stricmp(name, "wheel_lb_dummy") == 0 ||
            _stricmp(name, "wheel_rb_dummy") == 0 ||
            _stricmp(name, "wheel_lm_dummy") == 0 ||
            _stricmp(name, "wheel_rm_dummy") == 0 ||
            _stricmp(name, "wheel") == 0);
}

static RwTexture* CreateFallbackSpecTexture() {
    RwRaster* raster = RwRasterCreate(64, 64, 32, 4 | 0x0500);
    if (!raster) return nullptr;

    std::uint8_t* pixels = RwRasterLock(raster, 0, 1);
    if (pixels) {
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                float dx = (x - 31.5f) / 31.5f;
                float dy = (y - 31.5f) / 31.5f;
                float dist = std::sqrt(dx * dx + dy * dy);
                float intensity = (dist < 1.0f) ? std::pow(1.0f - dist, 2.5f) : 0.0f;
                std::uint8_t val = static_cast<std::uint8_t>(intensity * 255.0f);

                int idx = y * raster->stride + x * 4;
                pixels[idx + 0] = val;
                pixels[idx + 1] = val;
                pixels[idx + 2] = val;
                pixels[idx + 3] = val;
            }
        }
        RwRasterUnlock(raster);
    }

    RwTexture* tex = RwTextureCreate(raster);
    if (tex) {
        std::strncpy(tex->name, "vehiclespecdot64", 31);
        tex->name[31] = '\0';
        tex->filterAddressing = 0x1102;
    }
    return tex;
}

static RwTexture* ResolveValidSpecTexture() {
    RwTexture* current = *CCustomCarEnvMapPipeline_m_pSpecTex;
    if (current && current->raster) {
        return current;
    }

    int slot = CTxdStore_FindTxdSlot("vehicle");
    if (slot != -1) {
        CTxdStore_PushCurrentTxd();
        CTxdStore_SetCurrentTxd(slot);

        RwTexture* spec = RwTextureRead("vehiclespecdot64", nullptr);
        CTxdStore_PopCurrentTxd();

        if (spec && spec->raster) {
            *CCustomCarEnvMapPipeline_m_pSpecTex = spec;
            return spec;
        }
        if (spec) {
            RwTextureDestroy(spec);
        }
    }

    if (!g_pFallbackSpecTex) {
        g_pFallbackSpecTex = CreateFallbackSpecTexture();
    }
    if (g_pFallbackSpecTex && g_pFallbackSpecTex->raster) {
        *CCustomCarEnvMapPipeline_m_pSpecTex = g_pFallbackSpecTex;
        return g_pFallbackSpecTex;
    }

    return nullptr;
}

// Расширяем внутренние пулы CCustomCarEnvMapPipeline (в 8 раз от стока),
// которые стандартный Open Limit Adjuster в лаунчере не затрагивает
static void PatchCarEnvMapPools() {
    // 0x5DA08C: push 4096 (0x1000) -> EnvMapPipeMatDataPool
    // 0x5DA0CD: push 1024 (0x400)  -> EnvMapPipeAtmDataPool
    const std::uintptr_t matPoolSizeAddr = 0x5DA08D;
    const std::uintptr_t atmPoolSizeAddr = 0x5DA0CE;

    DWORD oldVP;
    if (*reinterpret_cast<std::uint32_t*>(matPoolSizeAddr) == 4096) {
        VirtualProtect(reinterpret_cast<void*>(matPoolSizeAddr), 4, PAGE_EXECUTE_READWRITE, &oldVP);
        *reinterpret_cast<std::uint32_t*>(matPoolSizeAddr) = 32768;
        VirtualProtect(reinterpret_cast<void*>(matPoolSizeAddr), 4, oldVP, &oldVP);
    }

    if (*reinterpret_cast<std::uint32_t*>(atmPoolSizeAddr) == 1024) {
        VirtualProtect(reinterpret_cast<void*>(atmPoolSizeAddr), 4, PAGE_EXECUTE_READWRITE, &oldVP);
        *reinterpret_cast<std::uint32_t*>(atmPoolSizeAddr) = 8192;
        VirtualProtect(reinterpret_cast<void*>(atmPoolSizeAddr), 4, oldVP, &oldVP);
    }
}

using CGame_Process_t = void(__cdecl*)();
static CGame_Process_t Orig_CGame_Process = nullptr;
static std::uint8_t g_origGameProcessBytes[6] = {};

static void __cdecl Hook_CGame_Process() {
    // Держим буфер стриминга не ниже 1024 МБ в обход перезаписываемого .ini лаунчера
    constexpr std::uint32_t kMinStreamingMem = 1024u * 1024u * 1024u;
    if (*CStreaming_ms_memoryAvailable < kMinStreamingMem) {
        *CStreaming_ms_memoryAvailable = kMinStreamingMem;
    }

    ResolveValidSpecTexture();
    Orig_CGame_Process();
}

using CustomPipeRenderCB_t = int(__cdecl*)(void* repEntry, void* object, std::uint8_t type, std::uint32_t flags);
static CustomPipeRenderCB_t Orig_CustomPipeRenderCB = nullptr;
static std::uint8_t g_origPipeBytes[6] = {};

static int __cdecl Hook_CustomPipeRenderCB(void* repEntry, void* object, std::uint8_t type, std::uint32_t flags) {
    bool isWheel = false;
    if (type == 1 && object) {
        auto* atomic = static_cast<RpAtomic*>(object);
        isWheel = IsActualWheelFrame(atomic->object.parent);
    }

    RwTexture* prevTex = *CCustomCarEnvMapPipeline_m_pSpecTex;

    if (isWheel) {
        *CCustomCarEnvMapPipeline_m_pSpecTex = nullptr;
    } else if (!prevTex || !prevTex->raster) {
        *CCustomCarEnvMapPipeline_m_pSpecTex = ResolveValidSpecTexture();
    }

    int result = Orig_CustomPipeRenderCB(repEntry, object, type, flags);

    *CCustomCarEnvMapPipeline_m_pSpecTex = prevTex;
    return result;
}

static void* InstallHook(std::uintptr_t targetAddr, void* hookFunc, std::uint8_t* savedBytes, std::size_t patchLen) {
    auto* trampoline = static_cast<std::uint8_t*>(
        VirtualAlloc(nullptr, patchLen + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)
    );
    if (!trampoline) return nullptr;

    std::memcpy(savedBytes, reinterpret_cast<void*>(targetAddr), patchLen);
    std::memcpy(trampoline, savedBytes, patchLen);

    trampoline[patchLen] = 0xE9;
    *reinterpret_cast<std::int32_t*>(trampoline + patchLen + 1) =
        static_cast<std::int32_t>((targetAddr + patchLen) - reinterpret_cast<std::uintptr_t>(trampoline + patchLen + 5));

    DWORD oldVP;
    VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, PAGE_EXECUTE_READWRITE, &oldVP);
    *reinterpret_cast<std::uint8_t*>(targetAddr) = 0xE9;
    *reinterpret_cast<std::int32_t*>(targetAddr + 1) =
        static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(hookFunc) - (targetAddr + 5));
    for (std::size_t i = 5; i < patchLen; ++i) {
        *reinterpret_cast<std::uint8_t*>(targetAddr + i) = 0x90;
    }
    VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, oldVP, &oldVP);

    return trampoline;
}

static void RemoveHook(std::uintptr_t targetAddr, void* trampoline, const std::uint8_t* savedBytes, std::size_t patchLen) {
    if (!trampoline) return;
    DWORD oldVP;
    VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, PAGE_EXECUTE_READWRITE, &oldVP);
    std::memcpy(reinterpret_cast<void*>(targetAddr), savedBytes, patchLen);
    VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, oldVP, &oldVP);
    VirtualFree(trampoline, 0, MEM_RELEASE);
}

struct loader {
    loader() {
        PatchCarEnvMapPools();

        Orig_CGame_Process = reinterpret_cast<CGame_Process_t>(
            InstallHook(0x53BEE0, &Hook_CGame_Process, g_origGameProcessBytes, 6)
        );
        Orig_CustomPipeRenderCB = reinterpret_cast<CustomPipeRenderCB_t>(
            InstallHook(0x5D9900, &Hook_CustomPipeRenderCB, g_origPipeBytes, 6)
        );
    }

    ~loader() {
        RemoveHook(0x53BEE0, reinterpret_cast<void*>(Orig_CGame_Process), g_origGameProcessBytes, 6);
        RemoveHook(0x5D9900, reinterpret_cast<void*>(Orig_CustomPipeRenderCB), g_origPipeBytes, 6);

        if (g_pFallbackSpecTex) {
if (*CCustomCarEnvMapPipeline_m_pSpecTex == g_pFallbackSpecTex) {
*CCustomCarEnvMapPipeline_m_pSpecTex = nullptr;
}
RwTextureDestroy(g_pFallbackSpecTex);
g_pFallbackSpecTex = nullptr;
}
}
} g_loader;
