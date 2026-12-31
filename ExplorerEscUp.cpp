#include <windows.h>
#include <objbase.h>
#include <exdisp.h>
#include <oleauto.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include <string>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")

namespace {

constexpr int HOTKEY_ID = 0xB001;
constexpr UINT WM_UPDATE_STATE = WM_APP + 1;
constexpr UINT TIMER_INTERVAL_MS = 250;
constexpr wchar_t MUTEX_NAME[] = L"Local\\ExplorerEscUp.SingleInstance";

bool g_registered = false;
DWORD g_lastFailed = 0;
DWORD g_mainThreadId = 0;
UINT_PTR g_timerId = 0;
HWINEVENTHOOK g_hooks[4] = {};
wchar_t g_logPath[4096] = {};
bool g_logEnabled = false;

void Log(const wchar_t* fmt, ...)
{
    if (!g_logEnabled) return;

    wchar_t message[1024];
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(message, _countof(message), _TRUNCATE, fmt, args);
    va_end(args);

    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t line[1200];
    _snwprintf_s(line, _countof(line), _TRUNCATE,
                 L"%02u:%02u:%02u.%03u %s\r\n",
                 now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, message);

    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (GetFileAttributesExW(g_logPath, GetFileExInfoStandard, &attributes) &&
        attributes.nFileSizeHigh == 0 && attributes.nFileSizeLow > 262144)
    {
        DeleteFileW(g_logPath);
    }

    char utf8[4096];
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, _countof(utf8), nullptr, nullptr);
    if (bytes <= 1) return;

    HANDLE file = CreateFileW(g_logPath, FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        WriteFile(file, utf8, static_cast<DWORD>(bytes - 1), &written, nullptr);
        CloseHandle(file);
    }
}

std::wstring ClassOf(HWND window)
{
    wchar_t name[256] = {};
    if (window) GetClassNameW(window, name, _countof(name));
    return name;
}

bool IsExplorerWindow(HWND window)
{
    if (!window) return false;
    const std::wstring cls = ClassOf(window);
    return cls == L"CabinetWClass" || cls == L"ExploreWClass";
}

bool GetGuiInfo(HWND foreground, GUITHREADINFO& info)
{
    info = {};
    info.cbSize = sizeof(info);
    DWORD processId = 0;
    const DWORD threadId = GetWindowThreadProcessId(foreground, &processId);
    if (!threadId) return false;
    return GetGUIThreadInfo(threadId, &info) != FALSE;
}

bool IsEditorClass(const std::wstring& cls)
{
    if (cls.empty()) return false;
    std::wstring lower = cls;
    for (wchar_t& ch : lower) ch = static_cast<wchar_t>(towlower(ch));
    return lower == L"edit" ||
           lower.find(L"richedit") != std::wstring::npos ||
           lower.find(L"textbox") != std::wstring::npos ||
           lower.find(L"searchbox") != std::wstring::npos ||
           lower.find(L"searchedit") != std::wstring::npos;
}

// Esc belongs to the in-place editor, menu, or move/size operation in this case.
bool ShouldPassThrough(HWND foreground)
{
    GUITHREADINFO info;
    if (!GetGuiInfo(foreground, info)) return false;
    if (info.flags & (GUI_INMENUMODE | GUI_SYSTEMMENUMODE | 0x10)) return true;
    if (info.hwndMenuOwner) return true;
    if (info.hwndMoveSize) return true;
    return IsEditorClass(ClassOf(info.hwndFocus));
}

std::wstring FocusClass(HWND foreground)
{
    GUITHREADINFO info;
    if (!GetGuiInfo(foreground, info)) return L"";
    return ClassOf(info.hwndFocus) + L"/flags=" + std::to_wstring(info.flags);
}

bool ModifierDown(int key)
{
    return (GetAsyncKeyState(key) & 0x8000) != 0;
}

bool AnyModifierDown()
{
    return ModifierDown(VK_SHIFT) || ModifierDown(VK_CONTROL) || ModifierDown(VK_MENU) ||
           ModifierDown(VK_LWIN) || ModifierDown(VK_RWIN);
}

void UpdateRegistration()
{
    const HWND foreground = GetForegroundWindow();
    const bool explorer = IsExplorerWindow(foreground);
    const bool want = explorer && !ShouldPassThrough(foreground) && !AnyModifierDown();

    if (want && !g_registered)
    {
        if (RegisterHotKey(nullptr, HOTKEY_ID, MOD_NOREPEAT, VK_ESCAPE))
        {
            g_registered = true;
            g_lastFailed = 0;
            Log(L"registered fg=%s focus=%s", ClassOf(foreground).c_str(), FocusClass(foreground).c_str());
        }
        else
        {
            const DWORD error = GetLastError();
            if (g_lastFailed != error)
            {
                g_lastFailed = error;
                Log(L"register failed err=%lu fg=%s", error, ClassOf(foreground).c_str());
            }
        }
    }
    else if (!want && g_registered)
    {
        UnregisterHotKey(nullptr, HOTKEY_ID);
        g_registered = false;
        Log(L"unregistered fg=%s explorer=%d focus=%s mods=%d",
            ClassOf(foreground).c_str(), explorer ? 1 : 0,
            FocusClass(foreground).c_str(), AnyModifierDown() ? 1 : 0);
    }
}

