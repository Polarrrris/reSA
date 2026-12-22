#pragma once
#include <rwcore.h>

enum { PORT_SCREEN_TEXTURED = 1, PORT_SCREEN_ALPHA_TEST = 2 };
// The render states a 2D draw takes: flags, the constant fog (its colour and amount) and the alpha threshold.
unsigned PortScreenMaterial(float fog[4], float *alphaRef);
void PortInitIm2D(RwDevice *);
