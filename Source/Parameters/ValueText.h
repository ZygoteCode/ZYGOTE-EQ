#pragma once

#include <juce_core/juce_core.h>

namespace zygote::eq::text
{
/** "87.5 Hz", "440 Hz", "1.24 kHz", "12.5 kHz". */
juce::String hertz (double hz);
/** The musical note of a frequency (A4 = 440 Hz) and the distance from it: "A4", "D#6 -12". */
juce::String note (double hz, bool withCents = true);
/** The name alone and the exact frequency of the nearest note. */
double nearestNoteHz (double hz);
/** "+3.5 dB", "0 dB", "-12 dB". */
juce::String decibels (double db, int decimals = 1);
/** "Q 1.41". */
juce::String quality (double q);
/** "8.5 ms", "120 ms", "1.2 s". */
juce::String milliseconds (double ms);

/** A slope of the dynamic bands as a compressor's ratio: 0.75 is "4:1", 1 is "\u221e:1", 1.5 is "1.5 dB/dB". */
juce::String ratio (double steepness);
double parseRatio (const juce::String& text, double fallback);

/** Understands "440", "440 Hz", "2k", "2.5 kHz", "1k2", "A4", "C#2+13", "Eb3 -20 ct"; 0 when it is not a frequency. */
double parseHertz (const juce::String& text);
/** A number with an optional unit ("+3,5 dB", "-6"); fallback when there is none. */
double parseNumber (const juce::String& text, double fallback);
} // namespace zygote::eq::text
