#include "Parameters/ValueText.h"

#include <cmath>

namespace zygote::eq::text
{
namespace
{
    const char* const kNotes[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    juce::String trimmed (double v, int decimals)
    {
        if (decimals <= 0)
            return juce::String ((juce::int64) std::llround (v)); // juce::String prints every digit it has for 0 decimals
        auto s = juce::String (v, decimals);
        if (s.containsChar ('.'))
            s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return s == "-0" ? juce::String ("0") : s;
    }
} // namespace

juce::String hertz (double hz)
{
    if (hz >= 9999.5)
        return trimmed (hz / 1000.0, 1) + " kHz";
    if (hz >= 999.5)
        return trimmed (hz / 1000.0, 2) + " kHz";
    return trimmed (hz, hz < 99.95 ? 1 : 0) + " Hz";
}

juce::String note (double hz, bool withCents)
{
    if (! (hz > 0.0))
        return {};
    const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
    const int n = (int) std::lround (midi), cents = (int) std::lround (100.0 * (midi - n));
    auto s = juce::String (kNotes[((n % 12) + 12) % 12]) + juce::String ((int) std::floor (n / 12.0) - 1);
    if (withCents && cents != 0)
        s << (cents > 0 ? " +" : " ") << cents;
    return s;
}

double nearestNoteHz (double hz)
{
    return hz > 0.0 ? 440.0 * std::exp2 (std::round (12.0 * std::log2 (hz / 440.0)) / 12.0) : hz;
}

juce::String decibels (double db, int decimals)
{
    const auto s = trimmed (db, decimals);
    return (db > 0.0 && s != "0" ? "+" : "") + s + " dB";
}

juce::String quality (double q)
{
    return "Q " + juce::String (q, q < 9.995 ? 2 : 1);
}

juce::String milliseconds (double ms)
{
    if (ms >= 999.5)
        return trimmed (ms / 1000.0, 2) + " s";
    return trimmed (ms, ms < 9.95 ? 1 : 0) + " ms";
}

juce::String ratio (double steepness)
{
    if (steepness > 0.965 && steepness < 1.035)
        return juce::String::charToString (0x221e) + ":1";
    if (steepness > 1.0)
        return trimmed (steepness, 1) + " dB/dB";
    const double r = 1.0 / (1.0 - steepness);
    return trimmed (r, r < 9.95 ? 1 : 0) + ":1";
}

double parseRatio (const juce::String& s, double fallback)
{
    const auto t = s.trim().toLowerCase();
    if (t.startsWith ("inf") || t.startsWithChar ((juce::juce_wchar) 0x221e))
        return 1.0;
    const double v = parseNumber (t, 0.0);
    if (t.contains ("db"))
        return v > 0.0 ? v : fallback;
    return v > 1.0 ? 1.0 - 1.0 / v : fallback;
}

double parseNumber (const juce::String& text, double fallback)
{
    const auto t = text.trim().replaceCharacter (',', '.');
    int i = 0;
    if (i < t.length() && (t[i] == '+' || t[i] == '-'))
        ++i;
    if (i < t.length() && (juce::CharacterFunctions::isDigit (t[i]) || t[i] == '.'))
        return (t[0] == '+' ? t.substring (1) : t).getDoubleValue();
    return fallback;
}

double parseHertz (const juce::String& text)
{
    auto t = text.trim().toLowerCase().replaceCharacter (',', '.');
    if (t.isEmpty())
        return 0.0;
    const auto letter = t[0];
    if (letter >= 'a' && letter <= 'g')
    {
        // Note name, accidental, octave, optional cents.
        static constexpr int semitone[] { 9, 11, 0, 2, 4, 5, 7 };
        int n = semitone[letter - 'a'], i = 1;
        if (t[i] == '#')
        {
            ++n;
            ++i;
        }
        else if (t[i] == 'b')
        {
            --n;
            ++i;
        }
        const bool negative = t[i] == '-';
        if (negative)
            ++i;
        if (! juce::CharacterFunctions::isDigit (t[i]))
            return 0.0;
        int octave = 0;
        while (juce::CharacterFunctions::isDigit (t[i]))
            octave = octave * 10 + (t[i++] - '0');
        const double cents = parseNumber (t.substring (i), 0.0);
        const double midi = 12.0 * ((negative ? -octave : octave) + 1) + n + cents / 100.0;
        return 440.0 * std::exp2 ((midi - 69.0) / 12.0);
    }
    if (! juce::CharacterFunctions::isDigit (letter) && letter != '.')
        return 0.0;
    const double v = t.getDoubleValue();
    const int k = t.indexOfChar ('k');
    if (k < 0)
        return v;
    // "1k2" = 1200 Hz.
    const auto after = t.substring (k + 1);
    const auto digits = after.initialSectionContainingOnly ("0123456789");
    return 1000.0 * (v + (digits.isNotEmpty() ? ("0." + digits).getDoubleValue() : 0.0));
}

} // namespace zygote::eq::text
