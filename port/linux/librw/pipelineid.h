#pragma once
#include <cstdint>
namespace rw { struct Atomic; }
namespace cpuPipelineID {
constexpr uint32_t id = 0x0253f2f3;
bool attach();
uint32_t get(const rw::Atomic *atomic);
}