bool GetDispatchProperty(IDispatch* object, const wchar_t* name, IDispatch** resultOut)
{
    *resultOut = nullptr;
    if (!object || !name) return false;

    LPOLESTR names[1] = { const_cast<LPOLESTR>(name) };
    DISPID dispid = 0;
    if (FAILED(object->GetIDsOfNames(IID_NULL, names, 1, LOCALE_USER_DEFAULT, &dispid))) return false;

    DISPPARAMS params = { nullptr, nullptr, 0, 0 };
    EXCEPINFO exception = {};
    UINT argumentError = 0;
    VARIANT result;
    VariantInit(&result);
    const HRESULT hr = object->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT,
                                      DISPATCH_PROPERTYGET, &params, &result, &exception, &argumentError);
    if (FAILED(hr) || result.vt != VT_DISPATCH || !result.pdispVal)
    {
        VariantClear(&result);
        return false;
    }
    *resultOut = result.pdispVal;
    return true;
}

bool GetDispatchStringProperty(IDispatch* object, const wchar_t* name, std::wstring& valueOut)
{
    if (!object || !name) return false;

    LPOLESTR names[1] = { const_cast<LPOLESTR>(name) };
    DISPID dispid = 0;
    if (FAILED(object->GetIDsOfNames(IID_NULL, names, 1, LOCALE_USER_DEFAULT, &dispid))) return false;

    DISPPARAMS params = { nullptr, nullptr, 0, 0 };
    EXCEPINFO exception = {};
    UINT argumentError = 0;
    VARIANT result;
    VariantInit(&result);
    const HRESULT hr = object->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT,
                                      DISPATCH_PROPERTYGET, &params, &result, &exception, &argumentError);
    if (FAILED(hr) || result.vt != VT_BSTR || !result.bstrVal)
    {
        VariantClear(&result);
        return false;
    }
    valueOut = result.bstrVal;
    VariantClear(&result);
    return !valueOut.empty();
}

// Ask the foreground Explorer window itself to open its parent folder.
// This avoids injected keyboard input, which security software may block.
bool NavigateUpWithShell(HWND foreground)
{
    IShellWindows* shellWindows = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&shellWindows));
    if (FAILED(hr) || !shellWindows)
    {
        Log(L"shell navigation unavailable: CoCreateInstance hr=0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    long count = 0;
    shellWindows->get_Count(&count);
    bool navigated = false;

    for (long i = 0; i < count && !navigated; ++i)
    {
        VARIANT index;
        VariantInit(&index);
        index.vt = VT_I4;
        index.lVal = i;

        IDispatch* item = nullptr;
        hr = shellWindows->Item(index, &item);
        if (FAILED(hr) || !item) continue;

        IWebBrowser2* browser = nullptr;
        if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&browser))) && browser)
        {
            SHANDLE_PTR windowHandle = 0;
            if (SUCCEEDED(browser->get_HWND(&windowHandle)) &&
                reinterpret_cast<HWND>(windowHandle) == foreground)
            {
                IDispatch* document = nullptr;
                if (SUCCEEDED(browser->get_Document(&document)) && document)
                {
                    IDispatch* folder = nullptr;
                    IDispatch* parent = nullptr;
                    IDispatch* self = nullptr;
                    std::wstring parentPath;

                    if (GetDispatchProperty(document, L"Folder", &folder) &&
                        GetDispatchProperty(folder, L"ParentFolder", &parent) &&
                        GetDispatchProperty(parent, L"Self", &self) &&
                        GetDispatchStringProperty(self, L"Path", parentPath))
                    {
                        VARIANT url, flags, frame, postData, headers;
                        VariantInit(&url);
                        VariantInit(&flags);
                        VariantInit(&frame);
                        VariantInit(&postData);
                        VariantInit(&headers);
                        url.vt = VT_BSTR;
                        url.bstrVal = SysAllocString(parentPath.c_str());

                        hr = browser->Navigate2(&url, &flags, &frame, &postData, &headers);
                        VariantClear(&url);
                        VariantClear(&flags);
                        VariantClear(&frame);
                        VariantClear(&postData);
                        VariantClear(&headers);
                        if (SUCCEEDED(hr))
                        {
                            navigated = true;
                            Log(L"navigated via Shell.Application");
                        }
                    }

                    if (self) self->Release();
                    if (parent) parent->Release();
                    if (folder) folder->Release();
                    document->Release();
                }
            }
            browser->Release();
        }
        item->Release();
    }

    shellWindows->Release();
    return navigated;
}

