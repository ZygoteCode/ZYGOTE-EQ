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
    const auto points = (std::size_t) (nMax * kFirOversample / 2 + 1);
    groupMagnitude.assign (points * (std::size_t) kNumStereoModes, 1.0);
    for (auto* g : { &gridLL, &gridLR, &gridRL, &gridRR })
        g->assign (points, 0.0);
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

bool LinearPhaseEngine::sameCurve (const EqParameters& a, const EqParameters& b) noexcept
{
    const bool plain = a.layout == b.layout && a.mode == b.mode && a.activeGains() == b.activeGains() && a.width == b.width && a.scale == b.scale
                       && a.hpOn == b.hpOn && a.hpFreq == b.hpFreq && a.hpSlope == b.hpSlope && a.lpOn == b.lpOn && a.lpFreq == b.lpFreq
                       && a.lpSlope == b.lpSlope;
    if (! plain)
        return false;
    const auto layout = (std::size_t) static_cast<int> (a.layout);
    if (a.routes[layout] != b.routes[layout])
        return false;
    // With per-fader placement the stereo mode is part of the response (it places the Global faders).
    return ! (a.hasRoutedFaders() || b.hasRoutedFaders()) || a.stereo == b.stereo;
}

void LinearPhaseEngine::load (int slot, const EqParameters& p, GraphicSolver& solver, int code) noexcept
{
    if (channels > 1 && p.hasRoutedFaders())
    {
        loadMatrix (slot, p, solver, code);
        return;
    }
    slotMatrix[(std::size_t) slot] = false;
    const auto design = makeDesign (p, fs, solver);
    const auto q = qualityOf (code);
    const int qi = static_cast<int> (q);
    const int n = firLength (fs, q);
    auto& designer = designers[(std::size_t) qi];
    if (! designer.isPrepared() || designer.size() != n)
        designer.prepare (log2Of (n), kFirOversample); // first use of this quality (service thread or prepare time)
    const auto& bl = bandLayout (p.layout);
    if (naturalOf (code))
    {
        // Natural phase: the analog prototype, magnitude and phase, delayed by a few samples; corrected at the
        // fader centres like the linear design (the correction scales the magnitude, the phase stays analog).
        const int m = designer.gridSize();
        if (naturalGrid.size() < (std::size_t) (m / 2 + 1))
            naturalGrid.resize ((std::size_t) (m / 2 + 1)); // first natural design (service thread or prepare time)
        for (int k = 0; k <= m / 2; ++k)
            naturalGrid[(std::size_t) k] = design.analogResponse ((double) k * fs / m);
        lastWorstCentreDb = (float) designer.designNaturalCorrected (naturalGrid.data(), design, fs, naturalDelay (fs), kFirTaper,
                                                                    bl.centreHz.data(), bl.numBands, ir.data());
    }
    else
        // Window method, pre-compensated so the FIR meets the design at the fader centres (never worse).
        lastWorstCentreDb = (float) designer.designLinearCorrected (design, fs, kFirTaper, bl.centreHz.data(), bl.numBands, ir.data());
    for (int c = 0; c < channels; ++c)
        conv[(std::size_t) c].setImpulseResponse (slot, ir.data(), n);
}

void LinearPhaseEngine::publishRealised (int n, int code) noexcept
{
    Realised r;
    const double top = 0.49 * fs;
    for (int i = 0; i < Realised::kPoints; ++i)
    {
        const double f = 10.0 * std::pow (top / 10.0, (double) i / (Realised::kPoints - 1));
        const double a = naturalOf (code) ? FirDesigner::magnitudeAt (ir.data(), n, f, fs)
                                          : std::abs (FirDesigner::symmetricAmplitude (ir.data(), n, f, fs));
        r.hz[(std::size_t) i] = (float) f;
        r.db[(std::size_t) i] = (float) (20.0 * std::log10 (std::max (a, 1.0e-9)));
    }
    r.worstCentreDb = lastWorstCentreDb;
    r.quality = code; // quality, + kNaturalBit when natural
    r.valid = true;
    std::lock_guard<std::mutex> lock (realisedLock);
    r.version = realised.version + 1;
    realised = r;
}

void LinearPhaseEngine::getRealised (Realised& out) const
{
    std::lock_guard<std::mutex> lock (realisedLock);
    out = realised;
}

