#include <windows.h>

void DisableVehicleSpecular()
{
    DWORD oldProtect;
    void* addr = reinterpret_cast<void*>(0x5D9ABE);

    if (VirtualProtect(addr, 1, PAGE_EXECUTE_READWRITE, &oldProtect))
    {
        *reinterpret_cast<BYTE*>(addr) = 0;
        VirtualProtect(addr, 1, oldProtect, &oldProtect);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);
        DisableVehicleSpecular();
    }
    return TRUE;
}
