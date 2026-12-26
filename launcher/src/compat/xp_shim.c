/* Windows XP x64 only. The drawing libraries are made to import "fxkrnl32.dll" in place of kernel32 (src/ui/xp.cpp changes the name in the
 * copy it loads): everything is passed on to kernel32 (xp_shim.def), except the four functions XP does not have, written here. */
#include <windows.h>

/* One thread runs the function, the others wait. The word holds 0 (not yet), 1 (running) or the result's context with bit 1 set. */
BOOL WINAPI xpInitOnceExecuteOnce(PVOID* once, BOOL(WINAPI* run)(PVOID, PVOID, PVOID*), PVOID parameter, PVOID* context) {
    for (;;) {
        ULONG_PTR state = (ULONG_PTR)InterlockedCompareExchangePointer(once, (PVOID)1, NULL);
        if (state == 0) {
            PVOID value = NULL;
            if (!run(once, parameter, &value)) {
                InterlockedExchangePointer(once, NULL);
                return FALSE;
            }
            InterlockedExchangePointer(once, (PVOID)((ULONG_PTR)value | 2));
            if (context != NULL) *context = value;
            return TRUE;
        }
        if (state != 1) {
            if (context != NULL) *context = (PVOID)(state & ~(ULONG_PTR)3);
            return TRUE;
        }
        Sleep(0);
    }
}

void WINAPI xpAcquireSRWLockExclusive(PVOID* lock) {
    while (InterlockedCompareExchangePointer(lock, (PVOID)1, NULL) != NULL) Sleep(0);
}

void WINAPI xpReleaseSRWLockExclusive(PVOID* lock) { InterlockedExchangePointer(lock, NULL); }

BOOL WINAPI xpInitializeCriticalSectionEx(LPCRITICAL_SECTION section, DWORD spin, DWORD flags) {
    (void)flags;
    return InitializeCriticalSectionAndSpinCount(section, spin);
}