void LinearPhaseEngine::loadMatrix (int slot, const EqParameters& p, GraphicSolver& solver, int code) noexcept
{
    const auto q = qualityOf (code);
    if (naturalOf (code))
    {
        loadMatrixNatural (slot, p, solver, q);
        return;
    }
    const int qi = static_cast<int> (q);
    const int n = firLength (fs, q);
    auto& designer = designers[(std::size_t) qi];
    if (! designer.isPrepared() || designer.size() != n)
        designer.prepare (log2Of (n), kFirOversample);
    const int m = designer.gridSize(), points = m / 2 + 1;
    // |H| of every placement group (1 where a group is empty), each solved by ZPBA on its own faders.
    std::array<bool, kNumStereoModes> present {};
    present[(std::size_t) static_cast<int> (p.stereo)] = true;
    for (int b = 0; b < bandLayout (p.layout).numBands; ++b)
        present[(std::size_t) static_cast<int> (p.routeOf (b))] = true;
    for (int r = 0; r < kNumStereoModes; ++r)
    {
        double* mag = groupMagnitude.data() + (std::size_t) r * (std::size_t) points;
        if (present[(std::size_t) r])
            FirDesigner::sampleMagnitude (makeDesign (placementGroup (p, static_cast<StereoMode> (r)), fs, solver), fs, m, mag);
        else
            std::fill (mag, mag + points, 1.0);
    }
    // The 2 x 2 system per frequency, stages in the order the minimum-phase path runs them: the stereo
    // mode's group first, then the other placements by index (Stereo, Mid, Side, Left, Right).
    std::array<int, kNumStereoModes> order {};
    int count = 0;
    order[(std::size_t) count++] = static_cast<int> (p.stereo);
    for (int r = 0; r < kNumStereoModes; ++r)
        if (r != static_cast<int> (p.stereo) && present[(std::size_t) r])
            order[(std::size_t) count++] = r;
    for (int k = 0; k < points; ++k)
    {
        double t00 = 1.0, t01 = 0.0, t10 = 0.0, t11 = 1.0;
        for (int s = 0; s < count; ++s)
        {
            const int r = order[(std::size_t) s];
            const double g = groupMagnitude[(std::size_t) r * (std::size_t) points + (std::size_t) k];
            double a = g, b = 0.0, c = 0.0, d = g; // Stereo
            switch (static_cast<StereoMode> (r))
            {
                case StereoMode::Mid:   a = d = 0.5 * (g + 1.0); b = c = 0.5 * (g - 1.0); break;
                case StereoMode::Side:  a = d = 0.5 * (1.0 + g); b = c = 0.5 * (1.0 - g); break;
                case StereoMode::Left:  a = g; b = c = 0.0; d = 1.0; break;
                case StereoMode::Right: a = 1.0; b = c = 0.0; d = g; break;
                case StereoMode::Stereo:
                case StereoMode::Count:
                default: break;
            }
            // T = stage * T
            const double n00 = a * t00 + b * t10, n01 = a * t01 + b * t11;
            const double n10 = c * t00 + d * t10, n11 = c * t01 + d * t11;
            t00 = n00; t01 = n01; t10 = n10; t11 = n11;
        }
        gridLL[(std::size_t) k] = t00;
        gridLR[(std::size_t) k] = t01; // right input -> left output
        gridRL[(std::size_t) k] = t10; // left input -> right output
        gridRR[(std::size_t) k] = t11;
    }
    designer.designLinearWindowedFromGrid (gridLL.data(), kFirTaper, ir.data());
    conv[0].setImpulseResponse (slot, ir.data(), n);
    designer.designLinearWindowedFromGrid (gridRR.data(), kFirTaper, ir.data());
    conv[1].setImpulseResponse (slot, ir.data(), n);
    designer.designLinearWindowedFromGrid (gridLR.data(), kFirTaper, ir.data());
    cross[0].setImpulseResponse (slot, ir.data(), n);
    designer.designLinearWindowedFromGrid (gridRL.data(), kFirTaper, ir.data());
    cross[1].setImpulseResponse (slot, ir.data(), n);
    slotMatrix[(std::size_t) slot] = true;
}

