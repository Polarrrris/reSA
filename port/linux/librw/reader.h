#pragma once
#include <mutex>

// All RW_NULL entry points share one engine. Call ready with the mutex held.
namespace cpuReader {
extern std::mutex mutex;
bool ready();
}
