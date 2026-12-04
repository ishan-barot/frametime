// frametime - M9: deterministic benchmark harness.
//
//   frametime.exe                                  interactive
//   frametime.exe --bench --label=instanced        scripted run, writes csv
//   frametime.exe --bench --instanced=0 --label=naive
//   frametime.exe --golden=write                   save reference images
//   frametime.exe --golden=check                   compare, exit 1 on change
//
// in bench mode the camera follows a fixed path at a fixed timestep, so two
// runs with the same flags see exactly the same frames
// right mouse to look, wasd to move, q/e down and up, shift to sprint, esc quits

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "camera.h"
#include "shader.h"
#include "benchmark.h"
#include "frustum.h"
#include "golden.h"
#include "gpuprofiler.h"
#include "shadowmap.h"

#ifndef FRAMETIME_SHADER_DIR
#define FRAMETIME_SHADER_DIR "shaders"
#endif

namespace {

constexpr int kInitialWidth  = 1280;
constexpr int kInitialHeight = 720;

// bump this to make the scene heavier. 32 gives 1024 cubes, which is already
// enough for the draw call cost to show up in the frame time
// 160x160 = 25,600 cubes. big enough that per-draw cpu cost dominates in
// naive mode, which is the whole point of the comparison
constexpr int   kGridSide    = 160;
constexpr float kGridSpacing = 1.5f;

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 colour;
};

void glfwErrorCallback(int code, const char* description) {
    std::fprintf(stderr, "[glfw] error %d: %s\n", code, description);
}

void APIENTRY glDebugCallback(GLenum source, GLenum type, GLuint id,
                              GLenum severity, GLsizei /*length*/,
                              const GLchar* message, const void* /*userParam*/) {
    // nvidia chatter that says nothing about correctness:
    //   131169 the driver telling us it allocated a renderbuffer
    //   131185 buffer memory placement
    //   131204 a sampler uniform pointing at a texture unit we are not using
    if (id == 131169 || id == 131185 || id == 131204) return;

    const char* sourceStr = "other";
    switch (source) {
        case GL_DEBUG_SOURCE_API:             sourceStr = "api";         break;
        case GL_DEBUG_SOURCE_WINDOW_SYSTEM:   sourceStr = "window";      break;
        case GL_DEBUG_SOURCE_SHADER_COMPILER: sourceStr = "shader";      break;
        case GL_DEBUG_SOURCE_THIRD_PARTY:     sourceStr = "third party"; break;
        case GL_DEBUG_SOURCE_APPLICATION:     sourceStr = "app";         break;
        default: break;
    }

    const char* typeStr = "other";
    switch (type) {
        case GL_DEBUG_TYPE_ERROR:               typeStr = "error";       break;
        case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: typeStr = "deprecated";  break;
        case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR:  typeStr = "undefined";   break;
        case GL_DEBUG_TYPE_PORTABILITY:         typeStr = "portability"; break;
        case GL_DEBUG_TYPE_PERFORMANCE:         typeStr = "perf";        break;
        case GL_DEBUG_TYPE_MARKER:              typeStr = "marker";      break;
        default: break;
    }

    const char* severityStr = "notification";
    switch (severity) {
        case GL_DEBUG_SEVERITY_HIGH:   severityStr = "high";   break;
        case GL_DEBUG_SEVERITY_MEDIUM: severityStr = "medium"; break;
        case GL_DEBUG_SEVERITY_LOW:    severityStr = "low";    break;
        default: break;
    }

    std::fprintf(stderr, "[gl] %s | %s | %s | %u | %s\n",
                 sourceStr, typeStr, severityStr, id, message);
}

void framebufferSizeCallback(GLFWwindow* /*window*/, int width, int height) {
    if (height < 1) height = 1;
    glViewport(0, 0, width, height);
}

// toggled from the keyboard so you can see what each one costs in the title
// bar without rebuilding
bool gShadowPCF   = true;
bool gShadowDebug = false;
bool gDumpTimings = false;
bool gInstanced   = true;
// off by default: the benchmark showed it is a net loss at this scale.
// 0.28 ms of cpu to save 0.05 ms of gpu. F5 still turns it on
bool gCulling     = false;

void keyCallback(GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window, GLFW_TRUE);
    if (key == GLFW_KEY_F1)     gShadowPCF   = !gShadowPCF;
    if (key == GLFW_KEY_F2)     gShadowDebug = !gShadowDebug;
    if (key == GLFW_KEY_F3)     gDumpTimings = true;
    if (key == GLFW_KEY_F4)     gInstanced   = !gInstanced;
    if (key == GLFW_KEY_F5)     gCulling     = !gCulling;
}

