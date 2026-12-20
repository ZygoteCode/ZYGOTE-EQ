#include "DSP/PhaseEngine/LinearPhaseEngine.h"

#include <algorithm>

namespace zygote::eq::dsp
{
namespace
{
    constexpr std::array<int, kNumLinearQualities> kBaseLength { 4096, 8192, 16384, 32768 };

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

int LinearPhaseEngine::latencyFor (double fs, LinearQuality q) noexcept
{
    return firLength (fs, q) / 2; // the direct head of the convolver adds no latency
}

void LinearPhaseEngine::prepare (double sampleRate, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    const int nMax = firLength (fs, static_cast<LinearQuality> (kNumLinearQualities - 1));
    for (auto& c : conv)
    {
        c.prepare (kBlock, nMax, true);
        c.setSlotEnabled (0, false);
        c.setSlotEnabled (1, false);
    }
    ir.assign ((std::size_t) nMax, 0.0);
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
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0);
    delayWrite = 0;
}

int LinearPhaseEngine::latencySamples() const noexcept
{
    return playing ? latencyFor (fs, activeQuality) : 0;
}

void LinearPhaseEngine::offer (int slot) noexcept
{
    offeredSlot = slot;
    freeSlot.store (slot, std::memory_order_release);
}

void LinearPhaseEngine::setTarget (bool wanted, LinearQuality q) noexcept
{
    wantedQuality.store (wanted ? static_cast<int> (q) : -1, std::memory_order_release);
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
    if (! satisfied && requestedQuality != static_cast<int> (q))
    {
        requestedQuality = static_cast<int> (q);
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
            incomingQuality = static_cast<LinearQuality> (readyQuality.load (std::memory_order_relaxed));
            offeredSlot = -1;
            if (requestedQuality == static_cast<int> (incomingQuality))
                requestedQuality = -1;
            for (auto& c : conv)
                c.setSlotEnabled (r, true);
        }
    }
    const bool historyFull = fed >= firLength (fs, incomingQuality) + kBlock;
    if (incomingSlot >= 0 && ! fading && ! pendingSwitch && conv[0].isSlotValid (incomingSlot) && historyFull)
    {
        if (playing && incomingQuality == activeQuality)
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
        for (auto& c : conv)
            c.setSlotEnabled (old, false);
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
        for (auto& c : conv)
            c.setSlotEnabled (activeSlot, false); // parked: kept, not computed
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
            if (fading)
            {
                const auto& b = incomingSlot == 1 ? out1[(std::size_t) c] : out0[(std::size_t) c];
                y += fade * (b[(std::size_t) i] - y);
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
    return a.layout == b.layout && a.mode == b.mode && a.activeGains() == b.activeGains() && a.width == b.width && a.scale == b.scale
           && a.hpOn == b.hpOn && a.hpFreq == b.hpFreq && a.hpSlope == b.hpSlope && a.lpOn == b.lpOn && a.lpFreq == b.lpFreq
           && a.lpSlope == b.lpSlope;
}

void LinearPhaseEngine::load (int slot, const EqParameters& p, GraphicSolver& solver, LinearQuality q) noexcept
{
    const auto design = makeDesign (p, fs, solver);
    const int qi = static_cast<int> (q);
    const int n = firLength (fs, q);
    auto& designer = designers[(std::size_t) qi];
    if (! designer.isPrepared() || designer.size() != n)
        designer.prepare (log2Of (n), kFirOversample); // first use of this quality (service thread or prepare time)
    designer.designLinearWindowed (design, fs, kFirTaper, ir.data());
    for (int c = 0; c < channels; ++c)
        conv[(std::size_t) c].setImpulseResponse (slot, ir.data(), n);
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
    load (slot, p, solver, static_cast<LinearQuality> (want));
    lastDesigned = p;
    lastDesignedQuality = want;
    lastRequestServed = request;
    haveDesigned = true;
    readyQuality.store (want, std::memory_order_relaxed);
    freeSlot.store (-1, std::memory_order_relaxed);
    readySlot.store (slot, std::memory_order_release);
    return true;
}

void LinearPhaseEngine::designNow (const EqParameters& p, GraphicSolver& solver, LinearQuality q) noexcept
{
    load (0, p, solver, q);
    for (auto& c : conv)
    {
        c.setSlotEnabled (0, true);
        c.setSlotEnabled (1, false);
    }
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
    lastDesignedQuality = static_cast<int> (q);
    lastRequestServed = requestCounter.load();
    haveDesigned = true;
    offer (1);
    reset();
}

} // namespace zygote::eq::dsp
