#pragma once
#include "display_abi.h"

enum { PORT_SCREEN_TEXTURED = 1, PORT_SCREEN_ALPHA_TEST = 2 };
// The render states a 2D draw takes: flags, the constant fog (its colour and amount) and the alpha threshold.
unsigned PortScreenMaterial(float fog[4], float *alphaRef);
// A textured rectangle in clip space. The caller has set the texture, depth and blend states.
bool PortScreenQuad(const LibrwRasterQuad *);
void PortInitIm2D(RwDevice *);
