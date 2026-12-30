// zygote_eq_render - offline access to the ZYGOTE EQ engine for the Python validation (Research/Python).
//
//   zygote_eq_render <out-prefix> [options]
//     --band <shape>,<Hz>,<dB>,<Q>[,<dB/oct>[,<placement>]]   one free band; repeat for more (shape and placement
//                                                             as in the presets: "High Shelf", "Mid")
//     --model sum|proportional|exact   --phase zero|natural|linear   --quality <index>   --scale <x>
//     --fs <Hz>    sample rate (default 48000)      --len <samples>   impulse response length (default 65536)
//
//   zygote_eq_render --batch <in> <out>
//     every line of <in> is one setting, "<fs> <bands separated by ;>"; every line of <out> the magnitude (dB) of the real
//     audio path at 160 frequencies from 12 Hz to 0.497 fs, "f:dB f:dB ..."
//
// Writes <out-prefix>_ir.npy: the impulse response of the real audio path (float64, left channel).

#include "DSP/EqProcessor.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace zygote::eq::dsp;

namespace
{
bool writeNpy (const std::string& path, const std::vector<double>& data)
{
    std::ofstream f (path, std::ios::binary);
    if (! f)
        return false;
    std::string header = "{'descr': '<f8', 'fortran_order': False, 'shape': (" + std::to_string (data.size()) + ",), }";
    const std::size_t total = 10 + header.size() + 1;
    header.append ((16 - total % 16) % 16, ' ');
    header.push_back ('\n');
    const unsigned short len = (unsigned short) header.size();
    f.write ("\x93NUMPY", 6);
    const char version[2] = { 1, 0 };
    f.write (version, 2);
    f.write (reinterpret_cast<const char*> (&len), 2);
    f.write (header.data(), (std::streamsize) header.size());
    f.write (reinterpret_cast<const char*> (data.data()), (std::streamsize) (data.size() * sizeof (double)));
    return (bool) f;
}

std::vector<std::string> split (const std::string& s, char by)
{
    std::vector<std::string> v;
    std::stringstream ss (s);
    std::string item;
    while (std::getline (ss, item, by))
        v.push_back (item);
    return v;
}

bool parseBand (const std::string& text, BandSettings& b)
{
    const auto v = split (text, ',');
    if (v.size() < 4)
        return false;
    b = {};
    b.used = true;
    bool known = false;
    for (int s = 0; s < kNumBandShapes; ++s)
        if (v[0] == bandShapeName (static_cast<BandShape> (s)))
        {
            b.shape = static_cast<BandShape> (s);
            known = true;
        }
    b.frequency = std::stod (v[1]);
    b.gainDb = std::stod (v[2]);
    b.q = std::stod (v[3]);
    if (v.size() > 4)
        b.slope = std::stoi (v[4]);
    if (v.size() > 5)
        for (int m = 0; m < kNumStereoModes; ++m)
            if (v[5] == stereoModeName (static_cast<StereoMode> (m)))
                b.placement = static_cast<StereoMode> (m);
    return known;
}

/** Left output for an impulse on both channels, settled filters. */
std::vector<double> impulse (const EqParameters& p, double fs, int length)
{
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 4096, 2);
    std::vector<float> l ((std::size_t) length, 0.0f), r ((std::size_t) length, 0.0f);
    l[0] = r[0] = 1.0f;
    for (int s = 0; s < length; s += 4096)
    {
        float* ch[2] = { l.data() + s, r.data() + s };
        eq.process (ch, 2, std::min (4096, length - s));
    }
    return { l.begin(), l.end() };
}

int runBatch (const std::string& inPath, const std::string& outPath)
{
    std::ifstream in (inPath);
    std::ofstream out (outPath);
    if (! in || ! out)
        return 1;
    out.precision (10);
    constexpr int kOrder = 17;
    RealFft fft (kOrder);
    std::vector<std::complex<double>> bins ((std::size_t) fft.size() / 2 + 1);
    std::string line;
    int count = 0;
    while (std::getline (in, line))
    {
        const auto space = line.find (' ');
        if (space == std::string::npos)
            continue;
        const double fs = std::stod (line.substr (0, space));
        EqParameters p;
        std::size_t k = 0;
        for (const auto& b : split (line.substr (space + 1), ';'))
            if (k >= kNumBands || ! parseBand (b, p.bands[k++]))
                return 2;
        auto ir = impulse (p, fs, fft.size());
        fft.forward (ir.data(), bins.data());
        for (int i = 0; i < 160; ++i)
        {
            const double f = 12.0 * std::pow (0.497 * fs / 12.0, i / 159.0);
            const auto bin = (std::size_t) std::lround (f * fft.size() / fs); // exactly on a bin: no interpolation
            out << (i > 0 ? " " : "") << (double) bin * fs / fft.size() << ":" << 20.0 * std::log10 (std::max (std::abs (bins[bin]), 1.0e-12));
        }
        out << "\n";
        ++count;
    }
    std::printf ("rendered %d settings\n", count);
    return out ? 0 : 1;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc == 4 && std::string (argv[1]) == "--batch")
        return runBatch (argv[2], argv[3]);
    if (argc < 2)
    {
        std::printf ("usage: zygote_eq_render <out-prefix> --band <shape>,<Hz>,<dB>,<Q>[,<dB/oct>[,<placement>]] [--band ...]\n"
                     "                        [--model sum|proportional|exact] [--phase zero|natural|linear] [--quality n] [--scale x] [--fs Hz] [--len n]\n"
                     "       zygote_eq_render --batch <in> <out>\n");
        return 2;
    }
    const std::string out = argv[1];
    double fs = 48000.0;
    int len = 65536, bands = 0;
    EqParameters p;
    for (int i = 2; i + 1 < argc; i += 2)
    {
        const std::string key = argv[i], value = argv[i + 1];
        if (key == "--fs") fs = std::stod (value);
        else if (key == "--len") len = std::stoi (value);
        else if (key == "--scale") p.scale = std::stod (value);
        else if (key == "--model") p.model = value == "exact" ? GainModel::Exact : (value == "proportional" ? GainModel::Proportional : GainModel::Sum);
        else if (key == "--phase") p.phase = value == "linear" ? PhaseMode::Linear : (value == "natural" ? PhaseMode::Natural : PhaseMode::Minimum);
        else if (key == "--quality") p.linearQuality = static_cast<LinearQuality> (std::stoi (value));
        else if (key == "--band" && bands < kNumBands && parseBand (value, p.bands[(std::size_t) bands])) ++bands;
        else { std::fprintf (stderr, "cannot read %s %s\n", key.c_str(), value.c_str()); return 2; }
    }
    if (! writeNpy (out + "_ir.npy", impulse (p, fs, len)))
        return 1;
    std::printf ("wrote %s_ir.npy (%d bands, %d samples)\n", out.c_str(), bands, len);
    return 0;
}
