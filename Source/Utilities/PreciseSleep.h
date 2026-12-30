#pragma once

namespace zygote::eq
{
/** Waits this many seconds within a fraction of a millisecond, without keeping the processor busy. The ordinary sleep of
    Windows can take up to 15 ms longer than asked. */
void preciseSleep (double seconds);
} // namespace zygote::eq
