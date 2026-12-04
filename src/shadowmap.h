#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

// which texture unit the shadow map lives on during the main pass. unit 0 is
// deliberately left alone: nvidia's debug output complains loudly whenever a
// sampler points at an empty unit 0, and keeping it out of the picture is
// simpler than filtering the noise
constexpr GLuint kShadowTextureUnit = 1;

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

    // restores the framebuffer you name and the viewport you pass in.
    // targetFbo is 0 for the window, or an offscreen fbo in golden mode
    void endPass(GLuint targetFbo, int viewportWidth, int viewportHeight);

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