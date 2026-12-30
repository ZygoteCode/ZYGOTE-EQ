// Windows mouse messages for the checks that run on the hidden desktop, apart from the real mouse and keyboard.
#if defined(_WIN32)
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>

 #include <cstdint>
 #include <cstring>

namespace
{
// On a desktop that is not the visible one Windows finds no window under any point, and the cursor is the one the user
// moves somewhere else. Inside the module under test these functions answer for the hand of the test.
HWND answering = nullptr;
POINT hand { 0, 0 };
bool leftHeld = false, rightHeld = false;

HWND WINAPI windowFromPointHere (POINT p)
{
    RECT r {};
    return answering != nullptr && GetWindowRect (answering, &r) && PtInRect (&r, p) ? answering : nullptr;
}
BOOL WINAPI getCursorPosHere (LPPOINT p)
{
    *p = hand;
    return TRUE;
}
DWORD WINAPI getMessagePosHere() { return (DWORD) MAKELONG (hand.x, hand.y); }
SHORT WINAPI getKeyStateHere (int key)
{
    return (key == VK_LBUTTON && leftHeld) || (key == VK_RBUTTON && rightHeld) ? (SHORT) -32768 : (SHORT) 0; // the high bit: held
}

/** Replaces a function a module imports by name (this process only). */
bool replaceImport (HMODULE module, const char* function, void* with)
{
    auto* base = reinterpret_cast<std::uint8_t*> (module);
    const auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*> (base);
    const auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*> (base + dos->e_lfanew);
    const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (directory.VirtualAddress == 0)
        return false;
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*> (base + directory.VirtualAddress); d->Name != 0; ++d)
    {
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA*> (base + d->OriginalFirstThunk);
        auto* table = reinterpret_cast<IMAGE_THUNK_DATA*> (base + d->FirstThunk);
        for (; names->u1.AddressOfData != 0; ++names, ++table)
        {
            if (IMAGE_SNAP_BY_ORDINAL (names->u1.Ordinal))
                continue;
            const auto* import = reinterpret_cast<IMAGE_IMPORT_BY_NAME*> (base + names->u1.AddressOfData);
            if (std::strcmp (import->Name, function) != 0)
                continue;
            DWORD old = 0;
            VirtualProtect (&table->u1.Function, sizeof (void*), PAGE_READWRITE, &old);
            table->u1.Function = reinterpret_cast<ULONGLONG> (with);
            VirtualProtect (&table->u1.Function, sizeof (void*), old, &old);
            return true;
        }
    }
    return false;
}
} // namespace

/** window answers for its area in the module (nullptr: this program) that asks Windows what is under the mouse. */
bool answerForWindow (void* window, void* module)
{
    static HMODULE done = nullptr;
    answering = (HWND) window;
    const auto m = module != nullptr ? (HMODULE) module : GetModuleHandleW (nullptr);
    if (m == done)
        return true;
    if (! replaceImport (m, "WindowFromPoint", reinterpret_cast<void*> (&windowFromPointHere)) || ! replaceImport (m, "GetCursorPos", reinterpret_cast<void*> (&getCursorPosHere)))
        return false;
    replaceImport (m, "GetMessagePos", reinterpret_cast<void*> (&getMessagePosHere));
    replaceImport (m, "GetKeyState", reinterpret_cast<void*> (&getKeyStateHere));
    replaceImport (m, "GetAsyncKeyState", reinterpret_cast<void*> (&getKeyStateHere));
    done = m;
    return true;
}

/** Processor time this program has used so far, in seconds. */
double processSeconds()
{
    FILETIME a {}, b {}, kernel {}, user {};
    GetProcessTimes (GetCurrentProcess(), &a, &b, &kernel, &user);
    auto s = [] (FILETIME f) { return 1.0e-7 * (double) (((std::uint64_t) f.dwHighDateTime << 32) | f.dwLowDateTime); };
    return s (kernel) + s (user);
}

/** kind: m move, d left down, u left up, D right down, U right up, w wheel up. */
void postMouse (void* window, char kind, int x, int y)
{
    const auto w = (HWND) window;
    const LPARAM at = MAKELPARAM (x, y);
    hand = { x, y };
    ClientToScreen (w, &hand);
    switch (kind)
    {
        case 'm': PostMessageW (w, WM_MOUSEMOVE, (WPARAM) ((leftHeld ? MK_LBUTTON : 0) | (rightHeld ? MK_RBUTTON : 0)), at); break;
        case 'd': leftHeld = true; PostMessageW (w, WM_LBUTTONDOWN, MK_LBUTTON, at); break;
        case 'u': leftHeld = false; PostMessageW (w, WM_LBUTTONUP, 0, at); break;
        case 'D': rightHeld = true; PostMessageW (w, WM_RBUTTONDOWN, MK_RBUTTON, at); break;
        case 'U': rightHeld = false; PostMessageW (w, WM_RBUTTONUP, 0, at); break;
        case 'w': PostMessageW (w, WM_MOUSEWHEEL, MAKEWPARAM (0, WHEEL_DELTA), MAKELPARAM (hand.x, hand.y)); break;
        default: break;
    }
}
#else
void postMouse (void*, char, int, int) {}
bool answerForWindow (void*, void*) { return false; }
double processSeconds() { return 0.0; }
#endif
