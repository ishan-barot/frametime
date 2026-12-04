#include "shader.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

namespace {

// how often we stat the shader files, in seconds. four times a second feels
// instant when you alt-tab back from the editor and costs nothing
constexpr double kCheckInterval = 0.25;

bool readFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream file(path);
    if (!file) {
        std::fprintf(stderr, "[shader] cannot open %s\n", path.string().c_str());
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

// returns 0 on failure and prints the driver's log, which is almost always
// precise enough to find the line without opening the file
GLuint compileStage(GLenum stage, const std::string& source,
                    const std::filesystem::path& path) {
    const GLuint shader = glCreateShader(stage);
    const char*  cstr   = source.c_str();
    glShaderSource(shader, 1, &cstr, nullptr);
    glCompileShader(shader);

    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(static_cast<size_t>(length > 1 ? length : 1));
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        std::fprintf(stderr, "[shader] %s failed to compile:\n%s\n",
                     path.string().c_str(), log.data());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

std::filesystem::file_time_type stampOf(const std::filesystem::path& path) {
    std::error_code ec;
    const auto stamp = std::filesystem::last_write_time(path, ec);
    // an error here just means we try again next poll, which is what we want
    // while an editor is mid-write and the file is briefly missing
    return ec ? std::filesystem::file_time_type{} : stamp;
}

} // namespace

Shader::Shader(std::filesystem::path vertexPath, std::filesystem::path fragmentPath)
    : vertexPath_(std::move(vertexPath)), fragmentPath_(std::move(fragmentPath)) {
    build();
}

Shader::~Shader() {
    if (program_ != 0) glDeleteProgram(program_);
}

bool Shader::build() {
    std::string vertexSource;
    std::string fragmentSource;
    if (!readFile(vertexPath_, vertexSource)) return false;
    if (!readFile(fragmentPath_, fragmentSource)) return false;

    const GLuint vertex = compileStage(GL_VERTEX_SHADER, vertexSource, vertexPath_);
    if (vertex == 0) return false;

    const GLuint fragment = compileStage(GL_FRAGMENT_SHADER, fragmentSource, fragmentPath_);
    if (fragment == 0) {
        glDeleteShader(vertex);
        return false;
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);

    // the shader objects are reference counted by the program, so we can drop
    // our handles the moment the link is done either way
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(static_cast<size_t>(length > 1 ? length : 1));
        glGetProgramInfoLog(program, length, nullptr, log.data());
        std::fprintf(stderr, "[shader] link failed:\n%s\n", log.data());
        glDeleteProgram(program);
        return false;
    }

    // only now do we throw away the program that was working
    if (program_ != 0) glDeleteProgram(program_);
    program_ = program;

    vertexStamp_   = stampOf(vertexPath_);
    fragmentStamp_ = stampOf(fragmentPath_);
    return true;
}

void Shader::reloadIfChanged(double nowSeconds) {
    if (nowSeconds < nextCheck_) return;
    nextCheck_ = nowSeconds + kCheckInterval;

    const auto vertexStamp   = stampOf(vertexPath_);
    const auto fragmentStamp = stampOf(fragmentPath_);

    const bool changed = (vertexStamp   != std::filesystem::file_time_type{} && vertexStamp   != vertexStamp_)
                      || (fragmentStamp != std::filesystem::file_time_type{} && fragmentStamp != fragmentStamp_);
    if (!changed) return;

    // claim the new stamps up front. if the build fails we do not want to
    // retry the same broken file four times a second forever
    vertexStamp_   = vertexStamp;
    fragmentStamp_ = fragmentStamp;

    if (build()) {
        std::printf("[shader] reloaded\n");
    }
}

void Shader::use() const {
    glUseProgram(program_);
}

GLint Shader::location(const char* name) const {
    // looking this up every call is fine at this scale. when the uniform count
    // grows past a handful, cache it in a map keyed by name
    return glGetUniformLocation(program_, name);
}

void Shader::setMat4(const char* name, const glm::mat4& value) const {
    glUniformMatrix4fv(location(name), 1, GL_FALSE, glm::value_ptr(value));
}

void Shader::setVec3(const char* name, const glm::vec3& value) const {
    glUniform3fv(location(name), 1, glm::value_ptr(value));
}

void Shader::setFloat(const char* name, float value) const {
    glUniform1f(location(name), value);
}

void Shader::setInt(const char* name, int value) const {
    glUniform1i(location(name), value);
}