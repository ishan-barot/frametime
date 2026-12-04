#pragma once

#include <filesystem>
#include <string>

#include <glad/glad.h>
#include <glm/glm.hpp>

// a vertex + fragment program that watches its own source files on disk and
// rebuilds itself when you save. if the new source fails to compile we keep
// the old program running and just print the error, so a typo in a shader
// never takes the window down with it
class Shader {
public:
    Shader(std::filesystem::path vertexPath, std::filesystem::path fragmentPath);
    ~Shader();

    Shader(const Shader&)            = delete;
    Shader& operator=(const Shader&) = delete;

    void use() const;
    bool valid() const { return program_ != 0; }

    // call this once a frame. it only hits the filesystem a few times a
    // second, so leaving it in a release build costs nothing worth measuring
    void reloadIfChanged(double nowSeconds);

    void setMat4(const char* name, const glm::mat4& value) const;
    void setVec3(const char* name, const glm::vec3& value) const;
    void setFloat(const char* name, float value) const;
    void setInt(const char* name, int value) const;

private:
    bool build();
    GLint location(const char* name) const;

    std::filesystem::path vertexPath_;
    std::filesystem::path fragmentPath_;

    std::filesystem::file_time_type vertexStamp_{};
    std::filesystem::file_time_type fragmentStamp_{};

    GLuint program_   = 0;
    double nextCheck_ = 0.0;
};