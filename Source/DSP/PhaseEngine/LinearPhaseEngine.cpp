#include "DSP/PhaseEngine/LinearPhaseEngine.h"

#include <algorithm>

namespace zygote::eq::dsp
{
namespace
{
    // Standard, High, Max, Ultra, then (0.6.0) Low, Lower, Lowest: taps at 44.1-48 kHz.
    constexpr std::array<int, kNumLinearQualities> kBaseLength { 4096, 8192, 16384, 32768, 2048, 1024, 512 };

    int rateScale (double fs) noexcept
    {
        return fs <= 50000.0 ? 1 : (fs <= 100000.0 ? 2 : 4);
    }

    int log2Of (int n) noexcept
    {
        int o = 0;
        while ((1 << o) < n)
            ++o;
        return o;
    }
} // namespace



int LinearPhaseEngine::firLength (double fs, LinearQuality q) noexcept
{
    const int i = std::clamp (static_cast<int> (q), 0, kNumLinearQualities - 1);
    return kBaseLength[(std::size_t) i] * rateScale (fs);
}

int LinearPhaseEngine::maxFirLength (double fs) noexcept
{
    return *std::max_element (kBaseLength.begin(), kBaseLength.end()) * rateScale (fs);
}

int LinearPhaseEngine::latencyFor (double fs, LinearQuality q, bool natural) noexcept
{
    return natural ? naturalDelay (fs) : firLength (fs, q) / 2; // the direct head of the convolver adds no latency
}

int LinearPhaseEngine::naturalDelay (double fs) noexcept
{
    return 64 * rateScale (fs);
}

int LinearPhaseEngine::latencyOfCode (double fs, int code) noexcept
{
    return latencyFor (fs, qualityOf (code), naturalOf (code));
}

void LinearPhaseEngine::prepare (double sampleRate, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    const int nMax = maxFirLength (fs);
    for (auto* bank : { &conv, &cross })
        for (auto& c : *bank)
        {
            c.prepare (kBlock, nMax, true);
            c.setSlotEnabled (0, false);
            c.setSlotEnabled (1, false);
        }
    ir.assign ((std::size_t) nMax, 0.0);
    slotMatrix = { false, false };
    crossFeeding = false;
    crossFed = 0;
    int size = 1;
    while (size < nMax / 2 + kMaxChunk + 1)
        size <<= 1;
    for (auto& d : delay)
        d.assign ((std::size_t) size, 0.0);
    delayMask = size - 1;
    fadeStep = 1.0 / (kSlotFadeSeconds * fs);

    playing = pendingSwitch = fading = feeding = false;
    fed = 0;
    activeSlot = incomingSlot = -1;
    requestedQuality = -1;
    readySlot.store (-1);
    wantedQuality.store (-1);
    requestCounter.store (0);
    haveDesigned = false;
    lastDesignedQuality = -1;
    lastRequestServed = 0;
    offeredSlot = -1;
    offer (0);
    reset();
}

void LinearPhaseEngine::reset() noexcept
{
    for (auto& c : conv)
        c.reset();
    for (auto& c : cross)
        c.reset();
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0);
    delayWrite = 0;
}

int LinearPhaseEngine::latencySamples() const noexcept
{
    return playing ? latencyOfCode (fs, activeQuality) : 0;
}

void LinearPhaseEngine::setCrossFeeding (bool on) noexcept
{
    // Also while a 2 x 2 response plays or waits: its cross terms must keep running until it is replaced.
    on = (on || (activeSlot >= 0 && slotMatrix[(std::size_t) activeSlot]) || (incomingSlot >= 0 && slotMatrix[(std::size_t) incomingSlot]))
         && channels > 1;
    if (on && ! crossFeeding)
    {
        // Starting to feed: the cross histories restart from silence and must fill before a 2 x 2 response plays.
        for (auto& c : cross)
            c.reset();
        crossFed = 0;
    }
    crossFeeding = on;
}

void LinearPhaseEngine::offer (int slot) noexcept
{
    offeredSlot = slot;
    freeSlot.store (slot, std::memory_order_release);
}

