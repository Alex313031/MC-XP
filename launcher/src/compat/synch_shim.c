/* Windows 7 only. The drawing library (Skia) imports WaitOnAddress and WakeByAddressSingle, which came with Windows 8. This stand-in is
 * loaded before it under the name it asks for. WaitOnAddress may return without a reason ("spurious wake-ups": callers check the value
 * again), so waiting a millisecond and returning is a correct, if plain, version of it, and waking has nothing left to do. */
#include <windows.h>
#include <string.h>

__declspec(dllexport) BOOL WINAPI WaitOnAddress(volatile VOID* address, PVOID compare, SIZE_T size, DWORD milliseconds) {
    if (memcmp((const void*)address, compare, size) == 0) Sleep(milliseconds == 0 ? 0 : 1);
    return TRUE;
}

__declspec(dllexport) VOID WINAPI WakeByAddressSingle(PVOID address) { (void)address; }
