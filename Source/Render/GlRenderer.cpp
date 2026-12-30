#include "Render/GlRenderer.h"

#include <algorithm>
#include <cstddef>

namespace zygote::eq::render
{
using namespace juce::gl;

namespace
{
    const char* const kMeshVertex = R"(#version 150
in vec2 position; in vec2 texcoord; in vec4 colour;
uniform vec2 view;
out vec2 uv; out vec4 tint;
void main() { uv = texcoord; tint = colour * 4.0; gl_Position = vec4 (position.x / view.x * 2.0 - 1.0, 1.0 - position.y / view.y * 2.0, 0.0, 1.0); })";

    const char* const kMeshFragment = R"(#version 150
in vec2 uv; in vec4 tint;
uniform sampler2D atlas;
out vec4 result;
void main() { result = tint * texture (atlas, uv).r; })";

    const char* const kGlassFragment = R"(#version 150
in vec2 uv; in vec4 tint;
uniform sampler2D atlas; uniform sampler2D blur; uniform vec2 screen; uniform float strength;
out vec4 result;
void main()
{
    vec4 t = tint * texture (atlas, uv).r;
    result = vec4 (texture (blur, gl_FragCoord.xy / screen).rgb * (1.0 - strength) * t.a + t.rgb * strength, t.a);
})";

    const char* const kScreenVertex = R"(#version 150
out vec2 uv;
void main() { vec2 p = vec2 (float ((gl_VertexID << 1) & 2), float (gl_VertexID & 2)); uv = p; gl_Position = vec4 (p * 2.0 - 1.0, 0.0, 1.0); })";

    const char* const kDownFragment = R"(#version 150
in vec2 uv;
uniform sampler2D source; uniform vec2 texel; uniform float first;
out vec4 result;
void main()
{
    vec3 c = 0.25 * (texture (source, uv + texel * vec2 (-1.0, -1.0)).rgb + texture (source, uv + texel * vec2 (1.0, -1.0)).rgb
                     + texture (source, uv + texel * vec2 (-1.0, 1.0)).rgb + texture (source, uv + texel * vec2 (1.0, 1.0)).rgb);
    if (first > 0.5)
        c *= 0.35 + 1.1 * smoothstep (0.45, 1.25, max (c.r, max (c.g, c.b)));
    result = vec4 (c, 1.0);
})";

    const char* const kUpFragment = R"(#version 150
in vec2 uv;
uniform sampler2D source; uniform vec2 texel;
out vec4 result;
void main()
{
    vec3 c = 0.25 * texture (source, uv).rgb;
    c += 0.125 * (texture (source, uv + texel * vec2 (-1.0, 0.0)).rgb + texture (source, uv + texel * vec2 (1.0, 0.0)).rgb
                  + texture (source, uv + texel * vec2 (0.0, -1.0)).rgb + texture (source, uv + texel * vec2 (0.0, 1.0)).rgb);
    c += 0.0625 * (texture (source, uv + texel * vec2 (-1.0, -1.0)).rgb + texture (source, uv + texel * vec2 (1.0, -1.0)).rgb
                   + texture (source, uv + texel * vec2 (-1.0, 1.0)).rgb + texture (source, uv + texel * vec2 (1.0, 1.0)).rgb);
    result = vec4 (c, 0.5);
})";

    const char* const kFinalFragment = R"(#version 150
in vec2 uv;
uniform sampler2D scene; uniform sampler2D blur; uniform float bloom; uniform float vignette;
out vec4 result;
float noise (vec2 p) { return fract (52.9829189 * fract (dot (p, vec2 (0.06711056, 0.00583715)))); }
void main()
{
    vec3 c = texture (scene, uv).rgb + bloom * texture (blur, uv).rgb;
    vec2 d = uv * 2.0 - 1.0;
    c *= 1.0 - vignette * smoothstep (0.25, 1.1, 0.5 * dot (d, d));
    c = mix (c, 0.8 + 0.2 * tanh ((c - 0.8) / 0.2), step (0.8, c));
    result = vec4 (c + (noise (gl_FragCoord.xy) - 0.5) / 255.0, 1.0);
})";
} // namespace