void LinearPhaseEngine::setTarget (bool wanted, LinearQuality quality, bool natural) noexcept
{
    const int q = codeOf (quality, natural);
    wantedQuality.store (wanted ? q : -1, std::memory_order_release);
    const bool feed = wanted || playing;
    if (feed && ! feeding)
    {
        // Starting to feed: the histories restart from silence and must fill before a switch.
        for (auto& c : conv)
            c.reset();
        for (auto& d : delay)
            std::fill (d.begin(), d.end(), 0.0);
        delayWrite = 0;
        fed = 0;
    }
    feeding = feed;
    if (! wanted)
    {
        requestedQuality = -1;
        if (! playing && incomingSlot >= 0)
            discardIncoming(); // linear phase was deselected before its first response took over
        return;
    }
    const bool satisfied = (playing && activeQuality == q && incomingSlot < 0) || (incomingSlot >= 0 && incomingQuality == q);
    if (! satisfied && requestedQuality != q)
    {
        requestedQuality = q;
        requestCounter.fetch_add (1, std::memory_order_release); // a fresh design even if the curve is unchanged
    }
}

void LinearPhaseEngine::tick() noexcept
{
    if (incomingSlot < 0)
    {
        const int r = readySlot.load (std::memory_order_acquire);
        if (r >= 0)
        {
            readySlot.store (-1, std::memory_order_relaxed);
            incomingSlot = r;
            incomingQuality = readyQuality.load (std::memory_order_relaxed);
            offeredSlot = -1;
            if (requestedQuality == incomingQuality)
                requestedQuality = -1;
            for (auto& c : conv)
                c.setSlotEnabled (r, true);
            for (auto& c : cross)
                c.setSlotEnabled (r, slotMatrix[(std::size_t) r]);
        }
    }
    const bool matrix = incomingSlot >= 0 && slotMatrix[(std::size_t) incomingSlot];
    const int incomingLength = firLength (fs, qualityOf (incomingQuality));
    const bool historyFull = fed >= incomingLength + kBlock && (! matrix || (crossFeeding && crossFed >= incomingLength + kBlock));
    if (incomingSlot >= 0 && ! fading && ! pendingSwitch && conv[0].isSlotValid (incomingSlot) && historyFull)
    {
        // A change between a plain and a 2 x 2 response changes the routing too: it switches at silence.
        const bool sameKind = activeSlot < 0 || slotMatrix[(std::size_t) activeSlot] == matrix;
        if (playing && incomingQuality == activeQuality && sameKind)
        {
            fading = true;
            fade = 0.0;
        }
        else
        {
            pendingSwitch = true;
        }
    }
}

void LinearPhaseEngine::finishFade() noexcept
{
    const int old = activeSlot;
    if (old >= 0)
    {
        for (auto& c : conv)
            c.setSlotEnabled (old, false);
        for (auto& c : cross)
            c.setSlotEnabled (old, false);
    }
    activeSlot = incomingSlot;
    activeQuality = incomingQuality;
    incomingSlot = -1;
    fading = false;
    fade = 0.0;
    offer (old >= 0 ? old : 1 - activeSlot);
}

void LinearPhaseEngine::commitSwitch() noexcept
{
    if (! pendingSwitch || incomingSlot < 0)
        return;
    pendingSwitch = false;
    finishFade();
    playing = true;
}

void LinearPhaseEngine::discardIncoming() noexcept
{
    for (auto& c : conv)
        c.setSlotEnabled (incomingSlot, false);
    for (auto& c : cross)
        c.setSlotEnabled (incomingSlot, false);
    const int slot = incomingSlot;
    incomingSlot = -1;
    pendingSwitch = false;
    fading = false;
    offer (slot);
}

void LinearPhaseEngine::stopPlaying() noexcept
{
    if (fading)
        finishFade();
    if (incomingSlot >= 0)
        discardIncoming();
    if (activeSlot >= 0)
    {
        for (auto& c : conv)
            c.setSlotEnabled (activeSlot, false); // parked: kept, not computed
        for (auto& c : cross)
            c.setSlotEnabled (activeSlot, false);
    }
    playing = false;
    pendingSwitch = false;
}

