#pragma once

#include "Render/Frame.h"

#include <juce_graphics/juce_graphics.h>

#include <vector>

namespace zygote::eq::render
{
/** Draws a Frame without a graphics card: the fallback of the editor and the way its pictures are made in
    tests and documents. Same triangles, same blending, same bloom as the GPU version, on float buffers. */
class SoftwareRenderer
{
public:
    /** Rows of the picture are shared between this many threads (1: only the calling one). */
    void setThreads (int count) noexcept { threads = count < 1 ? 1 : count; }

    /** image: any size; scale: its pixels per logical pixel. The result is opaque. */
    void render (juce::Image& image, float scale, const Frame& frame);

private:
    void raster (const DrawList& list, float scale, bool glass, float glassTint);
    void rasterRows (const DrawList& list, float scale, bool glass, float glassTint, int top, int bottom);
    void blurScene();

    /** Runs work (first row, last row + 1) over the rows, in parallel. */
    template <typename Work>
    void rows (int count, Work&& work) const;

    int w = 0, h = 0, threads = 1;
    std::vector<float> colour;                 // rgb per pixel
    struct Level
    {
        int w = 0, h = 0;
        std::vector<float> rgb;
    };
    std::vector<Level> levels;
};

} // namespace zygote::eq::render
