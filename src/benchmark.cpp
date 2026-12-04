#include "benchmark.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "camera.h"

namespace {

bool matchFlag(const char* arg, const char* name, const char*& value) {
    const size_t length = std::strlen(name);
    if (std::strncmp(arg, name, length) != 0) return false;
    if (arg[length] != '=') return false;
    value = arg + length + 1;
    return true;
}

bool parseBool(const char* text) {
    return !(std::strcmp(text, "0") == 0 ||
             std::strcmp(text, "off") == 0 ||
             std::strcmp(text, "false") == 0);
}

} // namespace

BenchConfig parseBenchArgs(int argc, char** argv) {
    BenchConfig config;
    const char* value = nullptr;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];

        if (std::strcmp(arg, "--bench") == 0)            { config.enabled   = true; }
        else if (matchFlag(arg, "--frames",    value))   { config.frames    = std::atoi(value); }
        else if (matchFlag(arg, "--warmup",    value))   { config.warmup    = std::atoi(value); }
        else if (matchFlag(arg, "--instanced", value))   { config.instanced = parseBool(value); }
        else if (matchFlag(arg, "--cull",      value))   { config.culling   = parseBool(value); }
        else if (matchFlag(arg, "--pcf",       value))   { config.pcf       = parseBool(value); }
        else if (matchFlag(arg, "--label",     value))   { config.label     = value; }
        else if (matchFlag(arg, "--out",       value))   { config.outDir    = value; }
        else if (std::strcmp(arg, "--help") == 0) {
            std::printf(
                "usage: frametime [--bench] [--frames=N] [--warmup=N]\n"
                "                 [--instanced=0|1] [--cull=0|1] [--pcf=0|1]\n"
                "                 [--label=NAME] [--out=DIR]\n");
        }
    }
    return config;
}

Benchmark::Benchmark(BenchConfig config, const glm::vec3& sceneCentre,
                     float sceneRadius)
    : config_(std::move(config)),
      sceneCentre_(sceneCentre),
      sceneRadius_(sceneRadius) {
    if (config_.enabled) samples_.reserve(static_cast<size_t>(config_.frames));
}

void Benchmark::driveCamera(Camera& camera) const {
    // one full orbit over the run, with the distance and height swinging on
    // their own cycles. that way the path covers wide shots where almost
    // everything is visible and low passes where culling bites hard, and it
    // covers them in the same order every single run
    const float t = static_cast<float>(frame_) /
                    static_cast<float>(config_.warmup + config_.frames);

    constexpr float kTau = 6.2831853f;

    const float angle  = t * kTau;
    const float radius = sceneRadius_ * (0.45f + 0.55f * (0.5f + 0.5f * std::sin(t * kTau * 2.0f)));
    const float height = sceneRadius_ * (0.08f + 0.35f * (0.5f + 0.5f * std::cos(t * kTau)));

    const glm::vec3 position{
        sceneCentre_.x + std::cos(angle) * radius,
        sceneCentre_.y + height,
        sceneCentre_.z + std::sin(angle) * radius,
    };

    camera.lookFrom(position, sceneCentre_);
}

void Benchmark::record(const BenchSample& sample) {
    ++frame_;
    if (frame_ <= config_.warmup) return;   // still warming up, throw it away
    samples_.push_back(sample);
}

double Benchmark::percentile(const std::vector<double>& sorted, double p) const {
    if (sorted.empty()) return 0.0;

    // nearest-rank on an already sorted vector. with a couple of thousand
    // samples the difference against an interpolating definition is noise
    const double position = p * static_cast<double>(sorted.size() - 1);
    const size_t index = static_cast<size_t>(std::llround(position));
    return sorted[std::min(index, sorted.size() - 1)];
}

