// frametime - M5: per-pass gpu timing with timestamp queries. F3 dumps the
// current breakdown to the console
// right mouse to look, wasd to move, q/e down and up, shift to sprint, esc quits

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "camera.h"
#include "shader.h"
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
constexpr int   kGridSide    = 32;
constexpr float kGridSpacing = 2.2f;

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
    //   131185 buffer memory placement
    //   131204 a sampler uniform pointing at a texture unit we are not using
    if (id == 131185 || id == 131204) return;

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

void keyCallback(GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window, GLFW_TRUE);
    if (key == GLFW_KEY_F1)     gShadowPCF   = !gShadowPCF;
    if (key == GLFW_KEY_F2)     gShadowDebug = !gShadowDebug;
    if (key == GLFW_KEY_F3)     gDumpTimings = true;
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

int main() {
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

    // ---- scene ----------------------------------------------------------
    // one model matrix per cube, built once. right now every cube costs its
    // own draw call, which is deliberate: this is the baseline number that
    // instancing in M6 has to beat
    std::vector<glm::mat4> models;
    models.reserve(static_cast<size_t>(kGridSide) * kGridSide);

    const float half = (kGridSide - 1) * kGridSpacing * 0.5f;
    for (int z = 0; z < kGridSide; ++z) {
        for (int x = 0; x < kGridSide; ++x) {
            const float fx = x * kGridSpacing - half;
            const float fz = z * kGridSpacing - half;

            // a gentle height wave so the grid has some shape to look at
            const float fy = std::sin(fx * 0.18f) * std::cos(fz * 0.18f) * 1.5f;

            models.push_back(glm::translate(glm::mat4(1.0f), {fx, fy, fz}));
        }
    }
    std::printf("scene: %zu cubes, %zu draw calls per frame\n",
                models.size(), models.size());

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

    ShadowMap shadowMap(2048);

    // the light's projection box has to contain the whole scene. too small and
    // shadows get clipped at the edges, too large and they turn blocky
    const glm::vec3 sceneCentre{0.0f, 0.0f, 0.0f};
    const float     sceneRadius = (kGridSide * kGridSpacing) * 0.75f;
    std::printf("shadow map: %dx%d, scene radius %.1f\n",
                shadowMap.resolution(), shadowMap.resolution(), sceneRadius);

    Camera camera;
    GpuProfiler profiler;

    PointLight pointLights[kPointLightCount];
    for (int i = 0; i < kPointLightCount; ++i) {
        pointLights[i].colour = kPointLightColours[i];
        pointLights[i].radius = 26.0f;
    }

    double lastTime      = glfwGetTime();
    double titleCooldown = 0.0;
    int    framesThisSec = 0;

    while (!glfwWindowShouldClose(window)) {
        const double now          = glfwGetTime();
        const double deltaSeconds = now - lastTime;
        lastTime = now;

        glfwPollEvents();
        basic.reloadIfChanged(now);
        depth.reloadIfChanged(now);
        camera.update(window, static_cast<float>(deltaSeconds));

        glfwGetFramebufferSize(window, &width, &height);
        const float aspect = static_cast<float>(width) /
                             static_cast<float>(height > 0 ? height : 1);

        // walk the lights around the grid. radius differs per light so they
        // drift apart instead of orbiting in lockstep
        const float t = static_cast<float>(now);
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

        // ---- pass 1: depth from the sun's point of view -----------------
        profiler.push("shadow pass");
        shadowMap.beginPass();
        depth.use();
        depth.setMat4("uLightSpace", lightSpace);

        glBindVertexArray(vao);
        for (const glm::mat4& model : models) {
            depth.setMat4("uModel", model);
            glDrawElements(GL_TRIANGLES,
                           static_cast<GLsizei>(cubeIndices.size()),
                           GL_UNSIGNED_INT, nullptr);
        }
        shadowMap.endPass(width, height);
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

        glBindVertexArray(vao);
        for (const glm::mat4& model : models) {
            basic.setMat4("uModel", model);
            glDrawElements(GL_TRIANGLES,
                           static_cast<GLsizei>(cubeIndices.size()),
                           GL_UNSIGNED_INT, nullptr);
        }

        profiler.pop();   // main pass
        profiler.pop();   // frame
        profiler.endFrame();

        if (gDumpTimings) {
            gDumpTimings = false;
            std::printf("\n--- gpu breakdown ---\n");
            for (const GpuProfiler::Result& r : profiler.results()) {
                std::printf("%*s%-14s %7.3f ms gpu   %7.3f ms cpu\n",
                            r.depth * 2, "", r.name, r.gpuMs, r.cpuMs);
            }
        }

        glfwSwapBuffers(window);

        framesThisSec++;
        titleCooldown += deltaSeconds;
        if (titleCooldown >= 0.5) {
            const double msPerFrame = (titleCooldown * 1000.0) / framesThisSec;

            double shadowMs = 0.0, mainMs = 0.0, gpuMs = 0.0;
            for (const GpuProfiler::Result& r : profiler.results()) {
                if (r.depth != 0) {
                    if (r.name[0] == 's') shadowMs = r.gpuMs;
                    else                  mainMs   = r.gpuMs;
                } else {
                    gpuMs = r.gpuMs;
                }
            }

            char title[256];
            std::snprintf(title, sizeof(title),
                          "frametime - cpu %.2f ms - gpu %.2f ms (shadow %.2f / main %.2f) - "
                          "%zu draws - PCF %s [F1] - debug %s [F2] - dump [F3]",
                          msPerFrame, gpuMs, shadowMs, mainMs,
                          models.size() * 2,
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

    glfwDestroyWindow(window);
    glfwTerminate();
    return EXIT_SUCCESS;
}