void SendAltUp()
{
    // Alt+Up is Explorer's built-in "up one folder" shortcut.
    keybd_event(static_cast<BYTE>(VK_MENU), 0, 0, 0);
    Sleep(30);
    keybd_event(static_cast<BYTE>(VK_UP), 0, 0, 0);
    Sleep(60);
    keybd_event(static_cast<BYTE>(VK_UP), 0, KEYEVENTF_KEYUP, 0);
    Sleep(30);
    keybd_event(static_cast<BYTE>(VK_MENU), 0, KEYEVENTF_KEYUP, 0);
}

void SendEscape()
{
    keybd_event(static_cast<BYTE>(VK_ESCAPE), 0, 0, 0);
    Sleep(30);
    keybd_event(static_cast<BYTE>(VK_ESCAPE), 0, KEYEVENTF_KEYUP, 0);
}

void OnHotkey()
{
    const HWND foreground = GetForegroundWindow();
    const bool eligible = IsExplorerWindow(foreground) &&
                          !ShouldPassThrough(foreground) && !AnyModifierDown();
    if (eligible)
    {
        Log(L"hotkey: go up fg=%s focus=%s hwnd=%lld",
            ClassOf(foreground).c_str(), FocusClass(foreground).c_str(),
            static_cast<long long>(reinterpret_cast<INT_PTR>(foreground)));
        if (!NavigateUpWithShell(foreground))
        {
            Log(L"shell navigation failed; falling back to Alt+Up");
            SendAltUp();
        }
    }
    else
    {
        // State changed just before the hotkey arrived; forward this Esc normally.
        if (g_registered)
        {
            UnregisterHotKey(nullptr, HOTKEY_ID);
            g_registered = false;
        }
        Log(L"hotkey: forward esc fg=%s focus=%s",
            ClassOf(foreground).c_str(), FocusClass(foreground).c_str());
        SendEscape();
    }
}

void CALLBACK WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
{
    if (g_mainThreadId) PostThreadMessageW(g_mainThreadId, WM_UPDATE_STATE, 0, 0);
}

} // namespace

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    HANDLE mutex = CreateMutexW(nullptr, TRUE, MUTEX_NAME);
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(mutex);
        return 0;
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv)
    {
        for (int i = 1; i + 1 < argc; ++i)
        {
            if (wcscmp(argv[i], L"--log") == 0)
            {
                wcsncpy_s(g_logPath, argv[i + 1], _TRUNCATE);
                g_logEnabled = g_logPath[0] != L'\0';
                ++i;
            }
        }
        LocalFree(argv);
    }

    g_mainThreadId = GetCurrentThreadId();
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    // Create this thread's message queue before installing event hooks.
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);

    // Low-frequency reconciliation timer; foreground/focus/menu events drive
    // immediate updates. This keeps idle CPU use effectively at zero.
    g_timerId = SetTimer(nullptr, 0, TIMER_INTERVAL_MS, nullptr);
    Log(L"started timer=%llu", static_cast<unsigned long long>(g_timerId));

    const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    g_hooks[0] = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                                 nullptr, WinEventProc, 0, 0, flags);
    g_hooks[1] = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS,
                                 nullptr, WinEventProc, 0, 0, flags);
    g_hooks[2] = SetWinEventHook(EVENT_SYSTEM_MENUSTART, EVENT_SYSTEM_MENUEND,
                                 nullptr, WinEventProc, 0, 0, flags);
    g_hooks[3] = SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND,
                                 nullptr, WinEventProc, 0, 0, flags);

    UpdateRegistration();

    BOOL getResult;
    while ((getResult = GetMessageW(&message, nullptr, 0, 0)) > 0)
    {
        if (message.message == WM_UPDATE_STATE ||
            (message.message == WM_TIMER && static_cast<UINT_PTR>(message.wParam) == g_timerId))
        {
            UpdateRegistration();
        }
        else if (message.message == WM_HOTKEY &&
                 static_cast<int>(message.wParam) == HOTKEY_ID)
        {
            OnHotkey();
        }
    }

    if (g_registered)
    {
        UnregisterHotKey(nullptr, HOTKEY_ID);
        g_registered = false;
    }
    if (g_timerId) KillTimer(nullptr, g_timerId);
    for (HWINEVENTHOOK hook : g_hooks)
    {
        if (hook) UnhookWinEvent(hook);
    }
    if (SUCCEEDED(comResult)) CoUninitialize();
    CloseHandle(mutex);
    return getResult < 0 ? 1 : 0;
}
