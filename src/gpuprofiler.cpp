#include "gpuprofiler.h"

#include <algorithm>
#include <chrono>

namespace {

double nowMs() {
    using clock = std::chrono::steady_clock;
    const auto t = clock::now().time_since_epoch();
    return std::chrono::duration<double, std::milli>(t).count();
}

// two queries per zone, per slot, with headroom
constexpr size_t kQueriesPerSlot = GpuProfiler::kMaxZones * 2;

} // namespace

GpuProfiler::GpuProfiler() {
    queryPool_.resize(kQueriesPerSlot * kFrameLag);
    glGenQueries(static_cast<GLsizei>(queryPool_.size()), queryPool_.data());
}

GpuProfiler::~GpuProfiler() {
    if (!queryPool_.empty()) {
        glDeleteQueries(static_cast<GLsizei>(queryPool_.size()), queryPool_.data());
    }
}

void GpuProfiler::beginFrame() {
    FrameSlot& slot = slots_[frame_ % kFrameLag];

    // this slot holds the frame from kFrameLag ago. by now the gpu has long
    // finished it, so reading back costs nothing
    if (slot.pending) collect(slot);

    slot.zones.clear();
    slot.pending = false;

    openZones_.clear();

    // each slot owns its own third of the pool so nothing is overwritten
    // while the gpu might still be writing to it
    nextQuery_ = static_cast<size_t>(frame_ % kFrameLag) * kQueriesPerSlot;
}

void GpuProfiler::push(const char* name) {
    FrameSlot& slot = slots_[frame_ % kFrameLag];
    if (slot.zones.size() >= kMaxZones) return;
    if (nextQuery_ + 1 >= queryPool_.size()) return;

    Zone zone;
    zone.name       = name;
    zone.depth      = static_cast<int>(openZones_.size());
    zone.startQuery = queryPool_[nextQuery_++];
    zone.endQuery   = queryPool_[nextQuery_++];
    zone.cpuStartMs = nowMs();

    // glQueryCounter records when the gpu reaches this point in the command
    // stream. it does not block, unlike glFinish, which is why timing built
    // on glFinish reports numbers that are both wrong and slower
    glQueryCounter(zone.startQuery, GL_TIMESTAMP);

    slot.zones.push_back(zone);
    openZones_.push_back(static_cast<int>(slot.zones.size()) - 1);
}

void GpuProfiler::pop() {
    if (openZones_.empty()) return;

    FrameSlot& slot = slots_[frame_ % kFrameLag];
    Zone& zone = slot.zones[static_cast<size_t>(openZones_.back())];
    openZones_.pop_back();

    glQueryCounter(zone.endQuery, GL_TIMESTAMP);
    zone.cpuEndMs = nowMs();
}

void GpuProfiler::endFrame() {
    FrameSlot& slot = slots_[frame_ % kFrameLag];
    slot.pending = !slot.zones.empty();
    ++frame_;
}

void GpuProfiler::collect(FrameSlot& slot) {
    std::vector<Result> fresh;
    fresh.reserve(slot.zones.size());

    for (const Zone& zone : slot.zones) {
        GLint ready = 0;
        glGetQueryObjectiv(zone.endQuery, GL_QUERY_RESULT_AVAILABLE, &ready);

        // not ready after three frames is unusual, but dropping the sample is
        // better than blocking the cpu waiting for it
        if (!ready) continue;

        GLuint64 startNs = 0, endNs = 0;
        glGetQueryObjectui64v(zone.startQuery, GL_QUERY_RESULT, &startNs);
        glGetQueryObjectui64v(zone.endQuery, GL_QUERY_RESULT, &endNs);

        Result result;
        result.name  = zone.name;
        result.depth = zone.depth;
        result.gpuMs = static_cast<double>(endNs - startNs) / 1.0e6;
        result.cpuMs = zone.cpuEndMs - zone.cpuStartMs;
        fresh.push_back(result);
    }

    if (fresh.empty()) return;

    // raw per-frame numbers jitter too much to read. smooth them so the
    // display is stable while still reacting within a few frames
    if (results_.size() != fresh.size()) {
        results_ = fresh;
        return;
    }

    for (size_t i = 0; i < fresh.size(); ++i) {
        if (results_[i].name != fresh[i].name) { results_ = fresh; return; }
        results_[i].gpuMs += (fresh[i].gpuMs - results_[i].gpuMs) * smoothing_;
        results_[i].cpuMs += (fresh[i].cpuMs - results_[i].cpuMs) * smoothing_;
    }
}