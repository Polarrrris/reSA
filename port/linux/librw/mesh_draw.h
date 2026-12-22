#pragma once
#include "vkmesh.h"

// Producer. A draw or geometry that can never fit the stream is refused; nothing keeps the pointers.
bool LibrwQueueMesh(const RwvkMesh *);
void LibrwQueuePrepareMesh(uint32_t flags);
void *LibrwQueueGeometry(const void *vertices, uint32_t vertexBytes, const uint16_t *indices, uint32_t indexCount);
void LibrwQueueReleaseGeometry(void *);

// Render thread.
void LibrwDrawMesh(const RwvkMesh *, uint32_t changed);
void LibrwPrepareMesh(uint32_t flags);
bool LibrwUploadGeometry(const RwvkGeometry *);
void LibrwReleaseGeometry(void *);
void LibrwCloseMesh();
void *LibrwNewGeometry(); // Either thread: an empty handle.
