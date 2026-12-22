// Link with -fsanitize=leak and the RW_NULL reader. Use an admitted PC UI
// dictionary to start its shared engine without a window or graphics device.
// Return normally so the reader destructor runs before the exit leak check.
#include "../librw/ui.h"
#include <cstdio>

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "Usage: librw_shutdown path/to/LOADSCS.txd\n");
        return 2;
    }
    auto accept = [](void *, const UiMip &) { return true; };
    if (LibrwReadUi(argv[1], nullptr, accept) <= 0) {
        std::fprintf(stderr, "CPU reader did not import the fixture\n");
        return 1;
    }
    return 0;
}
