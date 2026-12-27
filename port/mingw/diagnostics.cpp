// diagnostics.cpp's start-up line on Windows; its long report is about Linux' libraries and drivers.
#include "../linux/platform/platform.h"

#include <SDL.h>
#include <stdarg.h>
#include <stdio.h>

static char line[512];

void PortDiagnosticsSetGL(bool, const char *, ...) {} // the package draws with Vulkan only
const char *PortDiagnosticsSoftwareGL() { return NULL; }
void PortDiagnosticsPrintLine()
{
    SDL_version sdl;
    SDL_GetVersion(&sdl);
    const char *failure = PortRenderFailure();
    snprintf(line, sizeof(line), "gta_sa: windows x86_64, SDL %d.%d.%d, renderer %s%s%s", sdl.major, sdl.minor, sdl.patch,
             PortRenderSelected(), *failure ? " failed: " : ", ", *failure ? failure : PortRenderDescription());
    fprintf(stderr, "%s\n", line);
}
const char *PortDiagnosticsLine() { return line; }
int PortDiagnose()
{
    printf("The full report is only in the Linux version.\n");
    return 1;
}
