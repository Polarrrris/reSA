#include "src/lodepng/lodepng.h"
#include <cstddef>
#include <cstdlib>

// Use the codec built into the RW_NULL reader. The host file interface
// remains authoritative: no native filename or FILE pointer crosses over.
extern "C" int ReaderPNG(unsigned char **encoded, size_t *size, const unsigned char *rgba,
                         unsigned width, unsigned height)
{
    return lodepng_encode32(encoded, size, rgba, width, height) == 0;
}
