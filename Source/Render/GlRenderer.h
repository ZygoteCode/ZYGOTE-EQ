#pragma once

#include "Render/Frame.h"

#include <juce_opengl/juce_opengl.h>

#include <array>

namespace zygote::eq::render
{
/** Draws a Frame on the graphics card (OpenGL 3.2 or later). Every method runs on the thread whose context
    is current, after juce::gl::loadFunctions(). */
class GlRenderer
{
public:
    /** Compiles the programs. False (with the reason in getError) when the card cannot run them. */
    bool create();
    void destroy();
    [[nodiscard]] bool isReady() const noexcept { return ready; }
    [[nodiscard]] const juce::String& getError() const noexcept { return error; }

    /** width, height: physical size of the target frame buffer; logicalWidth, logicalHeight: what the frame covers. */
    void render (unsigned int targetFrameBuffer, int width, int height, float logicalWidth, float logicalHeight, const Frame& frame);

private:
    struct Target
    {
        unsigned int texture = 0, buffer = 0;
        int w = 0, h = 0;
    };
    struct Mesh
    {
        unsigned int array = 0, vertices = 0, elements = 0;
        std::size_t vertexCapacity = 0, indexCapacity = 0;
    };

    unsigned int program (const char* vertex, const char* fragment);
    void size (Target& t, int w, int h);
    void draw (Mesh& m, const DrawList& list);
    void fullScreen();

    static constexpr int kLevels = 5;
    static constexpr std::size_t kGlassLevel = 2; // how blurred the scene is behind glass
    bool ready = false;
    juce::String error;
    unsigned int meshProgram = 0, glassProgram = 0, downProgram = 0, upProgram = 0, finalProgram = 0;
    unsigned int atlasTexture = 0, emptyArray = 0;
    std::uint32_t atlasVersion = 0;
    Target scene;
    std::array<Target, (std::size_t) kLevels> levels;
    std::array<Mesh, 3> meshes;
};

} // namespace zygote::eq::render
