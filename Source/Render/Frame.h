#pragma once

#include "Render/DrawList.h"

namespace zygote::eq::render
{
/** One picture of the graph, back to front: the scene (its bright parts bloom), glass panels (they show the
    blurred scene behind them, tinted; vertex colour = tint, alpha = coverage) and the overlay (text and
    controls, drawn as they are). */
struct Frame
{
    explicit Frame (const Atlas& atlas) : scene (atlas), glass (atlas), overlay (atlas) {}

    void begin (float scale) noexcept
    {
        for (auto* l : { &scene, &glass, &overlay })
        {
            l->clear();
            l->setScale (scale);
        }
    }

    DrawList scene, glass, overlay;
    float bloom = 1.0f;     // strength of the light around bright parts
    float vignette = 0.35f; // darkening towards the corners
    float glassTint = 0.80f; // how much of a glass panel is its own colour
};

} // namespace zygote::eq::render
