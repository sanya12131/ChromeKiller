#include <windows.h>
#include <cstdint>
#include <cstring>

// Структуры RenderWare из gta_sa.exe (1.0 US)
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
    void* parent; // RwFrame* для RpAtomic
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

// Функции и глобальные адреса GTA SA 1.0 US
static auto CTxdStore_FindTxdSlot = reinterpret_cast<int(__cdecl*)(const char*)>(0x731850);
static auto CTxdStore_PushCurrentTxd = reinterpret_cast<void(__cdecl*)()>(0x7316A0);
static auto CTxdStore_SetCurrentTxd = reinterpret_cast<void(__cdecl*)(int)>(0x7319C0);
static auto CTxdStore_PopCurrentTxd = reinterpret_cast<void(__cdecl*)()>(0x7316B0);
static auto RwTextureRead = reinterpret_cast<RwTexture*(__cdecl*)(const char*, const char*)>(0x7F3AC0);
static auto RwTextureDestroy = reinterpret_cast<int(__cdecl*)(RwTexture*)>(0x7F3820);
static auto RwRasterLock = reinterpret_cast<std::uint8_t*(__cdecl*)(RwRaster*, std::uint8_t, std::int32_t)>(0x7FB2D0);
static auto RwRasterUnlock = reinterpret_cast<RwRaster*(__cdecl*)(RwRaster*)>(0x7FAEC0);
static auto GetFrameNodeName = reinterpret_cast<const char*(__cdecl*)(void*)>(0x72FB30);

// Глобальный указатель на текстуру спекуляра (vehiclespecdot64) в CCustomCarEnvMapPipeline
static RwTexture** CCustomCarEnvMapPipeline_m_pSpecTex = reinterpret_cast<RwTexture**>(0xC02358);

static RwTexture* g_pSavedSpecTex = nullptr;
static bool g_bTxdProcessed = false;

static bool IsWheelFrame(void* frame) {
    if (!frame) return false;
    const char* name = GetFrameNodeName(frame);
    if (!name || !name[0]) return false;

    // Проверяем без учёта регистра наличие "wheel" (wheel_lf_dummy, wheel_rf_dummy, wheel и т.д.)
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

static void BlackoutTextureInCurrentTxd(const char* texName) {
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

static void InitVehicleTextures() {
    int slot = CTxdStore_FindTxdSlot("vehicle");
    if (slot == -1) return;

    CTxdStore_PushCurrentTxd();
    CTxdStore_SetCurrentTxd(slot);

    // Сохраняем vehiclespecdot64 из vehicle.txd (+1 refCount, чтобы не выгружалась)
    if (!g_pSavedSpecTex) {
        g_pSavedSpecTex = RwTextureRead("vehiclespecdot64", nullptr);
    }

    // Убираем текстуру отражений в vehicle.txd, заливая её растр чёрным
    BlackoutTextureInCurrentTxd("xvehicleenv128");
    BlackoutTextureInCurrentTxd("vehicleenvmap128");

    CTxdStore_PopCurrentTxd();
    g_bTxdProcessed = true;
}

// Хук на CCustomCarEnvMapPipeline::CustomPipeRenderCB (0x5D9900)
// Срабатывает при отрисовке каждого RpAtomic транспорта (кузов, двери, колёса и т.д.)
using CustomPipeRenderCB_t = int(__cdecl*)(void* repEntry, void* object, std::uint8_t type, std::uint32_t flags);
static CustomPipeRenderCB_t Orig_CustomPipeRenderCB = nullptr;
static std::uint8_t g_origPipeBytes[6] = {};

static int __cdecl Hook_CustomPipeRenderCB(void* repEntry, void* object, std::uint8_t type, std::uint32_t flags) {
    if (!g_bTxdProcessed) {
        InitVehicleTextures();
    }

    bool isWheel = false;
    // type == 1 соответствует rpATOMIC
    if (type == 1 && object) {
        auto* atomic = static_cast<RpAtomic*>(object);
        isWheel = IsWheelFrame(atomic->object.parent);
    }

    if (isWheel) {
        // Исключение 2: на колёсах текстуры vehiclespecdot64 быть не должно
        *CCustomCarEnvMapPipeline_m_pSpecTex = nullptr;
    } else {
        // Принудительно удерживаем vehiclespecdot64 для остального транспорта
        // (если у авто/материала спекуляр не заложен, пайплайн сам пропустит его отрисовку)
        if (g_pSavedSpecTex && *CCustomCarEnvMapPipeline_m_pSpecTex != g_pSavedSpecTex) {
            *CCustomCarEnvMapPipeline_m_pSpecTex = g_pSavedSpecTex;
        }
    }

    int result = Orig_CustomPipeRenderCB(repEntry, object, type, flags);

    // После отрисовки колеса возвращаем указатель на место
    if (isWheel && g_pSavedSpecTex) {
        *CCustomCarEnvMapPipeline_m_pSpecTex = g_pSavedSpecTex;
    }

    return result;
}

struct loader {
    loader() {
        // Адрес CCustomCarEnvMapPipeline::CustomPipeRenderCB в 1.0 US: 0x5D9900
        // Пролог функции 0x5D9900:
        // 55          push ebp
        // 8B EC       mov ebp, esp
        // 83 E4 F8    and esp, -8
        // Итого 6 байт ровно по границе инструкций
        constexpr std::uintptr_t targetAddr = 0x5D9900;
        constexpr std::size_t patchLen = 6;
        DWORD oldVP;

        auto* trampoline = static_cast<std::uint8_t*>(
            VirtualAlloc(nullptr, patchLen + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)
        );
        if (!trampoline) return;

        std::memcpy(g_origPipeBytes, reinterpret_cast<void*>(targetAddr), patchLen);
        std::memcpy(trampoline, g_origPipeBytes, patchLen);

        trampoline[patchLen] = 0xE9;
        *reinterpret_cast<std::int32_t*>(trampoline + patchLen + 1) =
            static_cast<std::int32_t>((targetAddr + patchLen) - reinterpret_cast<std::uintptr_t>(trampoline + patchLen + 5));

        Orig_CustomPipeRenderCB = reinterpret_cast<CustomPipeRenderCB_t>(trampoline);

        VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, PAGE_EXECUTE_READWRITE, &oldVP);
        *reinterpret_cast<std::uint8_t*>(targetAddr) = 0xE9;
        *reinterpret_cast<std::int32_t*>(targetAddr + 1) =
            static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&Hook_CustomPipeRenderCB) - (targetAddr + 5));
        trampoline[patchLen] = 0xE9;
        *reinterpret_cast<std::uint8_t*>(targetAddr + 5) = 0x90; // NOP для 6-го байта
        VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, oldVP, &oldVP);
    }

    ~loader() {
        constexpr std::uintptr_t targetAddr = 0x5D9900;
        constexpr std::size_t patchLen = 6;

        if (Orig_CustomPipeRenderCB) {
            DWORD oldVP;
            VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, PAGE_EXECUTE_READWRITE, &oldVP);
            std::memcpy(reinterpret_cast<void*>(targetAddr), g_origPipeBytes, patchLen);
            VirtualProtect(reinterpret_cast<void*>(targetAddr), patchLen, oldVP, &oldVP);
            VirtualFree(reinterpret_cast<void*>(Orig_CustomPipeRenderCB), 0, MEM_RELEASE);
        }

        if (g_pSavedSpecTex) {
            RwTextureDestroy(g_pSavedSpecTex);
            g_pSavedSpecTex = nullptr;
        }
    }
} g_loader;