unsigned int GlRenderer::program (const char* vertex, const char* fragment)
{
    auto compile = [this] (unsigned int type, const char* source) -> unsigned int {
        const auto shader = glCreateShader (type);
        glShaderSource (shader, 1, &source, nullptr);
        glCompileShader (shader);
        int ok = 0;
        glGetShaderiv (shader, GL_COMPILE_STATUS, &ok);
        if (ok != 0)
            return shader;
        char log[1024] {};
        glGetShaderInfoLog (shader, sizeof (log) - 1, nullptr, log);
        error = juce::String (log).trim();
        glDeleteShader (shader);
        return 0;
    };
    const auto v = compile (GL_VERTEX_SHADER, vertex), f = compile (GL_FRAGMENT_SHADER, fragment);
    if (v == 0 || f == 0)
        return 0;
    const auto p = glCreateProgram();
    glAttachShader (p, v);
    glAttachShader (p, f);
    glBindAttribLocation (p, 0, "position");
    glBindAttribLocation (p, 1, "texcoord");
    glBindAttribLocation (p, 2, "colour");
    glLinkProgram (p);
    glDeleteShader (v);
    glDeleteShader (f);
    int ok = 0;
    glGetProgramiv (p, GL_LINK_STATUS, &ok);
    if (ok != 0)
        return p;
    char log[1024] {};
    glGetProgramInfoLog (p, sizeof (log) - 1, nullptr, log);
    error = juce::String (log).trim();
    glDeleteProgram (p);
    return 0;
}

bool GlRenderer::create()
{
    destroy();
    error.clear();
    int major = 0, minor = 0;
    glGetIntegerv (GL_MAJOR_VERSION, &major);
    glGetIntegerv (GL_MINOR_VERSION, &minor);
    const auto text = [] (GLenum name) {
        const auto* s = reinterpret_cast<const char*> (glGetString (name));
        return s != nullptr ? juce::String (juce::CharPointer_UTF8 (s)) : juce::String ("unknown");
    };
    if (major * 10 + minor < 32 || ! juce::OpenGLHelpers::isFunctionAvailable (glGenVertexArrays) || ! juce::OpenGLHelpers::isFunctionAvailable (glGenFramebuffers))
    {
        error = "OpenGL " + text (GL_VERSION) + " on " + text (GL_RENDERER);
        return false;
    }
    meshProgram = program (kMeshVertex, kMeshFragment);
    glassProgram = program (kMeshVertex, kGlassFragment);
    downProgram = program (kScreenVertex, kDownFragment);
    upProgram = program (kScreenVertex, kUpFragment);
    finalProgram = program (kScreenVertex, kFinalFragment);
    if (meshProgram == 0 || glassProgram == 0 || downProgram == 0 || upProgram == 0 || finalProgram == 0)
        return false;
    for (auto& m : meshes)
    {
        glGenVertexArrays (1, &m.array);
        glGenBuffers (1, &m.vertices);
        glGenBuffers (1, &m.elements);
        glBindVertexArray (m.array);
        glBindBuffer (GL_ARRAY_BUFFER, m.vertices);
        glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, m.elements);
        glEnableVertexAttribArray (0);
        glEnableVertexAttribArray (1);
        glEnableVertexAttribArray (2);
        glVertexAttribPointer (0, 2, GL_FLOAT, GL_FALSE, sizeof (Vertex), reinterpret_cast<const void*> (offsetof (Vertex, x)));
        glVertexAttribPointer (1, 2, GL_FLOAT, GL_FALSE, sizeof (Vertex), reinterpret_cast<const void*> (offsetof (Vertex, u)));
        glVertexAttribPointer (2, 4, GL_UNSIGNED_SHORT, GL_TRUE, sizeof (Vertex), reinterpret_cast<const void*> (offsetof (Vertex, r)));
        m.vertexCapacity = m.indexCapacity = 0;
    }
    glGenVertexArrays (1, &emptyArray);
    glBindVertexArray (0);
    glBindBuffer (GL_ARRAY_BUFFER, 0);
    glGenTextures (1, &atlasTexture);
    atlasVersion = 0;
    ready = true;
    return true;
}