// a unit cube as 24 vertices, not 8. each corner appears three times because
// the three faces meeting there need three different normals. you cannot
// share a vertex between faces that point different ways
void buildCube(std::vector<Vertex>& vertices, std::vector<GLuint>& indices) {
    struct Face {
        glm::vec3 normal;
        glm::vec3 corners[4];
        glm::vec3 colour;
    };

    const Face faces[6] = {
        {{ 0,  0,  1}, {{-0.5f,-0.5f, 0.5f},{ 0.5f,-0.5f, 0.5f},{ 0.5f, 0.5f, 0.5f},{-0.5f, 0.5f, 0.5f}}, {0.86f, 0.36f, 0.40f}},
        {{ 0,  0, -1}, {{ 0.5f,-0.5f,-0.5f},{-0.5f,-0.5f,-0.5f},{-0.5f, 0.5f,-0.5f},{ 0.5f, 0.5f,-0.5f}}, {0.36f, 0.72f, 0.58f}},
        {{ 1,  0,  0}, {{ 0.5f,-0.5f, 0.5f},{ 0.5f,-0.5f,-0.5f},{ 0.5f, 0.5f,-0.5f},{ 0.5f, 0.5f, 0.5f}}, {0.40f, 0.58f, 0.92f}},
        {{-1,  0,  0}, {{-0.5f,-0.5f,-0.5f},{-0.5f,-0.5f, 0.5f},{-0.5f, 0.5f, 0.5f},{-0.5f, 0.5f,-0.5f}}, {0.92f, 0.78f, 0.38f}},
        {{ 0,  1,  0}, {{-0.5f, 0.5f, 0.5f},{ 0.5f, 0.5f, 0.5f},{ 0.5f, 0.5f,-0.5f},{-0.5f, 0.5f,-0.5f}}, {0.78f, 0.56f, 0.90f}},
        {{ 0, -1,  0}, {{-0.5f,-0.5f,-0.5f},{ 0.5f,-0.5f,-0.5f},{ 0.5f,-0.5f, 0.5f},{-0.5f,-0.5f, 0.5f}}, {0.55f, 0.60f, 0.68f}},
    };

    for (const Face& face : faces) {
        const GLuint base = static_cast<GLuint>(vertices.size());
        for (const glm::vec3& corner : face.corners) {
            vertices.push_back({corner, face.normal, face.colour});
        }
        // two triangles per face, wound counter clockwise when seen from
        // outside, which is what GL_CCW front facing expects
        indices.insert(indices.end(), {base, base + 1, base + 2,
                                       base + 2, base + 3, base});
    }
}

// a point light that orbits the grid so you can watch the shading change.
// four of them is enough to see the cost of per-light work in the frame time
struct PointLight {
    glm::vec3 position;
    glm::vec3 colour;
    float     radius;
};

constexpr int kPointLightCount = 4;

const glm::vec3 kPointLightColours[kPointLightCount] = {
    {1.00f, 0.42f, 0.28f},
    {0.30f, 0.65f, 1.00f},
    {0.45f, 1.00f, 0.55f},
    {1.00f, 0.85f, 0.35f},
};

} // namespace

