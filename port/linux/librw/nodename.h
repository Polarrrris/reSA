#pragma once
#include <cstdint>
namespace rw { struct Frame; }

// Match the PC NodeNamePlugin wire ID and its 24-byte frame storage.
namespace cpuNodeName {
constexpr uint32_t id = 0x0253f2fe;
constexpr unsigned capacity = 24;
bool attach();
const char *get(const rw::Frame *frame);
}
