#pragma once

#include <string>
#include <vector>

#include <glm/glm.hpp>

class Camera;

// what a single benchmark run is configured to do. everything here comes off
// the command line so a run is fully described by the command that started it
struct BenchConfig {
    bool        enabled   = false;
    int         frames    = 2000;
    int         warmup    = 200;   // discarded: shader compiles, caches cold
    bool        instanced = true;
    bool        culling   = true;
    bool        pcf       = true;
    std::string label     = "run";
    std::string outDir    = "bench";
};

BenchConfig parseBenchArgs(int argc, char** argv);

// one frame's worth of numbers
struct BenchSample {
    double cpuMs       = 0.0;
    double gpuFrameMs  = 0.0;
    double cullCpuMs   = 0.0;
    double shadowGpuMs = 0.0;
    double mainGpuMs   = 0.0;
    int    visible     = 0;
    int    draws       = 0;
};

class Benchmark {
public:
    explicit Benchmark(BenchConfig config, const glm::vec3& sceneCentre,
                       float sceneRadius);

    bool enabled() const { return config_.enabled; }
    bool finished() const { return frame_ >= config_.warmup + config_.frames; }

    // puts the camera at a position that depends only on the frame number, so
    // two runs see exactly the same thing. no mouse, no wall clock
    void driveCamera(Camera& camera) const;

    void record(const BenchSample& sample);

    // writes the per-frame csv and appends one row to the summary csv, then
    // prints the summary to stdout
    void finish() const;

private:
    double percentile(const std::vector<double>& sorted, double p) const;

    BenchConfig config_;
    glm::vec3   sceneCentre_{0.0f};
    float       sceneRadius_ = 1.0f;

    int                      frame_ = 0;
    std::vector<BenchSample> samples_;
};