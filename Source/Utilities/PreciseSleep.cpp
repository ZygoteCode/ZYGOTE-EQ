#include "Utilities/PreciseSleep.h"

#include <chrono>
#include <thread>

#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace zygote::eq
{
void preciseSleep (double seconds)
{
    if (! (seconds > 0.0))
        return;
#if defined(_WIN32)
    struct Timer
    {
        // High-resolution timers: Windows 10 version 1803 and later.
        HANDLE handle = CreateWaitableTimerExW (nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
        ~Timer()
        {
            if (handle != nullptr)
                CloseHandle (handle);
        }
    };
    thread_local Timer timer;
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG) (seconds * 1.0e7);
    if (timer.handle != nullptr && SetWaitableTimer (timer.handle, &due, 0, nullptr, nullptr, FALSE) != FALSE)
    {
        WaitForSingleObject (timer.handle, (DWORD) (seconds * 1000.0) + 20);
        return;
    }
#endif
    std::this_thread::sleep_for (std::chrono::duration<double> (seconds));
}
} // namespace zygote::eq