void LinearPhaseEngine::loadMatrixNatural (int slot, const EqParameters& p, GraphicSolver& solver, LinearQuality q) noexcept
{
    // As loadMatrix, with each placement group's analog response (magnitude and phase) instead of |H|:
    // the 2 x 2 composition is the same algebra over complex numbers.
    const int qi = static_cast<int> (q);
    const int n = firLength (fs, q);
    auto& designer = designers[(std::size_t) qi];
    if (! designer.isPrepared() || designer.size() != n)
        designer.prepare (log2Of (n), kFirOversample);
    const int m = designer.gridSize(), points = m / 2 + 1;
    if (cgridLL.size() < (std::size_t) points)
    {
        groupResponse.resize ((std::size_t) points * (std::size_t) kNumStereoModes);
        for (auto* g : { &cgridLL, &cgridLR, &cgridRL, &cgridRR })
            g->resize ((std::size_t) points);
    }
    std::array<bool, kNumStereoModes> present {};
    present[(std::size_t) static_cast<int> (p.stereo)] = true;
    for (int b = 0; b < bandLayout (p.layout).numBands; ++b)
        present[(std::size_t) static_cast<int> (p.routeOf (b))] = true;
    for (int r = 0; r < kNumStereoModes; ++r)
    {
        auto* h = groupResponse.data() + (std::size_t) r * (std::size_t) points;
        if (present[(std::size_t) r])
        {
            const auto design = makeDesign (placementGroup (p, static_cast<StereoMode> (r)), fs, solver);
            for (int k = 0; k < points; ++k)
                h[k] = design.analogResponse ((double) k * fs / m);
        }
        else
            std::fill (h, h + points, std::complex<double> (1.0, 0.0));
    }
    std::array<int, kNumStereoModes> order {};
    int count = 0;
    order[(std::size_t) count++] = static_cast<int> (p.stereo);
    for (int r = 0; r < kNumStereoModes; ++r)
        if (r != static_cast<int> (p.stereo) && present[(std::size_t) r])
            order[(std::size_t) count++] = r;
    using C = std::complex<double>;
    const C one (1.0, 0.0), zero (0.0, 0.0);
    for (int k = 0; k < points; ++k)
    {
        C t00 = one, t01 = zero, t10 = zero, t11 = one;
        for (int s = 0; s < count; ++s)
        {
            const int r = order[(std::size_t) s];
            const C g = groupResponse[(std::size_t) r * (std::size_t) points + (std::size_t) k];
            C a = g, b = zero, c = zero, d = g;
            switch (static_cast<StereoMode> (r))
            {
                case StereoMode::Mid:   a = d = 0.5 * (g + one); b = c = 0.5 * (g - one); break;
                case StereoMode::Side:  a = d = 0.5 * (one + g); b = c = 0.5 * (one - g); break;
                case StereoMode::Left:  a = g; b = c = zero; d = one; break;
                case StereoMode::Right: a = one; b = c = zero; d = g; break;
                case StereoMode::Stereo:
                case StereoMode::Count:
                default: break;
            }
            const C n00 = a * t00 + b * t10, n01 = a * t01 + b * t11;
            const C n10 = c * t00 + d * t10, n11 = c * t01 + d * t11;
            t00 = n00; t01 = n01; t10 = n10; t11 = n11;
        }
        cgridLL[(std::size_t) k] = t00;
        cgridLR[(std::size_t) k] = t01;
        cgridRL[(std::size_t) k] = t10;
        cgridRR[(std::size_t) k] = t11;
    }
    const int nd = naturalDelay (fs);
    designer.designFromComplexGrid (cgridLL.data(), nd, kFirTaper, ir.data());
    conv[0].setImpulseResponse (slot, ir.data(), n);
    designer.designFromComplexGrid (cgridRR.data(), nd, kFirTaper, ir.data());
    conv[1].setImpulseResponse (slot, ir.data(), n);
    designer.designFromComplexGrid (cgridLR.data(), nd, kFirTaper, ir.data());
    cross[0].setImpulseResponse (slot, ir.data(), n);
    designer.designFromComplexGrid (cgridRL.data(), nd, kFirTaper, ir.data());
    cross[1].setImpulseResponse (slot, ir.data(), n);
    slotMatrix[(std::size_t) slot] = true;
}

bool LinearPhaseEngine::service (const EqParameters& p, GraphicSolver& solver) noexcept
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
    load (slot, p, solver, want);
    lastDesigned = p;
    lastDesignedQuality = want;
    lastRequestServed = request;
    haveDesigned = true;
    readyQuality.store (want, std::memory_order_relaxed);
    freeSlot.store (-1, std::memory_order_relaxed);
    readySlot.store (slot, std::memory_order_release);
    // After the hand-over, so the audio never waits for it: what the new response really does.
    if (! slotMatrix[(std::size_t) slot])
        publishRealised (firLength (fs, qualityOf (want)), want);
    return true;
}

void LinearPhaseEngine::designNow (const EqParameters& p, GraphicSolver& solver, LinearQuality quality, bool natural) noexcept
{
    const int q = codeOf (quality, natural);
    load (0, p, solver, q);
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
    if (! slotMatrix[0])
        publishRealised (firLength (fs, quality), q);
    offer (1);
    reset();
}

} // namespace zygote::eq::dsp