void LinearPhaseEngine::process (const double* const* in, double* const* wet, double* const* dry, int numChannels, int n) noexcept
{
    const int C = std::min (numChannels, channels);
    n = std::min (n, kMaxChunk);
    if (! feeding && ! playing)
    {
        for (int c = 0; c < C; ++c)
            for (int i = 0; i < n; ++i)
            {
                wet[c][i] = 0.0;
                dry[c][i] = in[c][i];
            }
        return;
    }
    fed = std::min (fed + n, 1 << 30);
    for (int c = 0; c < C; ++c)
        conv[(std::size_t) c].process (in[c], out0[(std::size_t) c].data(), out1[(std::size_t) c].data(), n);
    const bool crossOn = crossFeeding && C > 1;
    if (crossOn)
    {
        crossFed = std::min (crossFed + n, 1 << 30);
        cross[0].process (in[1], cross0[0].data(), cross1[0].data(), n); // right -> left
        cross[1].process (in[0], cross0[1].data(), cross1[1].data(), n); // left -> right
    }
    const bool activeMatrix = crossOn && activeSlot >= 0 && slotMatrix[(std::size_t) activeSlot];
    const bool incomingMatrix = crossOn && incomingSlot >= 0 && slotMatrix[(std::size_t) incomingSlot];

    for (int i = 0; i < n; ++i)
    {
        const int latency = latencySamples();
        for (int c = 0; c < C; ++c)
        {
            auto& d = delay[(std::size_t) c];
            d[(std::size_t) delayWrite] = in[c][i];
            dry[c][i] = d[(std::size_t) ((delayWrite - latency) & delayMask)];
            const auto& a = activeSlot == 1 ? out1[(std::size_t) c] : out0[(std::size_t) c];
            double y = playing && activeSlot >= 0 ? a[(std::size_t) i] : 0.0;
            if (activeMatrix && playing)
                y += (activeSlot == 1 ? cross1 : cross0)[(std::size_t) c][(std::size_t) i];
            if (fading)
            {
                const auto& b = incomingSlot == 1 ? out1[(std::size_t) c] : out0[(std::size_t) c];
                double z = b[(std::size_t) i];
                if (incomingMatrix)
                    z += (incomingSlot == 1 ? cross1 : cross0)[(std::size_t) c][(std::size_t) i];
                y += fade * (z - y);
            }
            wet[c][i] = y;
        }
        delayWrite = (delayWrite + 1) & delayMask;
        if (fading)
        {
            fade += fadeStep;
            if (fade >= 1.0)
                finishFade();
        }
    }
}

int LinearPhaseEngine::checkPoints (const EqDesign& design, int n, std::array<FirDesigner::CheckPoint, FirDesigner::kMaxCheckPoints>& out) const noexcept
{
    // The window resolves about fs / N: only the low end and narrow bands can miss their shape. Points every
    // half octave there, one on every such band, and held points around them so a correction stays local.
    const double resolution = fs / n, top = 0.45 * fs;
    const double lowLimit = std::min (60.0 * resolution, 0.5 * top);
    int count = 0;
    auto add = [&] (double hz, bool held) {
        if (count < (int) out.size() && hz >= 8.0 && hz < top)
            out[(std::size_t) count++] = { hz, 0.0, held };
    };
    double f = 10.0;
    for (; f < lowLimit; f *= 1.41421356237)
        add (f, false);
    add (f, true);
    for (const auto& b : design.bands)
    {
        if (b.count == 0)
            continue;
        const double q = design.resolved.q[(std::size_t) (&b - design.bands.data())];
        const double width = b.hz / std::max (q, 0.5);
        if (b.hz >= lowLimit && width > 14.0 * resolution)
            continue;
        const double around = std::exp2 (std::clamp (1.5 / q, 0.12, 0.6));
        add (b.hz / around, b.hz / around > lowLimit);
        add (b.hz, false);
        add (b.hz * around, b.hz * around > lowLimit);
    }
    std::sort (out.begin(), out.begin() + count, [] (const auto& a, const auto& b) { return a.hz < b.hz; });
    // Points closer than 1/24 octave: the free one stays.
    int kept = 0;
    for (int i = 0; i < count; ++i)
    {
        const auto p = out[(std::size_t) i];
        if (kept > 0 && p.hz < out[(std::size_t) kept - 1].hz * 1.03)
        {
            if (out[(std::size_t) kept - 1].held)
                out[(std::size_t) kept - 1] = p;
            continue;
        }
        out[(std::size_t) kept++] = p;
    }
    for (int i = 0; i < kept; ++i)
    {
        auto& p = out[(std::size_t) i];
        p.targetDb = design.magnitudeDb (p.hz, StereoMode::Stereo, true);
        p.held = p.held || p.targetDb < -36.0; // deep in a cut there is nothing to correct
    }
    return kept;
}

