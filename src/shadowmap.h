#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

// a depth-only render target for one directional light.
//
// the idea: draw the scene once from the light's point of view and keep only
// the depth. later, when shading a surface, transform it into that same space
// and ask whether anything was closer to the light. if so, the surface is in
// shadow
class ShadowMap {
public:
    explicit ShadowMap(GLsizei resolution = 2048);
    ~ShadowMap();

    ShadowMap(const ShadowMap&)            = delete;
    ShadowMap& operator=(const ShadowMap&) = delete;

    // binds the framebuffer and clears it. draw the scene after this
    void beginPass();

    // restores the default framebuffer and the viewport you pass in
    void endPass(int windowWidth, int windowHeight);

    void bindTexture(GLuint unit) const;

    // sunDirection points from the scene toward the sun
    glm::mat4 lightSpaceMatrix(const glm::vec3& sunDirection,
                               const glm::vec3& sceneCentre,
                               float sceneRadius) const;

    GLsizei resolution() const { return resolution_; }

private:
    GLsizei resolution_ = 0;
    GLuint  fbo_        = 0;
    GLuint  depthTex_   = 0;
};