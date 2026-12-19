#include <windows.h>
#include <cstdint>
#include <cstring>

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

// Нативные функции GTA SA 1.0 US (Limit Adjuster сам перенаправляет их на новые пулы)
static auto CTxdStore_FindTxdSlot = reinterpret_cast<int(__cdecl*)(const char*)>(0x731850);
static auto CTxdStore_PushCurrentTxd = reinterpret_cast<void(__cdecl*)()>(0x7316A0);
static auto CTxdStore_SetCurrentTxd = reinterpret_cast<void(__cdecl*)(int)>(0x7319C0);
static auto CTxdStore_PopCurrentTxd = reinterpret_cast<void(__cdecl*)()>(0x7316B0);
static auto RwTextureRead = reinterpret_cast<RwTexture*(__cdecl*)(const char*, const char*)>(0x7F3AC0);
static auto RwTextureDestroy = reinterpret_cast<int(__cdecl*)(RwTexture*)>(0x7F3820);
static auto RwRasterLock = reinterpret_cast<std::uint8_t*(__cdecl*)(RwRaster*, std::uint8_t, std::int32_t)>(0x7FB2D0);
static auto RwRasterUnlock = reinterpret_cast<RwRaster*(__cdecl*)(RwRaster*)>(0x7FAEC0);
static auto GetFrameNodeName = reinterpret_cast<const char*(__cdecl*)(void*)>(0x72FB30);

// Глобальный указатель m_pSpecTex в CCustomCarEnvMapPipeline (Limit Adjuster его не перемещает)
static auto CCustomCarEnvMapPipeline_m_pSpecTex = reinterpret_cast<RwTexture**>(0xC02358);

static RwTexture* g_pSavedSpecTex = nullptr;
static bool g_bTxdProcessed = false;

static bool IsWheelFrame(void* frame) {
    if (!frame) return false;
    const char* name = GetFrameNodeName(frame);
    if (!name || !name[0]) return false;

    for (const char* p = name; *p; ++p) {
        if ((p[0] == 'w' || p[0] == 'W') &&
            (p[1] == 'h' || p[1] == 'H') &&
            (p[2] == 'e' || p[2] == 'E') &&
            (p[3] == 'e' || p[3] == 'E') &&
            (p[4] == 'l' || p[4] == 'L')) {
            return true;
        }
    }
    return false;
}

static void BlackoutCurrentTxdTexture(const char* texName) {
    RwTexture* tex = RwTextureRead(texName, nullptr);
    if (!tex) return;

    if (tex->raster && tex->raster->width > 0 && tex->raster->height > 0) {
        std::uint8_t* pixels = RwRasterLock(tex->raster, 0, 1 /* rwRASTERLOCKWRITE */);
        if (pixels) {
            int bytesPerPixel = tex->raster->depth / 8;
            if (bytesPerPixel > 0) {
                std::memset(pixels, 0, tex->raster->width * tex->raster->height * bytesPerPixel);
            }
            RwRasterUnlock(tex->raster);
        }
    }
    RwTextureDestroy(tex);
}

// Безопасная обработка vehicle.txd вне рендера кадра (в CGame::Process)
static void UpdateVehicleTxdSafe() {
    if (!g_pSavedSpecTex && *CCustomCarEnvMapPipeline_m_pSpecTex != nullptr) {
        g_pSavedSpecTex = *CCustomCarEnvMapPipeline_m_pSpecTex;
        g_pSavedSpecTex->refCount++;
    }

    if (g_bTxdProcessed && g_pSavedSpecTex) return;

    int slot = CTxdStore_FindTxdSlot("vehicle");
    if (slot == -1) return;

    CTxdStore_PushCurrentTxd();
    CTxdStore_SetCurrentTxd(slot);

    if (!g_pSavedSpecTex) {
        RwTexture* spec = RwTextureRead("vehiclespecdot64", nullptr);
        if (spec) {
            g_pSavedSpecTex = spec; // RwTextureRead уже добавил +1 к refCount
        }
    }

    if (!g_bTxdProcessed) {
        BlackoutCurrentTxdTexture("xvehicleenv128");
        BlackoutCurrentTxdTexture("vehicleenvmap128");
        g_bTxdProcessed = true;
    }

    CTxdStore_PopCurrentTxd();
}

// Хук 1: CGame::Process (0x53BEE0) — безопасная работа с TXD до начала отрисовки кадра
using CGame_Process_t = void(__cdecl*)();
static CGame_Process_t Orig_CGame_Process = nullptr;
static std::uint8_t g_origGameProcessBytes[6] = {};

static void __cdecl Hook_CGame_Process() {
    UpdateVehicleTxdSafe();
    Orig_CGame_Process();
}

// Хук 2: CCustomCarEnvMapPipeline::CustomPipeRenderCB (0x5D9900) — только переключение m_pSpecTex
using CustomPipeRenderCB_t = int(__cdecl*)(void* repEntry, void* object, std::uint8_t type, std::uint32_t flags);
static CustomPipeRenderCB_t Orig_CustomPipeRenderCB = nullptr;
static std::uint8_t g_origPipeBytes[6] = {};

static int __cdecl Hook_CustomPipeRenderCB(void* repEntry, void* object, std::uint8_t type, std::uint32_t flags) {
    // На случай если движок только что сам записал m_pSpecTex
    if (!g_pSavedSpecTex && *CCustomCarEnvMapPipeline_m_pSpecTex != nullptr) {
        g_pSavedSpecTex = *CCustomCarEnvMapPipeline_m_pSpecTex;
        g_pSavedSpecTex->refCount++;
    }

    bool isWheel = false;
    if (type == 1 && object) {
        auto* atomic = static_cast<RpAtomic*>(object);
        isWheel = IsWheelFrame(atomic->object.parent);
    }

    if (isWheel) {
        *CCustomCarEnvMapPipeline_m_pSpecTex = nullptr;
    } else if (g_pSavedSpecTex) {
        *CCustomCarEnvMapPipeline_m_pSpecTex = g_pSavedSpecTex;
    }

    int result = Orig_CustomPipeRenderCB(repEntry, object, type, flags);

    if (g_pSavedSpecTex) {
        *CCustomCarEnvMapPipeline_m_pSpecTex = g_pSavedSpecTex;
    }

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
        // Пролог 0x53BEE0 (CGame::Process): 55 8B EC 83 E4 F8 (6 байт)
        Orig_CGame_Process = reinterpret_cast<CGame_Process_t>(
            InstallHook(0x53BEE0, &Hook_CGame_Process, g_origGameProcessBytes, 6)
        );
        // Пролог 0x5D9900 (CCustomCarEnvMapPipeline::CustomPipeRenderCB): 55 8B EC 83 E4 F8 (6 байт)
        Orig_CustomPipeRenderCB = reinterpret_cast<CustomPipeRenderCB_t>(
            InstallHook(0x5D9900, &Hook_CustomPipeRenderCB, g_origPipeBytes, 6)
        );
    }

    ~loader() {
        RemoveHook(0x53BEE0, reinterpret_cast<void*>(Orig_CGame_Process), g_origGameProcessBytes, 6);
        RemoveHook(0x5D9900, reinterpret_cast<void*>(Orig_CustomPipeRenderCB), g_origPipeBytes, 6);
    }
} g_loader;
