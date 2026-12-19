#pragma once
#include <mutex>

#include "gpu/state.h"

namespace d3d {

__declspec(dllexport) void MirrorBurnoutState(uint32_t address, uint32_t value);
__declspec(dllexport) void SubmitBurnoutMesh(uint32_t topology, uint32_t first, uint32_t count,
                       uint32_t indices, uint32_t vertices, uint32_t stride);
gpu::State& State();
std::recursive_mutex& Lock();

}  // namespace d3d
