#include "golden.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image.h"
#include "stb_image_write.h"

#include "camera.h"

namespace {

const char* flagValue(int argc, char** argv, const char* name) {
    const size_t length = std::strlen(name);
    for (int i = 1; i < argc; ++i) {
        if (std::strncmp(argv[i], name, length) == 0 && argv[i][length] == '=') {
            return argv[i] + length + 1;
        }
    }
    return nullptr;
}

// turns "NVIDIA GeForce RTX 4070/PCIe/SSE2" into "nvidia_geforce_rtx_4070"
// so reference images from different renderers never collide
std::string slugify(const char* text) {
    std::string out;
    if (text == nullptr) return "unknown";

    for (const char* p = text; *p != '\0' && out.size() < 40; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (std::isalnum(c)) {
            out.push_back(static_cast<char>(std::tolower(c)));
        } else if (!out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "unknown" : out;
}

} // namespace

Golden::Mode Golden::parseMode(int argc, char** argv) {
    const char* value = flagValue(argc, argv, "--golden");
    if (value == nullptr) return Mode::Off;
    if (std::strcmp(value, "write") == 0) return Mode::Write;
    if (std::strcmp(value, "check") == 0) return Mode::Check;
    std::fprintf(stderr, "[golden] unknown mode '%s', expected write or check\n", value);
    return Mode::Off;
}

std::string Golden::parseDir(int argc, char** argv) {
    const char* value = flagValue(argc, argv, "--golden-dir");
    return value != nullptr ? std::string(value) : std::string("tests/golden");
}

Golden::Golden(Mode mode, std::string baseDir, const glm::vec3& sceneCentre,
               float sceneRadius)
    : mode_(mode),
      baseDir_(std::move(baseDir)),
      sceneCentre_(sceneCentre),
      sceneRadius_(sceneRadius) {}

Golden::~Golden() {
    if (fbo_ != 0)       glDeleteFramebuffers(1, &fbo_);
    if (colourTex_ != 0) glDeleteTextures(1, &colourTex_);
    if (depthRbo_ != 0)  glDeleteRenderbuffers(1, &depthRbo_);
}

bool Golden::init() {
    if (mode_ == Mode::Off) return true;

    rendererDir_ = baseDir_ + "/" +
                   slugify(reinterpret_cast<const char*>(glGetString(GL_RENDERER)));

    // a fixed offscreen size means the reference images do not depend on
    // whatever the window happened to be when they were made
    glCreateTextures(GL_TEXTURE_2D, 1, &colourTex_);
    glTextureStorage2D(colourTex_, 1, GL_RGBA8, kWidth, kHeight);
    glTextureParameteri(colourTex_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(colourTex_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glCreateRenderbuffers(1, &depthRbo_);
    glNamedRenderbufferStorage(depthRbo_, GL_DEPTH_COMPONENT24, kWidth, kHeight);

    glCreateFramebuffers(1, &fbo_);
    glNamedFramebufferTexture(fbo_, GL_COLOR_ATTACHMENT0, colourTex_, 0);
    glNamedFramebufferRenderbuffer(fbo_, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo_);

    const GLenum status = glCheckNamedFramebufferStatus(fbo_, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "[golden] framebuffer incomplete: 0x%x\n", status);
        return false;
    }

    std::printf("[golden] %s, %dx%d, %d frames, dir %s\n",
                mode_ == Mode::Write ? "writing references" : "checking against references",
                kWidth, kHeight, kFrameCount, rendererDir_.c_str());
    return true;
}

std::string Golden::framePath(int index) const {
    char name[64];
    std::snprintf(name, sizeof(name), "/frame_%02d.png", index);
    return rendererDir_ + name;
}

void Golden::driveCamera(Camera& camera) const {
    // spread the frames around the orbit so the set covers wide shots and
    // close passes, and so a change to any one pass tends to show up
    const float t = static_cast<float>(frame_) / static_cast<float>(kFrameCount);

    constexpr float kTau = 6.2831853f;
    const float angle  = t * kTau;
    const float radius = sceneRadius_ * (0.45f + 0.55f * (0.5f + 0.5f * std::sin(t * kTau * 2.0f)));
    const float height = sceneRadius_ * (0.08f + 0.35f * (0.5f + 0.5f * std::cos(t * kTau)));

    camera.lookFrom({sceneCentre_.x + std::cos(angle) * radius,
                     sceneCentre_.y + height,
                     sceneCentre_.z + std::sin(angle) * radius},
                    sceneCentre_);
}

void Golden::consumeFrame() {
    if (mode_ == Mode::Off || finished()) return;

    std::vector<unsigned char> pixels(static_cast<size_t>(kWidth) * kHeight * 4);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);

    // gl's origin is bottom left, png's is top left
    stbi_flip_vertically_on_write(1);

    const std::string path = framePath(frame_);

    if (mode_ == Mode::Write) {
        std::error_code ec;
        std::filesystem::create_directories(rendererDir_, ec);

        if (stbi_write_png(path.c_str(), kWidth, kHeight, 4,
                           pixels.data(), kWidth * 4) == 0) {
            std::fprintf(stderr, "[golden] could not write %s\n", path.c_str());
            ++failures_;
        } else {
            ++written_;
        }
        ++frame_;
        return;
    }

    // ---- check ----------------------------------------------------------
    int refWidth = 0, refHeight = 0, refChannels = 0;
    unsigned char* reference =
        stbi_load(path.c_str(), &refWidth, &refHeight, &refChannels, 4);

    if (reference == nullptr) {
        std::fprintf(stderr, "[golden] FAIL frame %d: no reference at %s\n",
                     frame_, path.c_str());
        ++failures_;
        ++frame_;
        return;
    }

    if (refWidth != kWidth || refHeight != kHeight) {
        std::fprintf(stderr, "[golden] FAIL frame %d: reference is %dx%d, expected %dx%d\n",
                     frame_, refWidth, refHeight, kWidth, kHeight);
        stbi_image_free(reference);
        ++failures_;
        ++frame_;
        return;
    }

    // the rendered buffer is bottom-up and the loaded png is top-down, so
    // walk the reference backwards by row rather than flipping a copy
    size_t differing = 0;
    int    worst     = 0;

    for (int y = 0; y < kHeight; ++y) {
        const unsigned char* rowRendered = pixels.data() + static_cast<size_t>(y) * kWidth * 4;
        const unsigned char* rowReference =
            reference + static_cast<size_t>(kHeight - 1 - y) * kWidth * 4;

        for (int x = 0; x < kWidth; ++x) {
            int pixelWorst = 0;
            for (int c = 0; c < 3; ++c) { // alpha is always 255 here
                const int delta = std::abs(static_cast<int>(rowRendered[x * 4 + c]) -
                                           static_cast<int>(rowReference[x * 4 + c]));
                pixelWorst = std::max(pixelWorst, delta);
            }
            worst = std::max(worst, pixelWorst);
            if (pixelWorst > kChannelTolerance) ++differing;
        }
    }

    stbi_image_free(reference);

    const double fraction = static_cast<double>(differing) /
                            (static_cast<double>(kWidth) * kHeight);

    if (fraction > kMaxDifferingFraction) {
        std::fprintf(stderr,
                     "[golden] FAIL frame %d: %.3f%% of pixels differ "
                     "(limit %.3f%%), worst channel delta %d\n",
                     frame_, fraction * 100.0,
                     kMaxDifferingFraction * 100.0, worst);
        ++failures_;
    } else {
        std::printf("[golden] ok   frame %d: %.3f%% differ, worst delta %d\n",
                    frame_, fraction * 100.0, worst);
    }

    ++frame_;
}

int Golden::exitCode() const {
    if (mode_ == Mode::Off) return 0;

    if (mode_ == Mode::Write) {
        std::printf("[golden] wrote %d reference images to %s\n",
                    written_, rendererDir_.c_str());
        return failures_ == 0 ? 0 : 1;
    }

    if (failures_ == 0) {
        std::printf("[golden] all %d frames match\n", kFrameCount);
        return 0;
    }
    std::fprintf(stderr, "[golden] %d of %d frames FAILED\n", failures_, kFrameCount);
    return 1;
}