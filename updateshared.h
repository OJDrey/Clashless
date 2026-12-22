#ifndef UPDATESHARED_H
#define UPDATESHARED_H

// Спільне для програми та помічника ClashlessUpdate.exe, який не використовує Qt.
#define RELEASE_PAGE "https://github.com/OJDrey/Clashless/releases/latest"

#ifdef _WIN32
#include <windows.h>

// Першу назву знає й інсталятор: cmake/Packaging.cmake.
constexpr const wchar_t *kRunningMutex = L"Global\\Clashless.Running";
constexpr const wchar_t *kUpdatingMutex = L"Global\\Clashless.Updating";

inline bool isMutexHeld(const wchar_t *name) {
    const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (mutex) CloseHandle(mutex);
    // Відмова в доступі означає, що м'ютекс створив інший користувач цього комп'ютера.
    return mutex || GetLastError() == ERROR_ACCESS_DENIED;
}
#endif

#endif // UPDATESHARED_H
