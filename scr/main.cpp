#include "plugin.h"
#include "CCustomCarEnvMapPipeline.h"
#include "CTxdStore.h"

using namespace plugin;

class CleanChromeKeepSpec {
public:
    static inline RwTexture* pOrigSpecTex = nullptr;

    static void BlackoutTextureRaster(RwTexDictionary* dict, const char* texName) {
        if (!dict) return;

        RwTexture* tex = RwTexDictionaryFindNamedTexture(dict, texName);
        if (!tex || !tex->raster) return;

        RwRaster* raster = tex->raster;
        int width = RwRasterGetWidth(raster);
        int height = RwRasterGetHeight(raster);
        int depth = RwRasterGetDepth(raster);

        RwUInt8* pixels = RwRasterLock(raster, 0, rwRASTERLOCKWRITE);
        if (pixels) {
            int bytesPerPixel = depth / 8;
            if (bytesPerPixel > 0) {
                memset(pixels, 0, width * height * bytesPerPixel);
            }
            RwRasterUnlock(raster);
        }
    }

    CleanChromeKeepSpec() {
        Events::initGameEvent += []() {
            int vehicleTxdSlot = CTxdStore::FindTxdSlot("vehicle");
            if (vehicleTxdSlot != -1) {
                RwTexDictionary* dict = CTxdStore::ms_pTxdPool->GetAt(vehicleTxdSlot)->m_pRwDictionary;
                if (dict) {
                    // Сохраняем ссылку на vehiclespecdot64 из vehicle.txd
                    RwTexture* spec = RwTexDictionaryFindNamedTexture(dict, "vehiclespecdot64");
                    if (spec) {
                        pOrigSpecTex = spec;
                        RwTextureAddRef(pOrigSpecTex);
                    }

                    // Заливаем чёрным растр текстур отражений в vehicle.txd, не ломая структуру словаря
                    BlackoutTextureRaster(dict, "xvehicleenv128");
                    BlackoutTextureRaster(dict, "vehicleenvmap128");
                }
            }
        };

        Events::vehicleRenderEvent += [](CVehicle* vehicle) {
            if (!vehicle) return;

            // Принудительно удерживаем vehiclespecdot64
            if (pOrigSpecTex && CCustomCarEnvMapPipeline::m_pSpecTex != pOrigSpecTex) {
                CCustomCarEnvMapPipeline::m_pSpecTex = pOrigSpecTex;
            }
        };

        Events::shutdownRwEvent += []() {
            if (pOrigSpecTex) {
                RwTextureDestroy(pOrigSpecTex);
                pOrigSpecTex = nullptr;
            }
        };
    }
} gCleanChromeKeepSpec;
