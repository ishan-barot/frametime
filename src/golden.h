#pragma once

#include <string>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

class Camera;

// golden-image regression testing.
//
// render a handful of fixed frames into an offscreen buffer at a fixed
// resolution, then either save them as reference images or compare against
// the ones already saved. a shader edit that quietly darkens every surface
// fails the build instead of shipping.
//
// references are stored per renderer, because a software rasteriser and an
// nvidia gpu do not produce identical pixels and never will. CI compares
// llvmpipe against llvmpipe; your machine compares your gpu against your gpu
class Golden {
public:
    enum class Mode { Off, Write, Check };

    static Mode parseMode(int argc, char** argv);
    static std::string parseDir(int argc, char** argv);

    Golden(Mode mode, std::string baseDir, const glm::vec3& sceneCentre,
           float sceneRadius);
    ~Golden();

    bool active() const { return mode_ != Mode::Off; }
    bool finished() const { return frame_ >= kFrameCount; }

    // call once after the gl context exists
    bool init();

    GLuint framebuffer() const { return fbo_; }
    int    width()  const { return kWidth; }
    int    height() const { return kHeight; }

    // positions the camera for the frame about to be rendered
    void driveCamera(Camera& camera) const;

    // reads back the frame just rendered and writes or compares it
    void consumeFrame();

    // 0 when every frame matched, 1 when anything failed
    int exitCode() const;

private:
    static constexpr int kFrameCount = 8;
    static constexpr int kWidth      = 640;
    static constexpr int kHeight     = 360;

    // a pixel counts as different when any channel moves by more than this.
    // small enough to catch a real change, loose enough to survive the last
    // bit of floating point wobble between driver versions
    static constexpr int kChannelTolerance = 8;

    // and the frame fails only when enough pixels move. a couple of edge
    // pixels shifting is not a regression
    static constexpr double kMaxDifferingFraction = 0.005;

    std::string framePath(int index) const;

    Mode        mode_ = Mode::Off;
    std::string baseDir_;
    std::string rendererDir_;

    glm::vec3 sceneCentre_{0.0f};
    float     sceneRadius_ = 1.0f;

    GLuint fbo_        = 0;
    GLuint colourTex_  = 0;
    GLuint depthRbo_   = 0;

    int frame_    = 0;
    int failures_ = 0;
    int written_  = 0;
};