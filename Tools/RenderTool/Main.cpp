// zygote_eq_render - offline access to the ZYGOTE EQ DSP for the Python validation harness.
//
//   zygote_eq_render <out-prefix> [options]
//     --fs <Hz>                 sample rate (default 48000)
//     --len <samples>           impulse-response length (default 65536)
//     --layout 10|15|31         band layout (default 31)
//     --mode classic|precision|musical
//     --gains g1,g2,...         slider gains in dB (as many as the layout has bands)
//     --width <x> --scale <x>   musical width, curve scale
//     --hp <Hz>,<dB/oct>        enable the high-pass filter
//     --lp <Hz>,<dB/oct>        enable the low-pass filter
//
// Writes <out-prefix>.json (the solved band filters and the solver diagnostics) and
// <out-prefix>_ir.npy (impulse response of the real audio path, float64, mono).

#include "DSP/EqProcessor.h"

#include <cstdio>
#include <cstring>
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

std::vector<double> parseList (const std::string& s)
{
    std::vector<double> v;
    std::stringstream ss (s);
    std::string item;
    while (std::getline (ss, item, ','))
        if (! item.empty())
            v.push_back (std::stod (item));
    return v;
}
} // namespace

/** Batch solve: each input line is "<layout> <mode> <fs> <g1,g2,...>"; each output line is a JSON
    object with the solved filter gains and Q and the solver diagnostics (no audio rendering). */
static int runBatch (const std::string& inPath, const std::string& outPath)
{
    std::ifstream in (inPath);
    std::ofstream out (outPath);
    if (! in || ! out)
        return 1;
    out.precision (17);
    GraphicSolver solver;
    std::string line;
    int count = 0;
    while (std::getline (in, line))
    {
        if (line.empty())
            continue;
        std::stringstream ss (line);
        std::string layoutStr, modeStr, gainsStr;
        double fs = 48000.0;
        ss >> layoutStr >> modeStr >> fs >> gainsStr;
        const auto layout = layoutStr == "10" ? LayoutId::Octave10 : (layoutStr == "15" ? LayoutId::TwoThirds15 : LayoutId::Third31);
        const auto mode = modeStr == "classic" ? BandMode::Classic : (modeStr == "musical" ? BandMode::Musical : BandMode::Precision);
        const auto gains = parseList (gainsStr);
        std::array<double, kMaxBands> sliders {};
        for (std::size_t b = 0; b < gains.size() && b < sliders.size(); ++b)
            sliders[b] = gains[b];
        const auto set = solver.solve (layout, mode, sliders.data(), 1.0, fs);
        out << "{\"iterations\": " << set.iterations << ", \"maxCentreErrorDb\": " << set.maxCentreErrorDb
            << ", \"clamped\": " << (set.clamped ? "true" : "false") << ", \"gainDb\": [";
        for (int b = 0; b < set.numBands; ++b)
            out << set.gainDb[(std::size_t) b] << (b + 1 < set.numBands ? ", " : "");
        out << "], \"q\": [";
        for (int b = 0; b < set.numBands; ++b)
            out << set.q[(std::size_t) b] << (b + 1 < set.numBands ? ", " : "");
        out << "]}\n";
        ++count;
    }
    std::printf ("solved %d settings\n", count);
    return out ? 0 : 1;
}

int main (int argc, char** argv)
{
    if (argc == 4 && std::string (argv[1]) == "--batch")
        return runBatch (argv[2], argv[3]);
    if (argc < 2)
    {
        std::printf ("usage: zygote_eq_render <out-prefix> [--fs Hz] [--len n] [--layout 10|15|31] [--mode classic|precision|musical]\n"
                     "                        [--gains g1,g2,...] [--width x] [--scale x] [--hp Hz,slope] [--lp Hz,slope]\n");
        return 2;
    }
    const std::string out = argv[1];
    double fs = 48000.0;
    int len = 65536;
    EqParameters p;
    std::vector<double> gains;
    for (int i = 2; i + 1 < argc; i += 2)
    {
        const std::string key = argv[i], value = argv[i + 1];
        if (key == "--fs") fs = std::stod (value);
        else if (key == "--len") len = std::stoi (value);
        else if (key == "--layout") p.layout = value == "10" ? LayoutId::Octave10 : (value == "15" ? LayoutId::TwoThirds15 : LayoutId::Third31);
        else if (key == "--mode") p.mode = value == "classic" ? BandMode::Classic : (value == "musical" ? BandMode::Musical : BandMode::Precision);
        else if (key == "--gains") gains = parseList (value);
        else if (key == "--width") p.width = std::stod (value);
        else if (key == "--scale") p.scale = std::stod (value);
        else if (key == "--hp") { const auto v = parseList (value); p.hpOn = true; p.hpFreq = v.at (0); p.hpSlope = (int) v.at (1); }
        else if (key == "--lp") { const auto v = parseList (value); p.lpOn = true; p.lpFreq = v.at (0); p.lpSlope = (int) v.at (1); }
        else { std::fprintf (stderr, "unknown option %s\n", key.c_str()); return 2; }
    }
    auto& set = p.gains[(std::size_t) static_cast<int> (p.layout)];
    for (std::size_t b = 0; b < gains.size() && b < set.size(); ++b)
        set[b] = gains[b];

    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 4096, 1);
    std::vector<float> buffer ((std::size_t) len, 0.0f);
    buffer[0] = 1.0f;
    for (int s = 0; s < len; s += 4096)
    {
        float* ch[1] = { buffer.data() + s };
        eq.process (ch, 1, std::min (4096, len - s));
    }
    std::vector<double> ir (buffer.begin(), buffer.end());
    if (! writeNpy (out + "_ir.npy", ir))
        return 1;

    GraphicSolver solver;
    const auto design = makeDesign (p, fs, solver);
    std::ofstream j (out + ".json");
    j.precision (17);
    j << "{\n  \"fs\": " << fs << ",\n  \"mode\": \"" << bandModeName (p.mode) << "\",\n  \"numBands\": " << design.bands.numBands
      << ",\n  \"iterations\": " << design.bands.iterations << ",\n  \"maxCentreErrorDb\": " << design.bands.maxCentreErrorDb
      << ",\n  \"clamped\": " << (design.bands.clamped ? "true" : "false") << ",\n  \"bands\": [\n";
    for (int b = 0; b < design.bands.numBands; ++b)
        j << "    {\"centreHz\": " << design.bands.centreHz[(std::size_t) b] << ", \"q\": " << design.bands.q[(std::size_t) b]
          << ", \"gainDb\": " << design.bands.gainDb[(std::size_t) b] << ", \"sliderDb\": " << set[(std::size_t) b] * p.scale << "}"
          << (b + 1 < design.bands.numBands ? ",\n" : "\n");
    j << "  ],\n  \"hp\": " << (p.hpOn ? "[" + std::to_string (p.hpFreq) + ", " + std::to_string (p.hpSlope) + "]" : "null")
      << ",\n  \"lp\": " << (p.lpOn ? "[" + std::to_string (p.lpFreq) + ", " + std::to_string (p.lpSlope) + "]" : "null") << "\n}\n";
    std::printf ("wrote %s.json and %s_ir.npy (%d samples)\n", out.c_str(), out.c_str(), len);
    return j ? 0 : 1;
}
