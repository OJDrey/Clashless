// Помічник оновлення. Інсталятор не може замінити файли програми, доки вона працює, тому помічник
// чекає на її закриття, запускає інсталятор без запитань і за потреби знову відкриває програму.
// Аргументи: номер процесу програми, інсталятор, його SHA-256, тека програми, позначка спроби, версія, restart або quiet, мова (uk або en; без неї uk).
#include "updateshared.h"
#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>
#include <string>

namespace {

bool english = false;

// Переклади програми лежать у ній самій, тому короткі тексти помічника тут обома мовами.
const wchar_t *text(const wchar_t *ukrainian, const wchar_t *translated) {
    return english ? translated : ukrainian;
}

const wchar_t *title() {
    return text(L"Оновлення Clashless", L"Clashless update");
}

// Чекає на завершення процесу, не заморожуючи вікна.
bool waitFor(HANDLE process, DWORD timeout) {
    const ULONGLONG end = GetTickCount64() + timeout;
    for (;;) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);

        const ULONGLONG now = GetTickCount64();
        const DWORD left = timeout == INFINITE ? INFINITE : now < end ? static_cast<DWORD>(end - now) : 0;
        const DWORD result = MsgWaitForMultipleObjects(1, &process, FALSE, left, QS_ALLINPUT);
        if (result != WAIT_OBJECT_0 + 1) return result == WAIT_OBJECT_0;
    }
}

std::wstring sha256(HANDLE file) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    UCHAR digest[32] = {};
    static UCHAR buffer[1 << 16];
    DWORD count = 0;
    BOOL read = FALSE;

    bool ok = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0
        && BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
    while (ok && (read = ReadFile(file, buffer, sizeof buffer, &count, nullptr)) && count > 0)
        ok = BCryptHashData(hash, buffer, count, 0) >= 0;
    ok = ok && read && BCryptFinishHash(hash, digest, sizeof digest, 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!ok) return std::wstring();

    std::wstring text;
    for (const UCHAR byte : digest) {
        text += L"0123456789abcdef"[byte >> 4];
        text += L"0123456789abcdef"[byte & 15];
    }
    return text;
}

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    // Закриття цього вікна не зупинило б інсталятор, тому воно зникає лише після встановлення.
    return message == WM_CLOSE ? 0 : DefWindowProcW(window, message, wParam, lParam);
}

HWND showProgress(HINSTANCE instance, const std::wstring &message) {
    const INITCOMMONCONTROLSEX controls = {sizeof controls, ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);

    WNDCLASSEXW type = {};
    type.cbSize = sizeof type;
    type.lpfnWndProc = windowProcedure;
    type.hInstance = instance;
    type.hIcon = LoadIconW(instance, L"IDI_ICON1");
    type.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    type.lpszClassName = L"ClashlessUpdate";
    RegisterClassExW(&type);

    const int dpi = static_cast<int>(GetDpiForSystem());
    const auto scaled = [dpi](int value) { return MulDiv(value, dpi, 96); };
    RECT frame = {0, 0, scaled(420), scaled(124)};
    AdjustWindowRect(&frame, WS_CAPTION, FALSE);
    const int width = frame.right - frame.left;
    const int height = frame.bottom - frame.top;
    const HWND window = CreateWindowExW(0, type.lpszClassName, title(), WS_CAPTION,
                                        (GetSystemMetrics(SM_CXSCREEN) - width) / 2, (GetSystemMetrics(SM_CYSCREEN) - height) / 2,
                                        width, height, nullptr, nullptr, instance, nullptr);

    const HWND label = CreateWindowExW(0, L"STATIC", message.c_str(), WS_CHILD | WS_VISIBLE,
                                       scaled(20), scaled(18), scaled(380), scaled(56), window, nullptr, instance, nullptr);
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof metrics;
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0);
    SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(CreateFontIndirectW(&metrics.lfMessageFont)), TRUE);

    const HWND bar = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
                                     scaled(20), scaled(88), scaled(380), scaled(14), window, nullptr, instance, nullptr);
    SendMessageW(bar, PBM_SETMARQUEE, TRUE, 0);

    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);
    UpdateWindow(window);
    return window;
}

