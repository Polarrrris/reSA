#pragma once

/* No engine, pipeline, pool or device-owned pointers cross this interface.
 * The vertex spans and optional column-major matrix are borrowed for this call. */
typedef enum LibrwTopology {
    LIBRW_LINES, LIBRW_LINE_STRIP, LIBRW_TRIANGLES, LIBRW_TRIANGLE_STRIP, LIBRW_TRIANGLE_FAN
} LibrwTopology;
typedef struct LibrwDrawVertex {
    float xyz[3], uv[2];
    unsigned char rgba[4];
} LibrwDrawVertex;
typedef struct LibrwDrawSink {
    int (*begin)(LibrwTopology topology, int alpha, const float *matrix);
    void (*vertices)(const LibrwDrawVertex *span, unsigned count, int textured);
    void (*end)(int popMatrix);
} LibrwDrawSink;
#ifdef __cplusplus
extern "C" {
#endif
const LibrwDrawSink *PortImmediateSink(void);
#ifdef __cplusplus
}
#endif
