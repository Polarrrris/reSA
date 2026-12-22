#pragma once
#include "vkscreen.h"

// Producer: copies the draw into the stream, or records it now after the render thread has joined.
// False if it can never fit.
bool LibrwQueueScreen(const RwvkScreen *);
void LibrwDrawScreen(const RwvkScreen *);
void LibrwCloseScreen();