void GlRenderer::destroy()
{
    for (auto* p : { &meshProgram, &glassProgram, &downProgram, &upProgram, &finalProgram })
    {
        if (*p != 0)
            glDeleteProgram (*p);
        *p = 0;
    }
    for (auto& m : meshes)
    {
        if (m.array != 0)
        {
            glDeleteVertexArrays (1, &m.array);
            glDeleteBuffers (1, &m.vertices);
            glDeleteBuffers (1, &m.elements);
        }
        m = {};
    }
    if (emptyArray != 0)
        glDeleteVertexArrays (1, &emptyArray);
    if (atlasTexture != 0)
        glDeleteTextures (1, &atlasTexture);
    emptyArray = atlasTexture = 0;
    auto release = [] (Target& t) {
        if (t.buffer != 0)
            glDeleteFramebuffers (1, &t.buffer);
        if (t.texture != 0)
            glDeleteTextures (1, &t.texture);
        t = {};
    };
    release (scene);
    for (auto& l : levels)
        release (l);
    ready = false;
}

void GlRenderer::size (Target& t, int w, int h)
{
    if (t.w == w && t.h == h && t.texture != 0)
        return;
    if (t.texture == 0)
    {
        glGenTextures (1, &t.texture);
        glGenFramebuffers (1, &t.buffer);
    }
    t.w = w;
    t.h = h;
    glBindTexture (GL_TEXTURE_2D, t.texture);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer (GL_FRAMEBUFFER, t.buffer);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.texture, 0);
}

void GlRenderer::draw (Mesh& m, const DrawList& list)
{
    const auto& v = list.getVertices();
    const auto& e = list.getIndices();
    if (e.empty())
        return;
    glBindVertexArray (m.array);
    glBindBuffer (GL_ARRAY_BUFFER, m.vertices);
    // A fresh buffer every frame: the driver never waits for the previous one.
    m.vertexCapacity = std::max (m.vertexCapacity, v.size() + v.size() / 4);
    m.indexCapacity = std::max (m.indexCapacity, e.size() + e.size() / 4);
    glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (m.vertexCapacity * sizeof (Vertex)), nullptr, GL_STREAM_DRAW);
    glBufferSubData (GL_ARRAY_BUFFER, 0, (GLsizeiptr) (v.size() * sizeof (Vertex)), v.data());
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, m.elements);
    glBufferData (GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr) (m.indexCapacity * sizeof (std::uint32_t)), nullptr, GL_STREAM_DRAW);
    glBufferSubData (GL_ELEMENT_ARRAY_BUFFER, 0, (GLsizeiptr) (e.size() * sizeof (std::uint32_t)), e.data());
    glDrawElements (GL_TRIANGLES, (GLsizei) e.size(), GL_UNSIGNED_INT, nullptr);
}

void GlRenderer::fullScreen()
{
    glBindVertexArray (emptyArray);
    glDrawArrays (GL_TRIANGLES, 0, 3);
}

