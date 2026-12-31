#include "UI/GraphScene.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::ui
{
using namespace dsp;
using render::Pt;
using render::Rgba;

Rgba frequencyColour (double hz, bool colourBlind) noexcept
{
    struct Stop
    {
        float octave, r, g, b;
    };
    // Warm lows to violet highs, about equally bright.
    static constexpr Stop normal[] { { 4.3f, 1.00f, 0.33f, 0.31f }, { 5.9f, 1.00f, 0.49f, 0.24f }, { 7.2f, 1.00f, 0.72f, 0.25f },
                                     { 8.6f, 0.74f, 0.88f, 0.33f }, { 10.0f, 0.27f, 0.90f, 0.60f }, { 11.3f, 0.22f, 0.82f, 0.96f },
                                     { 12.55f, 0.40f, 0.61f, 1.00f }, { 13.6f, 0.64f, 0.48f, 1.00f }, { 14.4f, 0.92f, 0.45f, 0.94f } };
    // Orange, yellow, light, sky blue, blue: ordered in brightness and in the blue-yellow direction, which every
    // common form of colour blindness keeps.
    static constexpr Stop safe[] { { 4.3f, 0.84f, 0.37f, 0.02f }, { 6.5f, 0.92f, 0.60f, 0.02f }, { 8.5f, 0.95f, 0.87f, 0.30f }, { 10.0f, 0.90f, 0.93f, 0.90f },
                                   { 11.5f, 0.50f, 0.80f, 0.97f }, { 13.0f, 0.25f, 0.60f, 0.95f }, { 14.4f, 0.20f, 0.42f, 0.88f } };
    const auto l = (float) std::log2 (std::max (1.0, hz));
    auto pick = [l] (const Stop* s, int n) {
        if (l <= s[0].octave)
            return Rgba { s[0].r, s[0].g, s[0].b, 1.0f };
        for (int i = 1; i < n; ++i)
            if (l <= s[i].octave)
            {
                const float t = (l - s[i - 1].octave) / (s[i].octave - s[i - 1].octave);
                return Rgba { s[i - 1].r + t * (s[i].r - s[i - 1].r), s[i - 1].g + t * (s[i].g - s[i - 1].g), s[i - 1].b + t * (s[i].b - s[i - 1].b), 1.0f };
            }
        return Rgba { s[n - 1].r, s[n - 1].g, s[n - 1].b, 1.0f };
    };
    return colourBlind ? pick (safe, (int) std::size (safe)) : pick (normal, (int) std::size (normal));
}

GraphScene::GraphScene (ZygoteEqProcessor& p) : processor (p), reader (p.getValueTreeState())
{
    fifo.resize (4096);
}

bool GraphScene::ease (float& value, float target, double dt, double tau) noexcept
{
    if (value == target)
        return false;
    value = target + (value - target) * (float) std::exp (-dt / std::max (tau, 1.0e-4));
    if (std::abs (value - target) < 2.0e-3f)
    {
        value = target;
        return false;
    }
    moving = true;
    return true;
}

double GraphScene::pointDb (const BandView& v) const noexcept
{
    auto s = v.shown;
    s.gainDb *= shownParameters.scale;
    double y = pointLevelDb (s);
    if (v.morph < 1.0f)
    {
        auto b = v.before;
        b.gainDb = shapeHasGain (b.shape) ? b.gainDb * shownParameters.scale : 0.0;
        const double t = v.morph * v.morph * (3.0 - 2.0 * v.morph);
        y = pointLevelDb (b) + t * (y - pointLevelDb (b));
    }
    return y;
}

Pt GraphScene::nodeAt (int band) const noexcept
{
    const auto& v = bands[(std::size_t) band];
    return { plane.x (v.shown.frequency), std::clamp (plane.y (pointDb (v)), plane.top + 3.0f, plane.bottom() - 3.0f) };
}

float GraphScene::curveY (float db) const noexcept
{
    return std::clamp (plane.y (db), plane.top - 2.0f, plane.bottom() + 2.0f);
}

float GraphScene::edgeFade (float y) const noexcept
{
    return std::clamp ((plane.bottom() + 1.0f - y) / 14.0f, 0.0f, 1.0f) * std::clamp ((y - plane.top + 1.0f) / 8.0f, 0.0f, 1.0f);
}

double GraphScene::drawnCurveDb (double f, StereoMode placement) const noexcept
{
    const auto p = (std::size_t) static_cast<int> (placement);
    return onLine (placedUsed[p] ? placedLive[p] : placedLive[0], f);
}

double GraphScene::onLine (const std::vector<float>& c, double f) const noexcept
{
    if (c.empty() || c.size() != hz.size())
        return 0.0;
    const auto it = std::lower_bound (hz.begin(), hz.end(), f);
    if (it == hz.begin())
        return c.front();
    if (it == hz.end())
        return c.back();
    const auto i = (std::size_t) (it - hz.begin());
    const double t = std::log (f / hz[i - 1]) / std::log (hz[i] / hz[i - 1]);
    return c[i - 1] + t * (c[i] - c[i - 1]);
}

void GraphScene::copySpectrum (std::vector<float>& f, std::vector<float>& db) const
{
    const std::lock_guard<std::mutex> guard (spectrumLock);
    f = sharedHz;
    db = sharedDb;
}

bool GraphScene::hasNews() noexcept
{
    // The rings are emptied while the picture rests; silence is no news.
    auto heard = [this] (SpscRing& ring, LiveSpectrum& a) {
        bool sound = false;
        for (int got; (got = ring.pop (fifo.data(), (int) fifo.size())) > 0;)
        {
            for (int i = 0; i < got && ! sound; ++i)
                sound = std::abs (fifo[(std::size_t) i]) > 1.0e-5f;
            if (sound && ! a.levels().empty())
                a.push (fifo.data(), got);
        }
        return sound;
    };
    bool news = heard (processor.getAnalyzerInput(), pre);
    news = heard (processor.getAnalyzerOutput(), post) || news;
    news = heard (processor.getAnalyzerSidechain(), side) || news;
    if (news)
        return true;
    const auto now = blind ? reader.read() : processor.heardParameters();
    if (! (now.bands == live.bands && now.model == live.model && now.scale == live.scale && now.phase == live.phase && now.bypass == live.bypass
           && now.linearQuality == live.linearQuality && now.outputGainDb == live.outputGainDb && now.inputGainDb == live.inputGainDb))
        return true;
    return processor.getCurrentSampleRate() != sampleRate || (isFirPhase (live.phase) && processor.linearRealisedVersion() != realisedVersion);
}

void GraphScene::readAudio (double now, double dt, const GraphState& s)
{
    const double fs = processor.getCurrentSampleRate();
    if (fs != sampleRate)
    {
        sampleRate = fs;
        curvesDirty = true;
    }
    const LiveSpectrum::Settings set { s.options.resolution, (double) s.options.smoothing, (double) s.options.fall };
    for (auto* a : { &pre, &post, &side })
        if (a->sampleRate() != fs || ! (a->getSettings() == set) || a->levels().empty())
            a->configure (fs, set);
    const int n = std::max (2, (int) (plane.width / 2.0f) + 1);
    if ((int) spectrumHz.size() != n || ! (spectrumPlane == plane) || spectrumSafe != colourBlind)
    {
        spectrumPlane = plane;
        spectrumSafe = colourBlind;
        spectrumHz.resize ((std::size_t) n);
        spectrumOctave.resize ((std::size_t) n);
        spectrumColour.resize ((std::size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const auto k = (std::size_t) i;
            const double f = plane.hz (plane.left + plane.width * (float) i / (float) (n - 1));
            spectrumHz[k] = (float) f;
            spectrumOctave[k] = (float) std::log2 (f / 1000.0);
            spectrumColour[k] = colourAt (f);
        }
        for (auto* a : { &pre, &post, &side })
            a->setFrequencies (spectrumHz);
    }
    const bool feed = ! s.options.frozen;
    bool any = false;
    auto drain = [&] (SpscRing& ring, LiveSpectrum& a, bool shown, double every) {
        for (int got; (got = ring.pop (fifo.data(), (int) fifo.size())) > 0;)
        {
            any = true;
            if (feed && shown)
                a.push (fifo.data(), got);
        }
        if (feed && shown)
        {
            a.update (dt, every);
            if (a.isAlive())
                moving = true;
        }
    };
    drain (processor.getAnalyzerInput(), pre, s.options.showPre, 1.0 / 70.0); // the quiet one behind: half as many transforms
    drain (processor.getAnalyzerOutput(), post, true, 1.0 / 140.0);
    drain (processor.getAnalyzerSidechain(), side, s.options.showSidechain, 1.0 / 70.0);
    heardAudio = any;

    if (now - sharedAt > 0.05)
    {
        sharedAt = now;
        const std::lock_guard<std::mutex> guard (spectrumLock);
        sharedHz = spectrumHz;
        sharedDb = post.levels();
    }

    auto& m = processor.getMeters();
    const bool mono = m.numChannels.load (std::memory_order_relaxed) < 2;
    const float peaks[4] { MeterState::take (m.inputPeak[0]), MeterState::take (m.inputPeak[mono ? 0 : 1]), MeterState::take (m.outputPeak[0]),
                           MeterState::take (m.outputPeak[mono ? 0 : 1]) };
    for (int i = 0; i < 4; ++i)
    {
        const auto k = (std::size_t) i;
        const float db = peaks[i] > 1.0e-6f ? 20.0f * std::log10 (peaks[i]) : -120.0f;
        meterDb[k] = std::max (db, meterDb[k] - (float) (26.0 * dt));
        if (mono && i % 2 == 1)
            meterDb[k] = meterDb[k - 1];
        if (meterDb[k] >= meterHold[k])
        {
            meterHold[k] = meterDb[k];
            meterHoldAt[k] = now;
        }
        else if (now - meterHoldAt[k] > 1.4)
            meterHold[k] = std::max (meterDb[k], meterHold[k] - (float) (18.0 * dt));
        if (meterHold[k] > -75.0f)
            moving = true;
    }
    const float tp = MeterState::take (m.outputTruePeak), tpDb = tp > 1.0e-6f ? 20.0f * std::log10 (tp) : -120.0f;
    peakDb = std::max ({ peakDb, tpDb, meterDb[2], meterDb[3] });
    loudness = m.outShortTerm.load (std::memory_order_relaxed);
}

void GraphScene::burst (Pt at, Rgba colour)
{
    if (! motion || (int) sparks.size() > 400)
        return;
    for (int i = 0; i < 26; ++i)
    {
        const float a = random.nextFloat() * 6.2831853f, v = 60.0f + 240.0f * random.nextFloat();
        sparks.push_back ({ at.x, at.y, v * std::cos (a), v * std::sin (a) - 60.0f, 0.0f, 0.35f + 0.45f * random.nextFloat(), 1.2f + 2.2f * random.nextFloat(), colour });
    }
}

void GraphScene::glide (double now, double dt, const GraphState& s)
{
    motion = s.options.motion;
    colourBlind = s.colourBlind;
    // The view.
    {
        auto want = s.plane;
        auto old = plane;
        if (! planeKnown || ! motion)
        {
            plane = want;
            planeKnown = true;
        }
        else
        {
            const double k = std::exp (-dt / 0.055);
            auto step = [&] (double from, double to, double eps) {
                const double v = to + (from - to) * k;
                if (std::abs (v - to) < eps)
                    return to;
                moving = true;
                return v;
            };
            plane = want;
            if (old.top == want.top && old.height == want.height && old.right() == want.right())
            {
                plane.left = (float) step (old.left, want.left, 0.2);
                plane.width = want.right() - plane.left;
            }
            plane.lowHz = std::exp (step (std::log (old.lowHz), std::log (want.lowHz), 2.0e-4));
            plane.highHz = std::exp (step (std::log (old.highHz), std::log (want.highHz), 2.0e-4));
            if (std::abs (plane.lowHz - want.lowHz) < 1.0e-9 * want.lowHz)
                plane.lowHz = want.lowHz;
            if (std::abs (plane.highHz - want.highHz) < 1.0e-9 * want.highHz)
                plane.highHz = want.highHz;
            plane.rangeDb = (float) step (old.rangeDb, want.rangeDb, 5.0e-3);
            plane.spectrumTopDb = (float) step (old.spectrumTopDb, want.spectrumTopDb, 5.0e-2);
            plane.spectrumSpanDb = (float) step (old.spectrumSpanDb, want.spectrumSpanDb, 5.0e-2);
        }
        if (! (plane == old))
            curvesDirty = true;
    }

    const bool opening = now - startedAt < 0.25;
    int born = 0, gone = 0;
    for (int k = 0; k < kNumBands; ++k)
    {
        const auto& w = live.bands[(std::size_t) k];
        const auto& v = bands[(std::size_t) k];
        born += w.used && (! v.present || v.dying) ? 1 : 0;
        gone += ! w.used && v.present && ! v.dying ? 1 : 0;
    }
    const auto& meters = processor.getMeters();
    dynamicNow = false;
    for (int k = 0; k < kNumBands; ++k)
    {
        const auto i = (std::size_t) k;
        auto& v = bands[i];
        const auto& w = live.bands[i];
        if (w.used && (! v.present || v.dying))
        {
            const bool fresh = ! v.present;
            v.present = true;
            v.dying = false;
            if (fresh)
            {
                v.shown = w;
                v.life = opening || ! motion ? 1.0f : 0.0f;
                v.active = w.on ? 1.0f : 0.0f;
                v.morph = 1.0f;
                v.size = {};
                v.hover = v.select = v.focus = v.handles = 0.0f;
                v.bornAt = now;
            }
            curvesDirty = true;
            if (! opening && motion && born <= 3)
                waves.push_back ({ plane.x (w.frequency), plane.y (pointLevelDb (w)), 0.0f, 1.0f, colourAt (w.frequency) });
        }
        if (! w.used && v.present && ! v.dying)
        {
            v.dying = true;
            curvesDirty = true;
            if (gone <= 3)
                burst (nodeAt (k), colourAt (v.shown.frequency));
        }
        if (! v.present)
            continue;
        if (v.dying)
        {
            if (! ease (v.life, 0.0f, dt, motion ? 0.05 : 0.0001))
            {
                v = {};
                curvesDirty = true;
                continue;
            }
            curvesDirty = true;
        }
        else if (ease (v.life, 1.0f, dt, 0.07))
            curvesDirty = true;

        if (! v.dying)
        {
            const bool held = s.held[i] || ! motion;
            auto& a = v.shown;
            const auto old = a;
            if (w.shape != a.shape || w.slope != a.slope || w.placement != a.placement)
            {
                v.before = a;
                v.morph = motion ? 0.0f : 1.0f;
                a.shape = w.shape;
                a.slope = w.slope;
                a.placement = w.placement;
            }
            const double rest = held ? 0.0 : std::exp (-dt / 0.045);
            auto log = [&] (double& value, double target) {
                const double d = std::log (value / target) * rest;
                value = std::abs (d) < 2.0e-4 ? target : target * std::exp (d);
            };
            auto lin = [&] (double& value, double target) {
                const double d = (value - target) * rest;
                value = std::abs (d) < 2.0e-3 ? target : target + d;
            };
            log (a.frequency, w.frequency);
            log (a.q, w.q);
            lin (a.gainDb, w.gainDb);
            lin (a.rangeDb, w.rangeDb);
            lin (a.thresholdDb, w.thresholdDb);
            a.used = true;
            a.on = w.on;
            a.detection = w.detection;
            a.attackMs = w.attackMs;
            a.releaseMs = w.releaseMs;
            a.sidechain = w.sidechain;
            a.classic = w.classic;
            a.autoTime = w.autoTime;
            a.speed = w.speed;
            a.spectral = w.spectral;
            a.freeDetection = w.freeDetection;
            log (a.steepness, w.steepness);
            lin (a.offsetDb, w.offsetDb);
            log (a.detectLowHz, w.detectLowHz);
            log (a.detectHighHz, w.detectHighHz);
            if (! (old == a))
            {
                curvesDirty = true;
                moving = true;
            }
            if (v.morph < 1.0f)
            {
                v.morph = std::min (1.0f, v.morph + (float) (dt / 0.22));
                curvesDirty = moving = true;
            }
            if (ease (v.active, w.on ? 1.0f : 0.0f, dt, 0.05))
                curvesDirty = true;
        }
        const bool hovered = s.hoverBand == k && s.hoverPart == Part::Node;
        ease (v.hover, hovered || (s.hoverBand == k && s.hoverPart == Part::Area) ? 1.0f : 0.0f, dt, 0.05);
        ease (v.select, s.selected[i] ? 1.0f : 0.0f, dt, 0.05);
        ease (v.focus, s.focus == k ? 1.0f : 0.0f, dt, 0.06);
        ease (v.handles, s.focus == k && ! s.wheel && ! v.dying ? 1.0f : 0.0f, dt, 0.06);
        const float wanted = v.dying ? 0.0f : 1.0f + (hovered ? 0.32f : 0.0f) + (s.selected[i] ? 0.16f : 0.0f) - (s.held[i] ? 0.14f : 0.0f);
        if (motion ? v.size.step (wanted, dt, 3.4f, 0.55f) : (v.size.x = wanted, false))
            moving = true;

        v.dynamic = ! v.dying && v.shown.dynamic();
        // Within the range that is set now, but not within one that still glides there: it would hold the curve back.
        const float gainNow = v.dynamic ? (float) playedGain (live.bands[i].dynamic() ? live.bands[i] : v.shown, meters.bandGainDb[i].load (std::memory_order_relaxed), live.scale) : 0.0f;
        const float d = v.dynamic ? gainNow : 0.0f;
        if (d != v.liveDb)
            curvesDirty = moving = true; // also in silence: a slow release goes on
        v.liveDb = d;
        v.actionDb = v.dynamic ? meters.bandActionDb[i].load (std::memory_order_relaxed) : 0.0f;
        dynamicNow = dynamicNow || v.liveDb != 0.0f;
        // The two heights of the zone glide between the measurements of the audio thread.
        const auto follow = [&] (float& value, float target, double tau) {
            if (target <= -100.0f || value <= -100.0f || ! motion)
                value = target;
            else if (value != target)
            {
                value = target + (value - target) * (float) std::exp (-dt / tau);
                if (std::abs (value - target) < 0.02f)
                    value = target;
                moving = true;
            }
        };
        const float level = v.dynamic ? meters.bandLevelDb[i].load (std::memory_order_relaxed) : -120.0f, from = v.levelDb;
        follow (v.levelDb, level, 0.012);
        follow (v.thresholdDb, v.dynamic ? meters.bandThresholdDb[i].load (std::memory_order_relaxed) : -120.0f, 0.040);
        if (v.dynamic && heardAudio)
        {
            // Where the level has been: it fades over four seconds, and a jump marks the way it took.
            const auto fade = (float) std::exp (-dt / 4.0);
            for (auto& h : v.heat)
                h *= fade;
            const auto bin = [] (float db) { return std::clamp ((int) ((db + 108.0f) / 1.5f), 0, kHeatBins - 1); };
            if (level > -100.0f)
            {
                const int a = bin (from > -100.0f ? std::min (from, level) : level), b = bin (std::max (from, level));
                for (int h = a; h <= b; ++h)
                    v.heat[(std::size_t) h] += (float) dt / (float) (b - a + 1);
            }
        }
    }
    traceTime += dt;
    if (traceTime > 0.5)
        traceTime = 0.5;
    while (traceTime >= 0.025)
    {
        traceTime -= 0.025;
        traceAt = (traceAt + 1) % Trace::kPoints;
        for (int k = 0; k < kNumBands; ++k)
        {
            const auto i = (std::size_t) k;
            auto& t = traces[i];
            const auto at = (std::size_t) traceAt;
            const bool on = bands[i].dynamic;
            t.level[at] = on ? meters.bandLevelDb[i].load (std::memory_order_relaxed) : -120.0f;
            t.start[at] = on ? meters.bandThresholdDb[i].load (std::memory_order_relaxed) : -120.0f;
            t.action[at] = on ? bands[i].actionDb : 0.0f;
        }
    }
    readBells();

    {
        const auto old = shownParameters.scale;
        const double t = live.scale + (shownParameters.scale - live.scale) * (motion ? std::exp (-dt / 0.045) : 0.0);
        shownParameters.scale = std::abs (t - live.scale) < 1.0e-4 ? live.scale : t;
        if (shownParameters.scale != old)
            curvesDirty = moving = true;
        if (shownParameters.model != live.model || shownParameters.phase != live.phase || shownParameters.linearQuality != live.linearQuality)
            curvesDirty = true;
        shownParameters.model = live.model;
        shownParameters.phase = live.phase;
        shownParameters.linearQuality = live.linearQuality;
    }
    ease (bypassShade, live.bypass ? 1.0f : 0.0f, dt, 0.08);
    ease (listenShade, s.listening.mode != Listening::Mode::Off ? 1.0f : 0.0f, dt, 0.05);
    ease (mouseLight, s.mouseInside ? 1.0f : 0.0f, dt, 0.09);
    ease (reveal, 1.0f, dt, motion ? 0.28 : 0.0001);
    if (s.mouseInside)
    {
        if (light.x < -500.0f || ! motion)
            light = s.mouse;
        const auto k = (float) std::exp (-dt / 0.035);
        light = { s.mouse.x + (light.x - s.mouse.x) * k, s.mouse.y + (light.y - s.mouse.y) * k };
        if (std::abs (light.x - s.mouse.x) + std::abs (light.y - s.mouse.y) > 0.2f)
            moving = true;
        else
            light = s.mouse;
    }
}

void GraphScene::readBells()
{
    constexpr auto relaxed = std::memory_order_relaxed;
    const auto& meters = processor.getMeters();
    if (grid == nullptr || grid->fs != sampleRate)
        grid = SpectralGrid::forRate (sampleRate);
    bool wanted = false;
    for (const auto& v : bands)
        wanted = wanted || (v.dynamic && zoneFollowsSpectrum (v.shown));
    for (int p = 0; p < kNumStereoModes; ++p)
    {
        const auto i = (std::size_t) p;
        const bool on = wanted && meters.spectralActing[i].load (relaxed);
        if (on != ringing[i])
            curvesDirty = true;
        ringing[i] = on;
        if (! on)
            continue;
        dynamicNow = true;
        for (std::size_t c = 0; c < bells[i].size(); ++c)
            if (const float g = meters.spectralGainDb[i][c].load (relaxed); g != bells[i][c])
            {
                bells[i][c] = g;
                curvesDirty = moving = true;
            }
    }
}

void GraphScene::computeSamples (bool fir)
{
    const double nyquist = 0.5 * sampleRate;
    std::vector<std::pair<float, double>> points; // x, exact frequency
    points.reserve ((std::size_t) plane.width + 64);
    // The bells of the spectral bands are narrow: a point on every pixel follows them.
    const bool narrow = std::any_of (ringing.begin(), ringing.end(), [] (bool on) { return on; });
    const int n = std::max (2, (int) (plane.width / (narrow ? 1.0f : 2.0f)) + 1);
    for (int i = 0; i < n; ++i)
    {
        const float x = plane.left + plane.width * (float) i / (float) (n - 1);
        points.emplace_back (x, plane.hz (x));
    }
    for (const auto& v : bands)
    {
        if (! v.present)
            continue;
        const float c = plane.x (v.shown.frequency);
        points.emplace_back (c, v.shown.frequency);
        const bool sharp = v.shown.q > 2.5 || v.shown.slope > 24 || v.shown.shape == BandShape::Notch || v.shown.shape == BandShape::BandPass;
        if (sharp)
            for (float d : { 0.25f, 0.5f, 0.75f, 1.0f, 1.4f, 1.8f, 2.4f, 3.0f, 3.7f })
                for (float x : { c - d, c + d })
                    points.emplace_back (x, plane.hz (x));
    }
    if (nyquist < plane.highHz)
        points.emplace_back (plane.x (nyquist), nyquist);
    std::sort (points.begin(), points.end());
    // Between two points the picture is a straight line. Where the curve bends more than such a line can follow
    // (sharp bands, resonances) there are more of them: it stays within about a hundredth of a dB.
    {
        const auto level = [&] (double f) {
            const double sine = std::sin (kPi * std::min (f / sampleRate, 0.5)), s2 = sine * sine;
            double power1 = 1.0;
            for (const auto& b : design.get().bands)
                if (b.count > 0)
                    power1 *= fir ? b.analogPower (f) : b.digitalPower (s2);
            return std::max (-60.0, fastPowerDb (power1));
        };
        const auto count = points.size();
        std::vector<double> y (count);
        for (std::size_t i = 0; i < count; ++i)
            y[i] = level (std::min (points[i].second, nyquist));
        const auto bend = [&] (std::size_t i) {
            if (i == 0 || i + 1 >= count)
                return 0.0;
            const double l = points[i].first - points[i - 1].first, r = points[i + 1].first - points[i].first;
            if (l < 0.05 || r < 0.05)
                return 0.0;
            return std::abs ((y[i + 1] - y[i]) / r - (y[i] - y[i - 1]) / l) / (l + r); // half the second derivative, dB per square pixel
        };
        for (std::size_t i = 0; i + 1 < count; ++i)
        {
            const double width = points[i + 1].first - points[i].first, error = std::max (bend (i), bend (i + 1)) * width * width * 0.25;
            const int pieces = std::clamp ((int) std::ceil (std::sqrt (error / 0.008)), 1, 12);
            for (int k = 1; k < pieces; ++k)
            {
                const float x = points[i].first + (float) (width * k / pieces);
                points.emplace_back (x, plane.hz (x));
            }
        }
        std::sort (points.begin(), points.end());
    }
    xs.clear();
    hz.clear();
    halfSine.clear();
    for (const auto& [x, f] : points)
    {
        if (x < plane.left - 0.01f || x > plane.right() + 0.01f || f > nyquist * 1.0000001)
            continue;
        // A band's own frequency always stays; a neighbour closer than a twelfth of a pixel gives way.
        if (! xs.empty() && x - xs.back() < 0.08f)
        {
            const bool exact = std::any_of (bands.begin(), bands.end(), [f = f] (const BandView& v) { return v.present && v.shown.frequency == f; });
            if (! exact)
                continue;
            xs.pop_back();
            hz.pop_back();
            halfSine.pop_back();
        }
        xs.push_back (x);
        hz.push_back (f);
        const double sine = std::sin (kPi * std::min (f / sampleRate, 0.5));
        halfSine.push_back (sine * sine);
    }
}

void GraphScene::thin (const std::vector<float>& x, const std::vector<float>& y, int first, int last, float tolerance, float longest, std::vector<int>& kept)
{
    kept.clear();
    kept.push_back (first);
    int from = first;
    float low = -1.0e9f, high = 1.0e9f; // the slopes that still pass every point since from
    for (int i = first + 1; i <= last; ++i)
    {
        float dx = x[(std::size_t) i] - x[(std::size_t) from], slope = dx > 1.0e-4f ? (y[(std::size_t) i] - y[(std::size_t) from]) / dx : 0.0f;
        if (i - 1 > from && (slope < low || slope > high || dx > longest))
        {
            from = i - 1;
            kept.push_back (from);
            low = -1.0e9f;
            high = 1.0e9f;
            dx = x[(std::size_t) i] - x[(std::size_t) from];
        }
        if (dx > 1.0e-4f)
        {
            low = std::max (low, (y[(std::size_t) i] - tolerance - y[(std::size_t) from]) / dx);
            high = std::min (high, (y[(std::size_t) i] + tolerance - y[(std::size_t) from]) / dx);
        }
    }
    if (last > first)
        kept.push_back (last);
}

void GraphScene::computeCorrection (bool fir)
{
    // What the designed taps do beyond the analog curve they were designed from (hundredths of a dB): measured on
    // the taps, added to the exact curve, so sharp bands keep their peaks between the measured points.
    const auto version = processor.linearRealisedVersion();
    if (! fir)
    {
        correctionValid = false;
        return;
    }
    if (realised == nullptr)
        realised = std::make_unique<LinearPhaseEngine::Realised>();
    if (version != realisedVersion || ! realised->valid)
    {
        processor.getLinearRealised (*realised);
        realisedVersion = version;
        correctionValid = false;
    }
    const int code = LinearPhaseEngine::codeOf (live.linearQuality, live.phase == PhaseMode::Natural);
    auto now = live;
    for (auto& b : now.bands)
        b.q = std::clamp (b.q, kMinBandQ, maxQFor (b.shape));
    auto designed = realised->curve;
    auto slopes = [] (EqParameters& p) {
        for (auto& b : p.bands)
            b.slope = effectiveSlope (b.shape, b.slope);
    };
    slopes (now);
    slopes (designed);
    const bool fits = realised->valid && realised->quality == code && sameCurve (now, designed);
    if (! fits)
    {
        correctionValid = false;
        return;
    }
    if (correctionValid)
        return;
    const auto exact = makeDesign (now, sampleRate);
    for (int p = 0; p < kNumStereoModes; ++p)
    {
        auto& c = correction[(std::size_t) p];
        c.clear();
        if (! realised->has[(std::size_t) p])
            continue;
        const auto placement = static_cast<StereoMode> (p);
        auto add = [&] (double f, float db) {
            const double e = db - exact.magnitudeDb (f, placement, true);
            c.emplace_back (std::log (f), std::isfinite (e) && std::abs (e) < 20.0 ? (float) e : 0.0f);
        };
        for (int i = 0; i < LinearPhaseEngine::Realised::kPoints; ++i)
            if (realised->hz[(std::size_t) i] > 0.0f && realised->hz[(std::size_t) i] < 0.5 * sampleRate)
                add (realised->hz[(std::size_t) i], realised->db[(std::size_t) p][(std::size_t) i]);
        for (int k = 0; k < kNumBands; ++k)
            if (now.bands[(std::size_t) k].active() && now.bands[(std::size_t) k].frequency < 0.5 * sampleRate)
                add (now.bands[(std::size_t) k].frequency, realised->bandDb[(std::size_t) p][(std::size_t) k]);
        std::sort (c.begin(), c.end());
    }
    correctionValid = true;
    curvesDirty = true;
}

void GraphScene::computeCurves()
{
    const bool fir = isFirPhase (live.phase);
    computeCorrection (fir);
    const float share = fir && correctionValid ? 1.0f : 0.0f;
    if (firShare != share)
    {
        firShare = share;
        curvesDirty = true;
    }
    if (! curvesDirty)
        return;
    curvesDirty = false;

    for (int k = 0; k < kNumBands; ++k)
    {
        auto& s = shownParameters.bands[(std::size_t) k];
        const auto& v = bands[(std::size_t) k];
        s = v.present ? v.shown : BandSettings {};
        s.on = v.present && (v.active > 0.0f || v.shown.on);
    }
    design.update (shownParameters, sampleRate);
    computeSamples (fir);
    const auto n = xs.size();

    for (auto& used : placedUsed)
        used = false;
    placedUsed[0] = true;
    for (int k = 0; k < kNumBands; ++k)
    {
        auto& v = bands[(std::size_t) k];
        if (v.present && v.shown.placement != StereoMode::Stereo)
        {
            // Both signals of the pair are heard: the placed one and the one left alone.
            const bool middleSide = v.shown.placement == StereoMode::Mid || v.shown.placement == StereoMode::Side;
            placedUsed[(std::size_t) static_cast<int> (middleSide ? StereoMode::Mid : StereoMode::Left)] = true;
            placedUsed[(std::size_t) static_cast<int> (middleSide ? StereoMode::Side : StereoMode::Right)] = true;
        }
    }
    std::array<std::vector<double>, (std::size_t) kNumStereoModes> product; // the bands at rest multiply; the others add in dB
    for (int p = 0; p < kNumStereoModes; ++p)
    {
        const auto size = placedUsed[(std::size_t) p] ? n : 0;
        placed[(std::size_t) p].assign (size, 0.0f);
        placedLive[(std::size_t) p].assign (size, 0.0f);
        product[(std::size_t) p].assign (size, 1.0);
    }

    auto powerOf = [&] (const BandDesign& d, bool analog) {
        power.resize (n);
        if (d.count == 0)
            std::fill (power.begin(), power.end(), 1.0);
        else if (analog)
            for (std::size_t i = 0; i < n; ++i)
                power[i] = d.analogPower (hz[i]);
        else
            for (std::size_t i = 0; i < n; ++i)
                power[i] = d.digitalPower (halfSine[i]);
    };
    auto decibels = [&] (std::vector<float>& to) {
        to.resize (n);
        for (std::size_t i = 0; i < n; ++i)
            to[i] = (float) fastPowerDb (power[i]);
    };
    std::vector<float> other;
    for (int k = 0; k < kNumBands; ++k)
    {
        const auto b = (std::size_t) k;
        auto& v = bands[b];
        if (! v.present)
            continue;
        const float weight = v.life * v.active;
        const bool rests = v.morph >= 1.0f && weight == 1.0f;
        const auto hears = [&] (int p) { return placedUsed[(std::size_t) p] && (v.shown.placement == StereoMode::Stereo || static_cast<int> (v.shown.placement) == p); };
        powerOf (design.get().bands[b], fir);
        decibels (v.db);
        if (rests)
        {
            for (int p = 0; p < kNumStereoModes; ++p)
                if (hears (p))
                    for (std::size_t i = 0; i < n; ++i)
                        product[(std::size_t) p][i] = std::max (product[(std::size_t) p][i] * power[i], 1.0e-30);
        }
        else
        {
            // Appearing, disappearing and changing bands: on their way in dB.
            if (v.morph < 1.0f)
            {
                BandDesign d;
                auto s = v.before;
                s.frequency = v.shown.frequency;
                designBand (s, s.gainDb * shownParameters.scale, s.q, sampleRate, d);
                powerOf (d, fir);
                decibels (other);
                const float t = v.morph * v.morph * (3.0f - 2.0f * v.morph);
                for (std::size_t i = 0; i < n; ++i)
                    v.db[i] = std::max (other[i], -60.0f) + t * (std::max (v.db[i], -60.0f) - std::max (other[i], -60.0f));
            }
            for (auto& y : v.db)
                y *= weight;
            for (int p = 0; p < kNumStereoModes; ++p)
                if (hears (p))
                    for (std::size_t i = 0; i < n; ++i)
                        placed[(std::size_t) p][i] += v.db[i];
        }
        v.delta.clear();
        v.reach.clear();
        if (v.dynamic)
        {
            BandDesign d;
            if (v.liveDb != 0.0f)
            {
                designBand (v.shown, v.liveDb, std::clamp (v.shown.q, kMinBandQ, maxQFor (v.shown.shape)), sampleRate, d);
                powerOf (d, false);
                decibels (v.delta);
                for (int p = 0; p < kNumStereoModes; ++p)
                    if (hears (p))
                        for (std::size_t i = 0; i < n; ++i)
                            placedLive[(std::size_t) p][i] += v.delta[i];
            }
            d = {};
            designBand (v.shown, std::clamp (v.shown.rangeDb * shownParameters.scale, -kMaxBandGainDb, kMaxBandGainDb), std::clamp (v.shown.q, kMinBandQ, maxQFor (v.shown.shape)), sampleRate, d);
            powerOf (d, false);
            decibels (v.reach);
        }
    }
    for (int p = 0; p < kNumStereoModes; ++p)
        if (placedUsed[(std::size_t) p])
            for (std::size_t i = 0; i < n; ++i)
            {
                auto& still = placed[(std::size_t) p][i];
                still += (float) fastPowerDb (product[(std::size_t) p][i]);
                placedLive[(std::size_t) p][i] += still;
            }
    // The spectral bands: every bell that plays, exactly as it plays. Those of the whole signal are heard in every part of it.
    if (std::any_of (ringing.begin(), ringing.end(), [] (bool on) { return on; }))
        for (int p = 0; p < kNumStereoModes; ++p)
        {
            if (! placedUsed[(std::size_t) p])
                continue;
            power.assign (n, 1.0);
            bool any = false;
            for (int part = 0; part <= p; part += std::max (p, 1))
            {
                if (! ringing[(std::size_t) part])
                    continue;
                for (int c = 0; c < grid->count; ++c)
                    if (const float g = bells[(std::size_t) part][(std::size_t) c]; g != 0.0f)
                    {
                        const auto k = grid->polynomials (c, g);
                        for (std::size_t i = 0; i < n; ++i)
                        {
                            const double s2 = halfSine[i];
                            power[i] *= (k[0] + s2 * (k[1] + s2 * k[2])) / (k[3] + s2 * (k[4] + s2 * k[5]));
                        }
                        any = true;
                    }
            }
            if (any)
                for (std::size_t i = 0; i < n; ++i)
                    placedLive[(std::size_t) p][i] += (float) fastPowerDb (power[i]);
        }
    if (firShare > 0.0f)
        for (int p = 0; p < kNumStereoModes; ++p)
        {
            if (! placedUsed[(std::size_t) p])
                continue;
            const auto& c = ! correction[(std::size_t) p].empty() ? correction[(std::size_t) p] : correction[0];
            if (c.size() < 2)
                continue;
            std::size_t j = 0;
            for (std::size_t i = 0; i < n; ++i)
            {
                const double l = std::log (hz[i]);
                while (j + 2 < c.size() && c[j + 1].first < l)
                    ++j;
                const double w = c[j + 1].first - c[j].first;
                const auto t = (float) std::clamp (w > 1.0e-12 ? (l - c[j].first) / w : 1.0, 0.0, 1.0);
                const float e = (c[j].second + t * (c[j + 1].second - c[j].second)) * firShare;
                placed[(std::size_t) p][i] += e;
                placedLive[(std::size_t) p][i] += e;
            }
        }
}

void GraphScene::frame (double now, const GraphState& s, render::Frame& frameOut, float scale)
{
    out = &frameOut;
    out->begin (scale);
    if (startedAt < 0.0)
        startedAt = lastNow = now;
    const double dt = std::clamp (now - lastNow, 0.0, 0.1);
    lastNow = now;
    moving = false;
    settings = reader.read();
    blind = s.offer.blind;
    live = blind ? settings : processor.heardParameters();
    glide (now, dt, s);
    readAudio (now, dt, s);
    computeCurves();

    drawBackground (dt, s);
    drawSpectrum (s);
    drawSound (s);
    drawGrid (s);
    if (! s.offer.blind) // two sounds are being compared by ear: no curve gives the answer away
    {
        drawBands (s);
        drawPhase (s);
        drawTotal (s);
        drawMarks (now, s);
        drawHandles (s);
        drawNodes (now, s);
        drawGhost (now, s);
    }
    drawSketch (s);
    drawEffects (dt);
    if (s.options.piano)
        drawPiano (s);
    drawMeters (now, dt, s);
    drawTexts (now, dt, s);
    drawHud (dt, s);
    drawOffer (now, dt, s);
    drawWheel (now, dt, s);
    drawHelp (dt, s);
}

} // namespace zygote::eq::ui