void LinearPhaseEngine::load (int slot, const EqParameters& p, int code) noexcept
{
    const auto design = makeDesign (p, fs);
    const auto q = qualityOf (code);
    const int n = firLength (fs, q);
    auto& designer = designers[(std::size_t) static_cast<int> (q)];
    if (! designer.isPrepared() || designer.size() != n)
        designer.prepare (log2Of (n), kFirOversample); // first use of this quality (service thread or prepare time)
    if (channels > 1 && p.hasPlacedBands())
    {
        loadMatrix (slot, design, designer, code);
        return;
    }
    slotMatrix[(std::size_t) slot] = false;
    const int m = designer.gridSize();
    std::array<FirDesigner::CheckPoint, FirDesigner::kMaxCheckPoints> points;
    const int count = checkPoints (design, n, points);
    if (naturalOf (code))
    {
        // Natural phase: the analog prototype, magnitude and phase, delayed by a few samples.
        if (gridLL.size() < (std::size_t) (m / 2 + 1))
            gridLL.resize ((std::size_t) (m / 2 + 1));
        for (int k = 0; k <= m / 2; ++k)
            gridLL[(std::size_t) k] = design.stageAnalogResponse ((double) k * fs / m, StereoMode::Stereo);
        lastWorstPointDb = (float) designer.designNaturalCorrected (gridLL.data(), fs, naturalDelay (fs), kFirTaper, points.data(), count, ir.data());
    }
    else
    {
        if (magnitudeGrid.size() < (std::size_t) (m / 2 + 1))
            magnitudeGrid.resize ((std::size_t) (m / 2 + 1));
        for (int k = 0; k <= m / 2; ++k)
            magnitudeGrid[(std::size_t) k] = design.stageMagnitude ((double) k * fs / m, StereoMode::Stereo, true);
        lastWorstPointDb = (float) designer.designLinearCorrected (magnitudeGrid.data(), fs, kFirTaper, points.data(), count, ir.data());
    }
    for (int c = 0; c < channels; ++c)
        conv[(std::size_t) c].setImpulseResponse (slot, ir.data(), n);
    if (realisedIr.size() < (std::size_t) n * 4)
        realisedIr.resize ((std::size_t) n * 4);
    std::copy (ir.begin(), ir.begin() + n, realisedIr.begin());
}