void GlRenderer::render (unsigned int target, int width, int height, float logicalWidth, float logicalHeight, const Frame& frame)
{
    if (! ready || width <= 0 || height <= 0)
        return;
    const auto& atlas = frame.scene.getAtlas();
    glActiveTexture (GL_TEXTURE0);
    if (atlasVersion != atlas.version() && ! atlas.pixels().empty())
    {
        atlasVersion = atlas.version();
        glBindTexture (GL_TEXTURE_2D, atlasTexture);
        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_R8, atlas.width(), atlas.height(), 0, GL_RED, GL_UNSIGNED_BYTE, atlas.pixels().data());
        glPixelStorei (GL_UNPACK_ALIGNMENT, 4);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    size (scene, width, height);
    for (int l = 0, w = width, h = height; l < kLevels; ++l)
    {
        w = std::max (1, (w + 1) / 2);
        h = std::max (1, (h + 1) / 2);
        size (levels[(std::size_t) l], w, h);
    }
    glDisable (GL_DEPTH_TEST);
    glDisable (GL_CULL_FACE);
    glDisable (GL_SCISSOR_TEST);
    glDisable (GL_STENCIL_TEST);

    // The scene.
    glBindFramebuffer (GL_FRAMEBUFFER, scene.buffer);
    glViewport (0, 0, width, height);
    glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);
    glEnable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram (meshProgram);
    glUniform2f (glGetUniformLocation (meshProgram, "view"), logicalWidth, logicalHeight);
    glUniform1i (glGetUniformLocation (meshProgram, "atlas"), 0);
    glBindTexture (GL_TEXTURE_2D, atlasTexture);
    draw (meshes[0], frame.scene);

    // Blur pyramid: down, then up, each level half of itself and half of the smaller one.
    glDisable (GL_BLEND);
    glUseProgram (downProgram);
    glUniform1i (glGetUniformLocation (downProgram, "source"), 0);
    const Target* from = &scene;
    for (int l = 0; l < kLevels; ++l)
    {
        auto& to = levels[(std::size_t) l];
        glBindFramebuffer (GL_FRAMEBUFFER, to.buffer);
        glViewport (0, 0, to.w, to.h);
        glUniform2f (glGetUniformLocation (downProgram, "texel"), 1.0f / (float) from->w, 1.0f / (float) from->h);
        glUniform1f (glGetUniformLocation (downProgram, "first"), l == 0 ? 1.0f : 0.0f);
        glBindTexture (GL_TEXTURE_2D, from->texture);
        fullScreen();
        from = &to;
    }
    glEnable (GL_BLEND);
    glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram (upProgram);
    glUniform1i (glGetUniformLocation (upProgram, "source"), 0);
    for (int l = kLevels - 2; l >= 0; --l)
    {
        auto& to = levels[(std::size_t) l];
        const auto& small = levels[(std::size_t) l + 1];
        glBindFramebuffer (GL_FRAMEBUFFER, to.buffer);
        glViewport (0, 0, to.w, to.h);
        glUniform2f (glGetUniformLocation (upProgram, "texel"), 1.0f / (float) small.w, 1.0f / (float) small.h);
        glBindTexture (GL_TEXTURE_2D, small.texture);
        fullScreen();
    }

    // Together on the window, then glass and overlay as they are.
    glDisable (GL_BLEND);
    glBindFramebuffer (GL_FRAMEBUFFER, target);
    glViewport (0, 0, width, height);
    glUseProgram (finalProgram);
    glUniform1i (glGetUniformLocation (finalProgram, "scene"), 0);
    glUniform1i (glGetUniformLocation (finalProgram, "blur"), 1);
    glUniform1f (glGetUniformLocation (finalProgram, "bloom"), frame.bloom);
    glUniform1f (glGetUniformLocation (finalProgram, "vignette"), frame.vignette);
    glBindTexture (GL_TEXTURE_2D, scene.texture);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, levels[0].texture);
    fullScreen();

    glEnable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram (glassProgram);
    glUniform2f (glGetUniformLocation (glassProgram, "view"), logicalWidth, logicalHeight);
    glUniform2f (glGetUniformLocation (glassProgram, "screen"), (float) width, (float) height);
    glUniform1i (glGetUniformLocation (glassProgram, "atlas"), 0);
    glUniform1i (glGetUniformLocation (glassProgram, "blur"), 1);
    glUniform1f (glGetUniformLocation (glassProgram, "strength"), frame.glassTint);
    glBindTexture (GL_TEXTURE_2D, levels[kGlassLevel].texture); // still unit 1
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, atlasTexture);
    draw (meshes[1], frame.glass);
    glUseProgram (meshProgram);
    draw (meshes[2], frame.overlay);

    glBindVertexArray (0);
    glBindBuffer (GL_ARRAY_BUFFER, 0);
    glUseProgram (0);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, 0);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, 0);
}

} // namespace zygote::eq::render
