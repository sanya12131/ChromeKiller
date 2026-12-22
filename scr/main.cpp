#include <windows.h>
#include <cstdint>

template <typename T>
void WriteMemory(uintptr_t address, T value)
{
    DWORD oldProtect;
    void* addr = reinterpret_cast<void*>(address);

    if (VirtualProtect(addr, sizeof(T), PAGE_EXECUTE_READWRITE, &oldProtect))
    {
        *reinterpret_cast<T*>(addr) = value;
        VirtualProtect(addr, sizeof(T), oldProtect, &oldProtect);
    }
}

void ApplyPatches()
{
    // 1. Ветка проверки качества эффектов (g_fx.GetFxQuality() < 2):
    // меняем jl (0x7C) на jmp (0xEB), чтобы High и Very High шли по ветке Low/Medium без vehiclespecdot64
    if (*reinterpret_cast<uint8_t*>(0x5D9A8F) == 0x7C)
    {
        WriteMemory<uint8_t>(0x5D9A8F, 0xEB);
    }

    // 2. Оригинальный патч ChromeKiller (отключение стандартного envmap / хрома)
    if (*reinterpret_cast<uint8_t*>(0x5D9ABE) != 0)
    {
        WriteMemory<uint8_t>(0x5D9ABE, 0);
    }

    // 3. Обнуление глобального указателя на загруженную текстуру vehiclespecdot64 (m_gSpecMapTex)
    if (*reinterpret_cast<uintptr_t*>(0xC02DC4) != 0)
    {
        WriteMemory<uintptr_t>(0xC02DC4, 0);
    }
}

DWORD WINAPI MainThread(LPVOID)
{
    // Ждём полной инициализации D3D9 устройства игры
    while (*reinterpret_cast<uintptr_t*>(0xC97C28) == 0)
    {
        Sleep(50);
    }

    // Применяем патчи после запуска игры и проверяем, чтобы встроенные фиксы лаунчера их не откатили
    while (true)
    {
        ApplyPatches();
        Sleep(500);
    }

    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);
        ApplyPatches();
        CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr);
    }
    return TRUE;
}