void Benchmark::finish() const {
    if (samples_.empty()) {
        std::printf("[bench] no samples collected\n");
        return;
    }

    std::error_code ec;
    std::filesystem::create_directories(config_.outDir, ec);

    const std::string perFrame = config_.outDir + "/" + config_.label + ".csv";

    {
        std::ofstream out(perFrame);
        out << "frame,cpu_ms,gpu_frame_ms,cull_cpu_ms,shadow_gpu_ms,main_gpu_ms,visible,draws\n";
        for (size_t i = 0; i < samples_.size(); ++i) {
            const BenchSample& s = samples_[i];
            out << i << ','
                << s.cpuMs << ',' << s.gpuFrameMs << ',' << s.cullCpuMs << ','
                << s.shadowGpuMs << ',' << s.mainGpuMs << ','
                << s.visible << ',' << s.draws << '\n';
        }
    }

    std::vector<double> gpu, cpu;
    gpu.reserve(samples_.size());
    cpu.reserve(samples_.size());
    double gpuSum = 0.0, cullSum = 0.0, shadowSum = 0.0, mainSum = 0.0;
    long long visibleSum = 0;

    for (const BenchSample& s : samples_) {
        gpu.push_back(s.gpuFrameMs);
        cpu.push_back(s.cpuMs);
        gpuSum     += s.gpuFrameMs;
        cullSum    += s.cullCpuMs;
        shadowSum  += s.shadowGpuMs;
        mainSum    += s.mainGpuMs;
        visibleSum += s.visible;
    }

    std::sort(gpu.begin(), gpu.end());
    std::sort(cpu.begin(), cpu.end());

    const double n       = static_cast<double>(samples_.size());
    const double gpuP50  = percentile(gpu, 0.50);
    const double gpuP95  = percentile(gpu, 0.95);
    const double gpuP99  = percentile(gpu, 0.99);
    const double cpuP50  = percentile(cpu, 0.50);
    const double cpuP95  = percentile(cpu, 0.95);
    const double cpuP99  = percentile(cpu, 0.99);

    const std::string summaryPath = config_.outDir + "/summary.csv";
    const bool summaryExists = std::filesystem::exists(summaryPath);

    {
        std::ofstream out(summaryPath, std::ios::app);
        if (!summaryExists) {
            out << "label,frames,instanced,cull,pcf,"
                   "gpu_p50,gpu_p95,gpu_p99,cpu_p50,cpu_p95,cpu_p99,"
                   "gpu_mean,cull_mean,shadow_mean,main_mean,visible_mean\n";
        }
        out << config_.label << ',' << samples_.size() << ','
            << (config_.instanced ? 1 : 0) << ','
            << (config_.culling   ? 1 : 0) << ','
            << (config_.pcf       ? 1 : 0) << ','
            << gpuP50 << ',' << gpuP95 << ',' << gpuP99 << ','
            << cpuP50 << ',' << cpuP95 << ',' << cpuP99 << ','
            << gpuSum / n << ',' << cullSum / n << ','
            << shadowSum / n << ',' << mainSum / n << ','
            << static_cast<double>(visibleSum) / n << '\n';
    }

    std::printf("\n=== bench: %s ===\n", config_.label.c_str());
    std::printf("config      instanced=%d cull=%d pcf=%d\n",
                config_.instanced, config_.culling, config_.pcf);
    std::printf("samples     %zu frames (%d warmup discarded)\n",
                samples_.size(), config_.warmup);
    std::printf("gpu frame   p50 %.3f  p95 %.3f  p99 %.3f  mean %.3f ms\n",
                gpuP50, gpuP95, gpuP99, gpuSum / n);
    std::printf("cpu frame   p50 %.3f  p95 %.3f  p99 %.3f ms\n",
                cpuP50, cpuP95, cpuP99);
    std::printf("gpu split   shadow %.3f  main %.3f ms (mean)\n",
                shadowSum / n, mainSum / n);
    std::printf("cull cpu    %.3f ms (mean)\n", cullSum / n);
    std::printf("visible     %.0f of scene (mean)\n",
                static_cast<double>(visibleSum) / n);
    std::printf("wrote       %s\n", perFrame.c_str());
    std::printf("appended    %s\n\n", summaryPath.c_str());
}