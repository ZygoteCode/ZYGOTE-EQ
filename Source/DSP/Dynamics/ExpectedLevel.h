#pragma once

#include "DSP/Core/MathUtils.h"

namespace zygote::eq::dsp
{
/** The level a band should have at this moment (docs/MATHEMATICAL_MODEL.md section 9.1): what it had over the last seconds,
    corrected by how loud the rest of the sound is now. A band is regressed on the rest with a running mean and covariance,

        expected = m_y + beta (z - m_z),   beta = cov (y, z) / var (z),

    so a loud passage, where everything rises together, is not a surprise, and a sibilant or a boomy note, where this band
    alone rises, is. spread() is the standard deviation of the band around its expectation: the automatic threshold stands
    0.6 of it above, at least 2 dB, so it fits a compressed track and a wild one alike.

    Everything is in dB. Weak priors (half a second of evidence: beta 0.5, spread 4 dB) make the first moments sensible. The first
    0.15 seconds of sound are only listened to, and in them a much louder level replaces what was heard before: a sound that sets
    in is not a surge above its own beginning. (Those seconds are counted once: a voice whose band jumps up and down all the time is
    known after them as well.) */
class ExpectedLevel
{
public:
    static constexpr double kMemorySeconds = 5.0, kPriorSeconds = 0.5, kFirstSeconds = 0.15;

    void reset() noexcept { *this = ExpectedLevel {}; }

    /** y: level of the band, z: level of the rest, restKnown: there is a rest (a tilt has none). */
    void learn (double y, double z, bool restKnown, double seconds) noexcept
    {
        if (evidence <= 0.0 || (listened < kFirstSeconds && y > my + 6.0))
        {
            my = y;
            mz = z;
            cyy = cyz = czz = evidence = 0.0;
        }
        listened = std::min (listened + seconds, kMemorySeconds);
        evidence = std::min (evidence + seconds, kMemorySeconds);
        const double a = std::min (1.0, seconds / evidence), dy = y - my, dz = restKnown ? z - mz : 0.0;
        my += a * dy;
        mz += a * dz;
        cyy = (1.0 - a) * (cyy + a * dy * dy);
        cyz = (1.0 - a) * (cyz + a * dy * dz);
        czz = (1.0 - a) * (czz + a * dz * dz);
        known = restKnown;
        beta = known ? std::clamp ((evidence * cyz + kPriorSeconds * 0.5 * 9.0) / (evidence * czz + kPriorSeconds * 9.0), 0.0, 1.0) : 0.0;
        const double measured = std::max (0.0, cyy - 2.0 * beta * cyz + beta * beta * czz);
        sigma = std::clamp (std::sqrt ((evidence * measured + kPriorSeconds * 16.0) / (evidence + kPriorSeconds)), 1.0, 10.0);
    }
    /** What was learned counts for no more than this many seconds: the band has moved to another place. */
    void doubt (double seconds) noexcept { evidence = std::min (evidence, seconds); }
    [[nodiscard]] double expected (double z) const noexcept { return my + (known ? beta * (z - mz) : 0.0); }
    /** The mean of the last seconds, however loud the rest is now. */
    [[nodiscard]] double usual() const noexcept { return my; }
    [[nodiscard]] double spread() const noexcept { return sigma; }
    /** Where the automatic threshold stands above the expectation. */
    [[nodiscard]] double margin() const noexcept { return std::max (2.0, 0.6 * sigma); }
    [[nodiscard]] bool ready() const noexcept { return listened >= kFirstSeconds; }
    [[nodiscard]] double slopeOnRest() const noexcept { return beta; }

private:
    double my = 0.0, mz = 0.0, cyy = 0.0, cyz = 0.0, czz = 0.0, beta = 0.5, sigma = 4.0, evidence = 0.0, listened = 0.0;
    bool known = false;
};

} // namespace zygote::eq::dsp