enum class Result { Installed, Declined, Failed };

Result install(HWND window, const std::wstring &installer, const std::wstring &directory) {
    // Права адміністратора просить сам інсталятор. Тека має бути останньою і без лапок: так її читає NSIS.
    const std::wstring parameters = L"/S /D=" + directory;
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = window;
    info.lpFile = installer.c_str();
    info.lpParameters = parameters.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) return GetLastError() == ERROR_CANCELLED ? Result::Declined : Result::Failed;
    if (!info.hProcess) return Result::Failed;

    DWORD code = 1;
    waitFor(info.hProcess, INFINITE);
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return code == 0 ? Result::Installed : Result::Failed;
}

void warn(const std::wstring &message) {
    MessageBoxW(nullptr, message.c_str(), title(), MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
}

}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    int count = 0;
    wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments || (count != 8 && count != 9)) return 1;

    const DWORD processId = wcstoul(arguments[1], nullptr, 10);
    const std::wstring installer = arguments[2];
    const std::wstring hash = arguments[3];
    const std::wstring directory = arguments[4];
    const std::wstring attempt = arguments[5];
    const std::wstring version = arguments[6];
    const bool restart = std::wstring(arguments[7]) == L"restart";
    english = count == 9 && std::wstring(arguments[8]) == L"en";
    const std::wstring program = directory + L"\\bin\\Clashless.exe";

    const HANDLE updating = CreateMutexW(nullptr, FALSE, kUpdatingMutex);
    if (!updating || GetLastError() == ERROR_ALREADY_EXISTS) return 1;

    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, processId);
    const bool closed = !process || waitFor(process, 60000);
    if (process) CloseHandle(process);
    if (!closed || isMutexHeld(kRunningMutex)) {
        if (restart) warn(text(L"Clashless ще відкрито в іншому вікні, тому оновлення не встановлено. Закрийте всі вікна програми й спробуйте ще раз.",
                                L"Clashless is still open in another window, so the update was not installed. Close all its windows and try again."));
        return 1;
    }

    // Файл лишається відкритим до кінця встановлення, щоб після перевірки його ніхто не підмінив.
    const HANDLE file = CreateFileW(installer.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE || sha256(file) != hash) {
        warn(text(L"Файл оновлення пошкоджено, тому його не встановлено. Відкрийте Clashless: програма завантажить його знову.",
                  L"The update file is damaged, so it was not installed. Open Clashless and it will download the file again."));
        return 1;
    }

    const HANDLE mark = CreateFileW(attempt.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (mark != INVALID_HANDLE_VALUE) CloseHandle(mark);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const HWND window = showProgress(instance, text(L"Встановлюється Clashless ", L"Installing Clashless ") + version
                                                   + text(L".\n\nДозвольте зміни у вікні Windows, яке зараз з'явиться.",
                                                          L".\n\nAllow the changes in the Windows prompt that is about to appear."));
    const Result result = install(window, installer, directory);
    DestroyWindow(window);
    CloseHandle(file);

    if (result == Result::Failed) {
        const std::wstring message = text(L"Не вдалося встановити Clashless ", L"Could not install Clashless ") + version
            + text(L". Ваш розклад не змінився.\n\nВідкрити сторінку, з якої можна завантажити інсталятор?",
                   L". Your timetable has not changed.\n\nOpen the page where you can download the installer?");
        if (MessageBoxW(nullptr, message.c_str(), title(), MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND) == IDYES)
            ShellExecuteW(nullptr, L"open", TEXT(RELEASE_PAGE), nullptr, nullptr, SW_SHOWNORMAL);
    }

    // Доки м'ютекс існує, програма не відкривається.
    CloseHandle(updating);
    // Без теки програма успадкувала б нашу, де лежить завантажене оновлення.
    if (restart && GetFileAttributesW(program.c_str()) != INVALID_FILE_ATTRIBUTES)
        ShellExecuteW(nullptr, L"open", program.c_str(), nullptr, directory.c_str(), SW_SHOWNORMAL);
    return result == Result::Installed ? 0 : 1;
}