void LinearPhaseEngine::publishRealised (const EqParameters& p, int n, int code) noexcept
{
    // Service thread (or prepare time): allocates on first use of a length.
    if (realisedNext == nullptr)
        realisedNext = std::make_unique<Realised>();
    auto& r = *realisedNext;
    const bool matrix = p.hasPlacedBands() && channels > 1, natural = naturalOf (code);
    const double latency = natural ? (double) naturalDelay (fs) : 0.5 * n;
    const int size = 2 * n;
    if (realisedFft == nullptr || realisedFft->size() != size)
    {
        realisedFft = std::make_unique<RealFft> (log2Of (size));
        realisedBins.assign ((std::size_t) n + 1, {});
    }
    std::vector<double> padded ((std::size_t) size, 0.0);
    const double top = 0.4999 * fs;
    // Logarithmic, then evenly spaced through the last eighth, where the response of a short FIR changes quickly.
    constexpr int kLog = Realised::kPoints - 160;
    for (int i = 0; i < Realised::kPoints; ++i)
        r.hz[(std::size_t) i] = (float) (i < kLog ? 8.0 * std::pow (0.88 * top / 8.0, (double) i / kLog) : top * (0.88 + 0.12 * (i - kLog) / (double) (Realised::kPoints - 1 - kLog)));
    r.has.fill (false);
    // What a placement hears, as a combination of the matrix elements LL, RR, LR, RL.
    struct View
    {
        StereoMode mode;
        double w[4];
    };
    static constexpr View views[] = { { StereoMode::Stereo, { 1.0, 0.0, 0.0, 0.0 } },
                                      { StereoMode::Left, { 1.0, 0.0, 0.0, 0.0 } },
                                      { StereoMode::Right, { 0.0, 1.0, 0.0, 0.0 } },
                                      { StereoMode::Mid, { 0.5, 0.5, 0.5, 0.5 } },
                                      { StereoMode::Side, { 0.5, 0.5, -0.5, -0.5 } } };
    std::vector<double> taps ((std::size_t) n);
    for (const auto& view : views)
    {
        if (matrix == (view.mode == StereoMode::Stereo))
            continue;
        const auto k = (std::size_t) static_cast<int> (view.mode);
        r.has[k] = true;
        for (int i = 0; i < n; ++i)
        {
            double v = 0.0;
            for (int e = 0; e < (matrix ? 4 : 1); ++e)
                v += view.w[e] * realisedIr[(std::size_t) (e * n + i)];
            taps[(std::size_t) i] = v;
        }
        std::copy (taps.begin(), taps.end(), padded.begin());
        realisedFft->forward (padded.data(), realisedBins.data());
        // The delay removed, the response is smooth between bins half as far apart as the FIR resolves: above the low
        // end, four-point interpolation; below, the exact sum over the taps.
        const double binHz = fs / size, exactBelow = 160.0 * binHz;
        auto at = [&] (double f) {
            if (f < exactBelow)
                return std::abs (FirDesigner::responseAt (taps.data(), n, f, fs, latency));
            const double x = f / binHz;
            const int j = std::min ((int) x, size / 2 - 2);
            const double t = x - j;
            auto bin = [&] (int q) { return realisedBins[(std::size_t) q] * std::polar (1.0, kTwoPi * q * latency / size); };
            const auto y0 = bin (j - 1), y1 = bin (j), y2 = bin (j + 1), y3 = bin (j + 2);
            const double c0 = -t * (t - 1.0) * (t - 2.0) / 6.0, c1 = (t + 1.0) * (t - 1.0) * (t - 2.0) / 2.0, c2 = -(t + 1.0) * t * (t - 2.0) / 2.0,
                         c3 = (t + 1.0) * t * (t - 1.0) / 6.0;
            return std::abs (c0 * y0 + c1 * y1 + c2 * y2 + c3 * y3);
        };
        for (int i = 0; i < Realised::kPoints; ++i)
            r.db[k][(std::size_t) i] = (float) (20.0 * std::log10 (std::max (at ((double) r.hz[(std::size_t) i]), 1.0e-9)));
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& s = p.bands[(std::size_t) b];
            const double f = std::min (s.frequency, top);
            r.bandDb[k][(std::size_t) b]
                = s.active() ? (float) (20.0 * std::log10 (std::max (std::abs (FirDesigner::responseAt (taps.data(), n, f, fs, latency)), 1.0e-9))) : 0.0f;
        }
    }
    r.curve = p;
    r.worstPointDb = lastWorstPointDb;
    r.quality = code; // quality, + kNaturalBit when natural
    r.valid = true;
    std::lock_guard<std::mutex> lock (realisedLock);
    r.version = realised.version + 1;
    std::swap (realised, r);
    realisedCounter.store (realised.version, std::memory_order_release);
}

void LinearPhaseEngine::getRealised (Realised& out) const
{
    std::lock_guard<std::mutex> lock (realisedLock);
    out = realised;
}

