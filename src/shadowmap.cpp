#include "shadowmap.h"

#include <cstdio>

#include <glm/gtc/matrix_transform.hpp>

ShadowMap::ShadowMap(GLsizei resolution) : resolution_(resolution) {
    glCreateTextures(GL_TEXTURE_2D, 1, &depthTex_);

    // 32 bit float depth. 24 bit works too, but the extra precision costs
    // nothing here and removes one source of shadow acne
    glTextureStorage2D(depthTex_, 1, GL_DEPTH_COMPONENT32F, resolution_, resolution_);

    glTextureParameteri(depthTex_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(depthTex_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    // anything outside the light's view should be treated as fully lit, not
    // repeated or clamped to the edge texel. a white border depth of 1.0 means
    // "nothing was ever closer to the light here"
    glTextureParameteri(depthTex_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(depthTex_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTextureParameterfv(depthTex_, GL_TEXTURE_BORDER_COLOR, border);

    glCreateFramebuffers(1, &fbo_);
    glNamedFramebufferTexture(fbo_, GL_DEPTH_ATTACHMENT, depthTex_, 0);

    // a framebuffer with no colour attachment is incomplete unless you say so
    // explicitly. we only want depth, so tell gl not to expect colour
    glNamedFramebufferDrawBuffer(fbo_, GL_NONE);
    glNamedFramebufferReadBuffer(fbo_, GL_NONE);

    const GLenum status = glCheckNamedFramebufferStatus(fbo_, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "[shadow] framebuffer incomplete: 0x%x\n", status);
    }
}

ShadowMap::~ShadowMap() {
    if (fbo_ != 0)      glDeleteFramebuffers(1, &fbo_);
    if (depthTex_ != 0) glDeleteTextures(1, &depthTex_);
}

void ShadowMap::beginPass() {
    // the shadow texture lives on unit 1 during the main pass. detach it
    // before we render into it, otherwise it is bound for reading and writing
    // at the same time, which is a feedback loop and undefined behaviour
    glBindTextureUnit(kShadowTextureUnit, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, resolution_, resolution_);
    glClear(GL_DEPTH_BUFFER_BIT);

    // draw back faces into the depth map instead of front faces. the depth
    // written is then the far side of each object, which pushes the comparison
    // away from the lit surface and kills most shadow acne for free
    glCullFace(GL_FRONT);
}

void ShadowMap::endPass(GLuint targetFbo, int viewportWidth, int viewportHeight) {
    glCullFace(GL_BACK);
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glViewport(0, 0, viewportWidth, viewportHeight);
}

void ShadowMap::bindTexture(GLuint unit) const {
    glBindTextureUnit(unit, depthTex_);
}

glm::mat4 ShadowMap::lightSpaceMatrix(const glm::vec3& sunDirection,
                                      const glm::vec3& sceneCentre,
                                      float sceneRadius) const {
    const glm::vec3 direction = glm::normalize(sunDirection);

    // park the light far enough back that the whole scene sits in front of it
    const glm::vec3 eye = sceneCentre + direction * (sceneRadius * 2.0f);

    // a directional light has parallel rays, so the projection is orthographic,
    // not perspective. the box is sized to just contain the scene: any bigger
    // and every shadow map texel covers more world space, which is exactly
    // what makes shadows look blocky
    glm::vec3 up{0.0f, 1.0f, 0.0f};
    if (glm::abs(glm::dot(direction, up)) > 0.99f) {
        up = glm::vec3{0.0f, 0.0f, 1.0f}; // sun straight overhead, pick another up
    }

    const glm::mat4 view = glm::lookAt(eye, sceneCentre, up);
    const glm::mat4 projection = glm::ortho(-sceneRadius, sceneRadius,
                                            -sceneRadius, sceneRadius,
                                            0.1f, sceneRadius * 4.0f);
    return projection * view;
}