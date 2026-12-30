// Runs this program again on a desktop of its own: its windows (and the graphics card behind them) are real, but
// nothing shows up on the user's screen.
#if defined(_WIN32)
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>

 #include <string>

int runOnHiddenDesktop (const char* marker, int timeoutSeconds)
{
    const HDESK desktop = CreateDesktopW (L"ZygoteEqHidden", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (desktop == nullptr)
        return 90;
    std::wstring command = GetCommandLineW();
    command += L" ";
    for (const char* c = marker; *c != 0; ++c)
        command += (wchar_t) *c;
    wchar_t name[] = L"ZygoteEqHidden";
    STARTUPINFOW start {};
    start.cb = sizeof (start);
    start.lpDesktop = name;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = GetStdHandle (STD_INPUT_HANDLE);
    start.hStdOutput = GetStdHandle (STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle (STD_ERROR_HANDLE);
    PROCESS_INFORMATION process {};
    if (! CreateProcessW (nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process))
        return 91;
    DWORD code = 92;
    if (WaitForSingleObject (process.hProcess, (DWORD) timeoutSeconds * 1000) == WAIT_OBJECT_0)
        GetExitCodeProcess (process.hProcess, &code);
    else
        TerminateProcess (process.hProcess, 93);
    CloseHandle (process.hThread);
    CloseHandle (process.hProcess);
    CloseDesktop (desktop);
    return (int) code;
}
#else
int runOnHiddenDesktop (const char*, int) { return 90; }
#endif