void LinearPhaseEngine::loadMatrix (int slot, const EqDesign& design, FirDesigner& designer, int code) noexcept
{
    // The 2 x 2 system per frequency, stages in kStageOrder as the cascades run them: T = stage * T. Linear phase:
    // the stage magnitudes (real); natural phase: the analog responses.
    using C = std::complex<double>;
    const bool natural = naturalOf (code);
    const int m = designer.gridSize(), points = m / 2 + 1, n = designer.size();
    if (gridLR.size() < (std::size_t) points)
        for (auto* g : { &gridLL, &gridLR, &gridRL, &gridRR })
            g->resize ((std::size_t) points);
    std::array<bool, kNumStereoModes> used {};
    for (int s = 0; s < kNumStereoModes; ++s)
        used[(std::size_t) s] = design.uses (kStageOrder[(std::size_t) s]);
    // LL, RR, LR (right input -> left output), RL (left input -> right output) at a frequency.
    auto compose = [&] (double f, C (&out)[4]) {
        const C one (1.0, 0.0), zero (0.0, 0.0);
        C t00 = one, t01 = zero, t10 = zero, t11 = one;
        for (int s = 0; s < kNumStereoModes; ++s)
        {
            if (! used[(std::size_t) s])
                continue;
            const auto mode = kStageOrder[(std::size_t) s];
            const C g = natural ? design.stageAnalogResponse (f, mode) : C (design.stageMagnitude (f, mode, true), 0.0);
            C a = g, b = zero, c = zero, d = g;
            switch (mode)
            {
                case StereoMode::Mid:   a = d = 0.5 * (g + one); b = c = 0.5 * (g - one); break;
                case StereoMode::Side:  a = d = 0.5 * (one + g); b = c = 0.5 * (one - g); break;
                case StereoMode::Left:  d = one; break;
                case StereoMode::Right: a = one; break;
                case StereoMode::Stereo:
                case StereoMode::Count: break;
            }
            const C n00 = a * t00 + b * t10, n01 = a * t01 + b * t11;
            const C n10 = c * t00 + d * t10, n11 = c * t01 + d * t11;
            t00 = n00;
            t01 = n01;
            t10 = n10;
            t11 = n11;
        }
        out[0] = t00;
        out[1] = t11;
        out[2] = t01;
        out[3] = t10;
    };
    for (int k = 0; k < points; ++k)
    {
        C t[4];
        compose ((double) k * fs / m, t);
        gridLL[(std::size_t) k] = t[0];
        gridRR[(std::size_t) k] = t[1];
        gridLR[(std::size_t) k] = t[2];
        gridRL[(std::size_t) k] = t[3];
    }
    // Each element corrected where the window would smooth it: the low end and narrow bands of any placement.
    std::array<FirDesigner::CheckPoint, FirDesigner::kMaxCheckPoints> check;
    const int count = checkPoints (design, n, check);
    std::array<C, FirDesigner::kMaxCheckPoints> wanted;
    const std::pair<const std::vector<C>*, PartitionedConvolver*> parts[] = { { &gridLL, &conv[0] }, { &gridRR, &conv[1] }, { &gridLR, &cross[0] }, { &gridRL, &cross[1] } };
    if (realisedIr.size() < (std::size_t) n * 4)
        realisedIr.resize ((std::size_t) n * 4);
    double worst = 0.0;
    int element = 0;
    for (const auto& [grid, convolver] : parts)
    {
        for (int i = 0; i < count; ++i)
        {
            C t[4];
            compose (check[(std::size_t) i].hz, t);
            wanted[(std::size_t) i] = t[element];
        }
        worst = std::max (worst, designer.designElement (grid->data(), fs, natural, naturalDelay (fs), kFirTaper, check.data(), wanted.data(), count, ir.data()));
        convolver->setImpulseResponse (slot, ir.data(), n);
        std::copy (ir.begin(), ir.begin() + n, realisedIr.begin() + (std::ptrdiff_t) element * n);
        ++element;
    }
    lastWorstPointDb = (float) (20.0 * std::log10 (1.0 + worst));
    slotMatrix[(std::size_t) slot] = true;
}

bool LinearPhaseEngine::service (const EqParameters& p) noexcept
{
    const int want = wantedQuality.load (std::memory_order_acquire);
    if (want < 0)
        return false;
    const int slot = freeSlot.load (std::memory_order_acquire);
    if (slot < 0)
        return false;
    const auto request = requestCounter.load (std::memory_order_acquire);
    if (haveDesigned && request == lastRequestServed && want == lastDesignedQuality && sameCurve (p, lastDesigned))
        return false;
    load (slot, p, want);
    lastDesigned = p;
    lastDesignedQuality = want;
    lastRequestServed = request;
    haveDesigned = true;
    readyQuality.store (want, std::memory_order_relaxed);
    freeSlot.store (-1, std::memory_order_relaxed);
    readySlot.store (slot, std::memory_order_release);
    // After the hand-over, so the audio never waits for it: what the new response really does.
    publishRealised (p, firLength (fs, qualityOf (want)), want);
    return true;
}

void LinearPhaseEngine::designNow (const EqParameters& p, LinearQuality quality, bool natural) noexcept
{
    const int q = codeOf (quality, natural);
    load (0, p, q);
    for (auto& c : conv)
    {
        c.setSlotEnabled (0, true);
        c.setSlotEnabled (1, false);
    }
    for (auto& c : cross)
    {
        c.setSlotEnabled (0, slotMatrix[0]);
        c.setSlotEnabled (1, false);
    }
    crossFeeding = slotMatrix[0];
    crossFed = 1 << 30;
    activeSlot = 0;
    activeQuality = q;
    incomingSlot = -1;
    playing = true;
    feeding = true;
    fed = 1 << 30; // prepare time: nothing to wait for (the histories start from silence, as playback does)
    pendingSwitch = fading = false;
    requestedQuality = -1;
    readySlot.store (-1);
    lastDesigned = p;
    lastDesignedQuality = q;
    lastRequestServed = requestCounter.load();
    haveDesigned = true;
    publishRealised (p, firLength (fs, quality), q);
    offer (1);
    reset();
}

} // namespace zygote::eq::dsp
