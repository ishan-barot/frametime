#pragma once

#include <array>
#include <vector>

#include <glad/glad.h>

// per-pass GPU timing using timestamp queries.
//
// the GPU runs behind the CPU. asking for a result the same frame you issued
// it means waiting for the GPU to catch up, which stalls the pipeline and
// makes the number you measure larger than the number you were trying to
// measure. the fix is a ring: write queries into slot N, read slot N a few
// frames later when the answers are already sitting there
class GpuProfiler {
public:
    static constexpr int   kFrameLag     = 3;
    static constexpr int   kMaxZones     = 32;
    static constexpr float kDefaultSmoothing = 0.1f; // exponential moving average

    struct Result {
        const char* name  = nullptr;
        int         depth = 0;
        double      gpuMs = 0.0;
        double      cpuMs = 0.0;
    };

    GpuProfiler();
    ~GpuProfiler();

    GpuProfiler(const GpuProfiler&)            = delete;
    GpuProfiler& operator=(const GpuProfiler&) = delete;

    void beginFrame();
    void push(const char* name);
    void pop();
    void endFrame();

    const std::vector<Result>& results() const { return results_; }

    // 1.0 means no smoothing at all: every sample is the raw frame. the
    // benchmark needs that, because percentiles over a smoothed signal
    // describe the filter, not the renderer
    void setSmoothing(float alpha) { smoothing_ = alpha; }
    bool resultsReady() const { return !results_.empty(); }

private:
    struct Zone {
        const char* name       = nullptr;
        int         depth      = 0;
        GLuint      startQuery = 0;
        GLuint      endQuery   = 0;
        double      cpuStartMs = 0.0;
        double      cpuEndMs   = 0.0;
    };

    struct FrameSlot {
        std::vector<Zone> zones;
        bool              pending = false;
    };

    void collect(FrameSlot& slot);

    std::array<FrameSlot, kFrameLag> slots_{};

    // queries are expensive to create, so make them once and hand them out
    std::vector<GLuint> queryPool_;
    size_t              nextQuery_ = 0;

    std::vector<int> openZones_;   // indices into the current slot
    std::vector<Result> results_;

    int   frame_     = 0;
    float smoothing_ = kDefaultSmoothing;
};