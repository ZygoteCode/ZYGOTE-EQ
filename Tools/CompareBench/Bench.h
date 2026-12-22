#pragma once

// zygote_eq_bench: black-box measurement of VST3 equalizers through the same JUCE host, so ZYGOTE EQ
// and the installed competitors are measured with identical signals, block sizes and analysis
// (method in docs/COMPARISON.md). Everything here runs on one plug-in instance in one process; the
// `run` command isolates every plug-in in a child process with a time limit.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <complex>
#include <vector>

namespace zygote::eq::bench
{
using Plugin = juce::AudioPluginInstance;

/** Loads a VST3 (name selects one type of a shell such as a WaveShell; empty = the first type). */
std::unique_ptr<Plugin> load (const juce::String& path, const juce::String& name, double fs, int block, juce::String& error);

/** Main buses stereo, other buses disabled where the plug-in allows it, then prepareToPlay. */
void prepare (Plugin& p, double fs, int block);

/** Streams stereo audio through the plug-in in blocks (extra channels get silence). */
void process (Plugin& p, int block, const std::vector<float>& inL, const std::vector<float>& inR, std::vector<float>& outL,
              std::vector<float>& outR);

/** Processes silence for `seconds` (lets parameter smoothing and background designs settle). */
void settle (Plugin& p, int block, double fs, double seconds);

// ---- parameters ------------------------------------------------------------------------------------
juce::AudioProcessorParameter* findParameter (Plugin& p, const juce::String& name);
/** Parses the leading number of a parameter text, with k / M multipliers ("1.00 kHz" -> 1000). */
bool parseNumber (const juce::String& text, double& value);
/** Sets a parameter from a text: a choice by its label, a number by searching the normalised value
    whose displayed value equals it (bisection on the displayed text). Returns what was set. */
bool setParameter (Plugin& p, const juce::String& name, const juce::var& value, juce::String& report);
/** JSON description of every parameter (name, label, steps, default, a few values as text). */
juce::var inventory (Plugin& p);
/** Applies every "parameter name": value pair of a JSON object; reports go to log. */
void applySettings (Plugin& p, const juce::var& settings, juce::Array<juce::var>& log);
/** One bell of gainDb at f0 as the recipe describes it: a parametric band (recipe "bell"), or the fader
    closest to f0 on a log scale for a graphic equalizer (f0 becomes the fader's exact centre, every other
    fader 0 dB). False when the recipe cannot place it. */
bool setBell (Plugin& p, const juce::var& recipe, double& f0, double gainDb, juce::Array<juce::var>& log);

// ---- listening stimuli ------------------------------------------------------------------------------
/** Renders loudness-matched stimuli and a manifest for Tools/ListeningTest (format in docs/COMPARISON.md). */
int renderStimuli (const juce::String& configPath, const juce::String& outDir);

// ---- analysis --------------------------------------------------------------------------------------
std::vector<float> impulseResponse (Plugin& p, int block, int length, bool rightChannel = false);
/** Complex response of an impulse response at frequency f (direct DFT, exact at any f). */
std::complex<double> responseAt (const std::vector<float>& ir, double f, double fs);
double responseDb (const std::vector<float>& ir, double f, double fs);
int peakIndex (const std::vector<float>& ir);

struct Signals
{
    static std::vector<float> pink (int n, unsigned seed, double scale);
    static std::vector<float> sine (int n, double f, double fs, double amplitude);
};

} // namespace zygote::eq::bench
