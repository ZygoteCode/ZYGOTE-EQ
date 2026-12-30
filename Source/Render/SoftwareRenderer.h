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
    /** image: any size; scale: its pixels per logical pixel. The result is opaque. */
    void render (juce::Image& image, float scale, const Frame& frame);

private:
    void raster (const DrawList& list, float scale, bool glass, float glassTint);
    void blurScene();

    int w = 0, h = 0;
    std::vector<float> colour;                 // rgb per pixel
    struct Level
    {
        int w = 0, h = 0;
        std::vector<float> rgb;
    };
    std::vector<Level> levels;
};

} // namespace zygote::eq::render
