// Until the last C module is gone: its pages come from the running engine.
#include "../librw/reader.h"
#include <rw.h>
std::mutex cpuReader::mutex;
bool cpuReader::ready() { return rw::engine != nullptr; }