int main(int argc, char** argv) {
    const BenchConfig benchConfig = parseBenchArgs(argc, argv);
    if (benchConfig.enabled) {
        gInstanced   = benchConfig.instanced;
        gCulling     = benchConfig.culling;
        gShadowPCF   = benchConfig.pcf;
    }

    glfwSetErrorCallback(glfwErrorCallback);

    if (!glfwInit()) {
        std::fprintf(stderr, "glfwInit failed\n");
        return EXIT_FAILURE;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
    glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);

    GLFWwindow* window = glfwCreateWindow(
        kInitialWidth, kInitialHeight, "frametime", nullptr, nullptr);
    if (!window) {
        std::fprintf(stderr, "could not create a 4.5 core context\n");
        glfwTerminate();
        return EXIT_FAILURE;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(0);

    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
        std::fprintf(stderr, "glad failed to load gl functions\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return EXIT_FAILURE;
    }

    std::printf("renderer: %s\n", glGetString(GL_RENDERER));
    std::printf("version:  %s\n", glGetString(GL_VERSION));

    GLint contextFlags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &contextFlags);
    if (contextFlags & GL_CONTEXT_FLAG_DEBUG_BIT) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(glDebugCallback, nullptr);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE,
                              0, nullptr, GL_TRUE);

        // notification level is driver commentary, not problems. errors,
        // warnings, and anything the spec calls undefined still come through
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE,
                              GL_DEBUG_SEVERITY_NOTIFICATION,
                              0, nullptr, GL_FALSE);
    }

    glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
    glfwSetKeyCallback(window, keyCallback);

    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    glViewport(0, 0, width, height);

    glEnable(GL_FRAMEBUFFER_SRGB);

    // depth test: without this, whichever triangle was drawn last wins and
    // cubes behind others punch through them
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    // back faces are inside the cube and can never be seen, so skip them.
    // roughly half the triangles in the scene disappear for free
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    glClearColor(0.07f, 0.08f, 0.10f, 1.0f);

    // ---- geometry -------------------------------------------------------
    std::vector<Vertex> cubeVertices;
    std::vector<GLuint> cubeIndices;
    buildCube(cubeVertices, cubeIndices);

    GLuint vao = 0, vbo = 0, ebo = 0;
    glCreateVertexArrays(1, &vao);
    glCreateBuffers(1, &vbo);
    glCreateBuffers(1, &ebo);

    glNamedBufferStorage(vbo,
        static_cast<GLsizeiptr>(cubeVertices.size() * sizeof(Vertex)),
        cubeVertices.data(), 0);
    glNamedBufferStorage(ebo,
        static_cast<GLsizeiptr>(cubeIndices.size() * sizeof(GLuint)),
        cubeIndices.data(), 0);

    glVertexArrayVertexBuffer(vao, 0, vbo, 0, sizeof(Vertex));
    glVertexArrayElementBuffer(vao, ebo);

    const struct { GLuint index; size_t offset; } attributes[] = {
        {0, offsetof(Vertex, position)},
        {1, offsetof(Vertex, normal)},
        {2, offsetof(Vertex, colour)},
    };
    for (const auto& attribute : attributes) {
        glEnableVertexArrayAttrib(vao, attribute.index);
        glVertexArrayAttribFormat(vao, attribute.index, 3, GL_FLOAT, GL_FALSE,
                                  static_cast<GLuint>(attribute.offset));
        glVertexArrayAttribBinding(vao, attribute.index, 0);
    }

    // ---- instance buffer ------------------------------------------------
    // filled further down once the model matrices exist
    GLuint instanceVbo = 0;   // every cube, never changes
    GLuint visibleVbo  = 0;   // just the ones that survive culling, rewritten per frame
    glCreateBuffers(1, &instanceVbo);
    glCreateBuffers(1, &visibleVbo);

    // ---- scene ----------------------------------------------------------
    // one model matrix per cube, built once. right now every cube costs its
    // own draw call, which is deliberate: this is the baseline number that
    // instancing in M6 has to beat
    std::vector<glm::mat4> models;
    std::vector<glm::vec3> centres;   // world position of each cube, for culling
    models.reserve(static_cast<size_t>(kGridSide) * kGridSide);
    centres.reserve(static_cast<size_t>(kGridSide) * kGridSide);

    const float half = (kGridSide - 1) * kGridSpacing * 0.5f;
    for (int z = 0; z < kGridSide; ++z) {
        for (int x = 0; x < kGridSide; ++x) {
            const float fx = x * kGridSpacing - half;
            const float fz = z * kGridSpacing - half;

            // a gentle height wave so the grid has some shape to look at
            const float fy = std::sin(fx * 0.18f) * std::cos(fz * 0.18f) * 1.5f;

            models.push_back(glm::translate(glm::mat4(1.0f), {fx, fy, fz}));
            centres.push_back({fx, fy, fz});
        }
    }
    std::printf("scene: %zu cubes\n", models.size());

    // one mat4 per cube, uploaded once. nothing here changes per frame, which
    // is exactly why it can live on the gpu instead of being re-sent
    glNamedBufferStorage(instanceVbo,
        static_cast<GLsizeiptr>(models.size() * sizeof(glm::mat4)),
        models.data(), 0);

    // binding point 1 carries per-instance data. the divisor is what makes it
    // advance once per instance rather than once per vertex
    // same size, but writable: the visible set is rebuilt every frame
    glNamedBufferStorage(visibleVbo,
        static_cast<GLsizeiptr>(models.size() * sizeof(glm::mat4)),
        nullptr, GL_DYNAMIC_STORAGE_BIT);

    glVertexArrayVertexBuffer(vao, 1, instanceVbo, 0, sizeof(glm::mat4));
    glVertexArrayBindingDivisor(vao, 1, 1);

    // a mat4 is four vec4 attributes as far as the vertex fetch is concerned
    for (GLuint column = 0; column < 4; ++column) {
        const GLuint location = 3 + column;
        glEnableVertexArrayAttrib(vao, location);
        glVertexArrayAttribFormat(vao, location, 4, GL_FLOAT, GL_FALSE,
                                  column * static_cast<GLuint>(sizeof(glm::vec4)));
        glVertexArrayAttribBinding(vao, location, 1);
    }

    // ---- shaders --------------------------------------------------------
    const std::filesystem::path shaderDir(FRAMETIME_SHADER_DIR);
    Shader basic(shaderDir / "basic.vert", shaderDir / "basic.frag");
    Shader depth(shaderDir / "depth.vert", shaderDir / "depth.frag");
    if (!basic.valid() || !depth.valid()) {
        std::fprintf(stderr, "shaders failed to build at startup\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return EXIT_FAILURE;
    }

    ShadowMap shadowMap(4096);

    // the light's projection box has to contain the whole scene. too small and
    // shadows get clipped at the edges, too large and they turn blocky
    const glm::vec3 sceneCentre{0.0f, 0.0f, 0.0f};
    const float     sceneRadius = (kGridSide * kGridSpacing) * 0.75f;
    std::printf("shadow map: %dx%d, scene radius %.1f\n",
                shadowMap.resolution(), shadowMap.resolution(), sceneRadius);

    Camera camera;
    GpuProfiler profiler;

    Golden golden(Golden::parseMode(argc, argv), Golden::parseDir(argc, argv),
                  sceneCentre, sceneRadius);
    if (golden.active() && !golden.init()) {
        glfwDestroyWindow(window);
        glfwTerminate();
        return EXIT_FAILURE;
    }

    Benchmark benchmark(benchConfig, sceneCentre, sceneRadius);
    if (benchmark.enabled()) {
        // raw samples, not smoothed: percentiles over a filtered signal would
        // describe the filter rather than the renderer
        profiler.setSmoothing(1.0f);
        std::printf("bench: %d frames after %d warmup, instanced=%d cull=%d pcf=%d\n",
                    benchConfig.frames, benchConfig.warmup,
                    benchConfig.instanced, benchConfig.culling, benchConfig.pcf);
    }

    PointLight pointLights[kPointLightCount];
    for (int i = 0; i < kPointLightCount; ++i) {
        pointLights[i].colour = kPointLightColours[i];
        pointLights[i].radius = 26.0f;
    }

    const GLsizei indexCount   = static_cast<GLsizei>(cubeIndices.size());
    const GLsizei instanceCount = static_cast<GLsizei>(models.size());

    // both paths run the same shader against the same buffers. the only
    // difference is how many draw calls it takes, which keeps the comparison
    // honest: no extra vertex work, no different shader, just submission cost
    const auto drawScene = [&](GLsizei count) {
        if (count <= 0) return;
        if (gInstanced) {
            glDrawElementsInstanced(GL_TRIANGLES, indexCount,
                                    GL_UNSIGNED_INT, nullptr, count);
        } else {
            for (GLsizei i = 0; i < count; ++i) {
                glDrawElementsInstancedBaseInstance(
                    GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr,
                    1, static_cast<GLuint>(i));
            }
        }
    };

    Frustum frustum;
    std::vector<glm::mat4> visible;
    visible.reserve(models.size());
    GLsizei visibleCount = instanceCount;

    // cubes are unit sized, so half an edge in every direction
    const glm::vec3 cubeHalfExtent{0.5f, 0.5f, 0.5f};

    double        lastTime      = glfwGetTime();
    double        titleCooldown = 0.0;
    int           framesThisSec = 0;
    std::uint64_t frameIndex    = 0;

    // scripted modes must not read the wall clock for anything the picture
    // depends on, or two runs of identical code render different images
    constexpr double kScriptedTimestep = 1.0 / 60.0;

    while (!glfwWindowShouldClose(window)) {
        const double now          = glfwGetTime();
        const double deltaSeconds = now - lastTime;
        lastTime = now;

        glfwPollEvents();

        if (golden.active()) {
            golden.driveCamera(camera);
        } else if (benchmark.enabled()) {
            // no shader reload, no mouse, no wall clock. the only input is
            // the frame number
            benchmark.driveCamera(camera);
        } else {
            basic.reloadIfChanged(now);
            depth.reloadIfChanged(now);
            camera.update(window, static_cast<float>(deltaSeconds));
        }

        glfwGetFramebufferSize(window, &width, &height);

        // golden mode renders into a fixed-size offscreen buffer so the
        // reference images never depend on the window
        const GLuint targetFbo    = golden.active() ? golden.framebuffer() : 0u;
        const int    targetWidth  = golden.active() ? golden.width()  : width;
        const int    targetHeight = golden.active() ? golden.height() : height;

        const float aspect = static_cast<float>(targetWidth) /
                             static_cast<float>(targetHeight > 0 ? targetHeight : 1);

        // in golden or bench mode the clock is the frame counter, not the
        // wall clock. this is what makes a run reproducible: the lights are
        // in the same place on frame 500 every single time
        const bool scripted = golden.active() || benchmark.enabled();
        const double sceneTime = scripted
            ? static_cast<double>(frameIndex) * kScriptedTimestep
            : now;

        // walk the lights around the grid. radius differs per light so they
        // drift apart instead of orbiting in lockstep
        const float t = static_cast<float>(sceneTime);
        for (int i = 0; i < kPointLightCount; ++i) {
            const float phase  = t * 0.45f + i * 1.57f;
            const float orbit  = 16.0f + i * 6.0f;
            pointLights[i].position = {
                std::cos(phase) * orbit,
                5.0f + std::sin(t * 0.8f + i) * 2.5f,
                std::sin(phase) * orbit,
            };
        }

        const glm::vec3 sunDirection = glm::normalize(glm::vec3{0.35f, 0.85f, 0.4f});
        const glm::mat4 lightSpace =
            shadowMap.lightSpaceMatrix(sunDirection, sceneCentre, sceneRadius);

        profiler.beginFrame();
        profiler.push("frame");

        // ---- cull against the camera, for the main pass only -------------
        profiler.push("cull");
        if (gCulling) {
            frustum.extract(camera.projection(aspect) * camera.view());

            visible.clear();
            for (size_t i = 0; i < models.size(); ++i) {
                if (frustum.intersectsAABB(centres[i], cubeHalfExtent)) {
                    visible.push_back(models[i]);
                }
            }
            visibleCount = static_cast<GLsizei>(visible.size());

            if (visibleCount > 0) {
                glNamedBufferSubData(visibleVbo, 0,
                    static_cast<GLsizeiptr>(visible.size() * sizeof(glm::mat4)),
                    visible.data());
            }
        } else {
            visibleCount = instanceCount;
        }
        profiler.pop();

        // ---- pass 1: depth from the sun's point of view -----------------
        profiler.push("shadow pass");
        shadowMap.beginPass();
        depth.use();
        depth.setMat4("uLightSpace", lightSpace);

        // the shadow pass always draws everything. culling it against the
        // camera would delete shadows cast by objects behind you, which is
        // the classic way this optimisation goes wrong
        glVertexArrayVertexBuffer(vao, 1, instanceVbo, 0, sizeof(glm::mat4));
        glBindVertexArray(vao);
        drawScene(instanceCount);
        shadowMap.endPass(targetFbo, targetWidth, targetHeight);
        profiler.pop();

        // ---- pass 2: the camera's view, reading that depth --------------
        profiler.push("main pass");
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        basic.use();
        basic.setMat4("uLightSpace", lightSpace);

        // texture unit 0 holds the shadow map for this pass
        shadowMap.bindTexture(kShadowTextureUnit);
        basic.setInt("uShadowMap", static_cast<int>(kShadowTextureUnit));
        basic.setFloat("uShadowBias", 0.0025f);
        basic.setInt("uShadowPCF", gShadowPCF ? 1 : 0);
        basic.setInt("uShadowDebug", gShadowDebug ? 1 : 0);

        basic.setMat4("uView", camera.view());
        basic.setMat4("uProjection", camera.projection(aspect));

        // the eye position is what makes specular highlights move with you
        basic.setVec3("uViewPos", camera.position());

        basic.setVec3("uSunDirection", sunDirection);
        basic.setVec3("uSunColour", {0.95f, 0.92f, 0.85f});
        basic.setVec3("uAmbient", {0.08f, 0.09f, 0.12f});

        basic.setFloat("uShininess", 48.0f);
        basic.setFloat("uSpecularStrength", 0.5f);

        basic.setInt("uPointLightCount", kPointLightCount);
        for (int i = 0; i < kPointLightCount; ++i) {
            // uniform array members are addressed by their full name, so we
            // build the string each frame. fine at this count; cache the
            // locations once it grows
            char name[64];
            std::snprintf(name, sizeof(name), "uPointLights[%d].position", i);
            basic.setVec3(name, pointLights[i].position);
            std::snprintf(name, sizeof(name), "uPointLights[%d].colour", i);
            basic.setVec3(name, pointLights[i].colour);
            std::snprintf(name, sizeof(name), "uPointLights[%d].radius", i);
            basic.setFloat(name, pointLights[i].radius);
        }

        glVertexArrayVertexBuffer(vao, 1,
            gCulling ? visibleVbo : instanceVbo, 0, sizeof(glm::mat4));
        glBindVertexArray(vao);
        drawScene(visibleCount);

        profiler.pop();   // main pass
        profiler.pop();   // frame
        profiler.endFrame();

        if (benchmark.enabled()) {
            BenchSample sample;
            sample.cpuMs   = deltaSeconds * 1000.0;
            sample.visible = static_cast<int>(visibleCount);
            sample.draws   = gInstanced ? 2 : static_cast<int>(instanceCount) * 2;

            for (const GpuProfiler::Result& r : profiler.results()) {
                if      (std::strcmp(r.name, "frame")       == 0) sample.gpuFrameMs  = r.gpuMs;
                else if (std::strcmp(r.name, "cull")        == 0) sample.cullCpuMs   = r.cpuMs;
                else if (std::strcmp(r.name, "shadow pass") == 0) sample.shadowGpuMs = r.gpuMs;
                else if (std::strcmp(r.name, "main pass")   == 0) sample.mainGpuMs   = r.gpuMs;
            }

            benchmark.record(sample);
            if (benchmark.finished()) {
                benchmark.finish();
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
        }

        if (gDumpTimings) {
            gDumpTimings = false;
            std::printf("\n--- gpu breakdown (%s, cull %s, %zu/%zu drawn) ---\n",
                        gInstanced ? "instanced" : "naive",
                        gCulling ? "on" : "off",
                        static_cast<size_t>(visibleCount), models.size());
            for (const GpuProfiler::Result& r : profiler.results()) {
                std::printf("%*s%-14s %7.3f ms gpu   %7.3f ms cpu\n",
                            r.depth * 2, "", r.name, r.gpuMs, r.cpuMs);
            }
        }

        if (golden.active()) {
            golden.consumeFrame();
            if (golden.finished()) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
        }

        glfwSwapBuffers(window);

        ++frameIndex;
        framesThisSec++;
        titleCooldown += deltaSeconds;
        if (titleCooldown >= 0.5) {
            const double msPerFrame = (titleCooldown * 1000.0) / framesThisSec;

            // match on the zone name rather than guessing from the first
            // letter, which broke the moment a third zone showed up
            double gpuMs = 0.0, cullMs = 0.0, shadowMs = 0.0, mainMs = 0.0;
            for (const GpuProfiler::Result& r : profiler.results()) {
                if      (std::strcmp(r.name, "frame")       == 0) gpuMs    = r.gpuMs;
                else if (std::strcmp(r.name, "cull")        == 0) cullMs   = r.cpuMs;
                else if (std::strcmp(r.name, "shadow pass") == 0) shadowMs = r.gpuMs;
                else if (std::strcmp(r.name, "main pass")   == 0) mainMs   = r.gpuMs;
            }

            char title[256];
            std::snprintf(title, sizeof(title),
                          "frametime - cpu %.2f ms - gpu %.2f ms (shadow %.2f / main %.2f) - cull %.2f ms cpu - "
                          "%zu/%zu visible - %s [F4] - cull %s [F5] - PCF %s [F1] - debug %s [F2] - dump [F3]",
                          msPerFrame, gpuMs, shadowMs, mainMs, cullMs,
                          static_cast<size_t>(visibleCount), models.size(),
                          gInstanced ? "INSTANCED" : "naive",
                          gCulling ? "on" : "off",
                          gShadowPCF ? "on" : "off",
                          gShadowDebug ? "on" : "off");
            glfwSetWindowTitle(window, title);
            titleCooldown = 0.0;
            framesThisSec = 0;
        }
    }

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    glDeleteBuffers(1, &instanceVbo);
    glDeleteBuffers(1, &visibleVbo);

    const int goldenExit = golden.exitCode();

    glfwDestroyWindow(window);
    glfwTerminate();
    return goldenExit;
}