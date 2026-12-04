// frametime - M1: indexed geometry, hot reloading shaders
// esc quits. edit anything in shaders/ and save, the window updates in place

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "shader.h"

// cmake hands us the absolute path to the repo's shaders folder. we watch the
// originals rather than the copies next to the exe, otherwise saving in the
// editor would do nothing until the next build
#ifndef FRAMETIME_SHADER_DIR
#define FRAMETIME_SHADER_DIR "shaders"
#endif

namespace {

constexpr int kInitialWidth  = 1280;
constexpr int kInitialHeight = 720;

struct Vertex {
    glm::vec3 position;
    glm::vec3 colour;
};

void glfwErrorCallback(int code, const char* description) {
    std::fprintf(stderr, "[glfw] error %d: %s\n", code, description);
}

// the driver calls this whenever it has something to say. way better than
// sprinkling glGetError everywhere
void APIENTRY glDebugCallback(GLenum source, GLenum type, GLuint id,
                              GLenum severity, GLsizei /*length*/,
                              const GLchar* message, const void* /*userParam*/) {
    if (id == 131185) return; // nvidia buffer-memory chatter, not a problem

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
    if (height < 1) height = 1; // minimising sends 0 and wrecks the aspect later
    glViewport(0, 0, width, height);
}

void keyCallback(GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
        glfwSetWindowShouldClose(window, GLFW_TRUE);
    }
}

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
    glfwSwapInterval(0); // vsync off, or every frame reads as 16.6ms forever

    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
        std::fprintf(stderr, "glad failed to load gl functions\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return EXIT_FAILURE;
    }

    std::printf("renderer: %s\n", glGetString(GL_RENDERER));
    std::printf("version:  %s\n", glGetString(GL_VERSION));
    std::printf("glsl:     %s\n", glGetString(GL_SHADING_LANGUAGE_VERSION));

    GLint contextFlags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &contextFlags);
    if (contextFlags & GL_CONTEXT_FLAG_DEBUG_BIT) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS); // so the callstack points at your bug
        glDebugMessageCallback(glDebugCallback, nullptr);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE,
                              0, nullptr, GL_TRUE);
        std::printf("debug output: on\n");
    }

    glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
    glfwSetKeyCallback(window, keyCallback);

    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    glViewport(0, 0, width, height);

    glEnable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.07f, 0.08f, 0.10f, 1.0f);

    // ---- geometry -------------------------------------------------------
    // a quad as two triangles. four verts and six indices instead of six
    // verts: the whole reason an index buffer exists, and the saving gets
    // dramatic once meshes are real
    const Vertex vertices[] = {
        {{-0.5f, -0.5f, 0.0f}, {0.90f, 0.30f, 0.35f}}, // bottom left
        {{ 0.5f, -0.5f, 0.0f}, {0.30f, 0.75f, 0.55f}}, // bottom right
        {{ 0.5f,  0.5f, 0.0f}, {0.35f, 0.55f, 0.95f}}, // top right
        {{-0.5f,  0.5f, 0.0f}, {0.95f, 0.80f, 0.30f}}, // top left
    };
    const GLuint indices[] = {0, 1, 2, 2, 3, 0};

    // gl 4.5 direct state access: create and fill objects by name instead of
    // binding them to a global slot first. less state to get wrong, and it
    // reads like normal code
    GLuint vao = 0, vbo = 0, ebo = 0;
    glCreateVertexArrays(1, &vao);
    glCreateBuffers(1, &vbo);
    glCreateBuffers(1, &ebo);

    // storage, not data: this geometry never changes, so tell the driver that
    glNamedBufferStorage(vbo, sizeof(vertices), vertices, 0);
    glNamedBufferStorage(ebo, sizeof(indices), indices, 0);

    glVertexArrayVertexBuffer(vao, 0, vbo, 0, sizeof(Vertex));
    glVertexArrayElementBuffer(vao, ebo);

    // attribute 0 is position, attribute 1 is colour. the location numbers
    // here have to match the layout qualifiers in basic.vert
    glEnableVertexArrayAttrib(vao, 0);
    glVertexArrayAttribFormat(vao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
    glVertexArrayAttribBinding(vao, 0, 0);

    glEnableVertexArrayAttrib(vao, 1);
    glVertexArrayAttribFormat(vao, 1, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, colour));
    glVertexArrayAttribBinding(vao, 1, 0);

    // ---- shaders --------------------------------------------------------
    const std::filesystem::path shaderDir(FRAMETIME_SHADER_DIR);
    Shader basic(shaderDir / "basic.vert", shaderDir / "basic.frag");
    if (!basic.valid()) {
        std::fprintf(stderr, "shaders failed to build at startup, nothing to draw\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return EXIT_FAILURE;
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

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        basic.use();
        basic.setFloat("uTime", static_cast<float>(now));
        glBindVertexArray(vao);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);

        glfwSwapBuffers(window);

        framesThisSec++;
        titleCooldown += deltaSeconds;
        if (titleCooldown >= 0.5) {
            const double msPerFrame = (titleCooldown * 1000.0) / framesThisSec;
            char title[128];
            std::snprintf(title, sizeof(title), "frametime - %.2f ms (%.0f fps)",
                          msPerFrame, framesThisSec / titleCooldown);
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
