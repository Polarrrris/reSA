// The turn between two steps' matrices (Core/RotationBetween.h, docs/frame-steps.md): wheels on both sides, steered,
// tilted, wide and mirrored, turned a little to almost half round in a step. Halfway and at every other share the
// matrix has to be the wheel's own at that share of its spin. Run by ctest.
#include "Core/RotationBetween.h"

#include <stdio.h>

static int failures, checks;

#define PI_ 3.14159265358979f

// columns of (turn about z) * (about y) * (about x) * (scale)
static void Wheel(float m[3][3], float spin, float tilt, float steer, const float scale[3])
{
    const float sx = sinf(spin), cx = cosf(spin), sy = sinf(tilt), cy = cosf(tilt), sz = sinf(steer), cz = cosf(steer);
    const float r[3][3] = {
        {cz * cy, sz * cy, -sy},
        {cz * sy * sx - sz * cx, sz * sy * sx + cz * cx, cy * sx},
        {cz * sy * cx + sz * sx, sz * sy * cx - cz * sx, cy * cx},
    };
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            m[i][k] = r[i][k] * scale[i];
}

static float Difference(const float a[3][3], const float b[3][3])
{
    float most = 0.0f;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            most = fabsf(a[i][k] - b[i][k]) > most ? fabsf(a[i][k] - b[i][k]) : most;
    return most;
}

int main()
{
    static const float scales[][3] = {{1, 1, 1}, {0.9f, 0.7f, 0.7f}, {-1, 1, 1}, {-0.8f, 0.7f, 0.7f}};
    static const float turns[] = {-2.9f, -1.6f, -0.3f, 0.0f, 0.02f, 0.7f, 1.1f, 2.0f, 3.0f};
    for (int s = 0; s < 4; s++)
        for (int side = 0; side < 2; side++)
            for (int steer = -2; steer <= 2; steer++)
                for (int tilt = -1; tilt <= 1; tilt++)
                    for (int start = 0; start < 24; start++)
                        for (int t = 0; t < 9; t++)
                            for (int share = 0; share <= 4; share++)
                            {
                                const float z = steer * 0.25f + side * PI_, y = tilt * 0.12f;
                                const float x = start * PI_ / 12.0f, alpha = share * 0.25f;
                                float from[3][3], to[3][3], wanted[3][3], result[3][3];
                                Wheel(from, x, y, z, scales[s]);
                                Wheel(to, x + turns[t], y, z, scales[s]);
                                Wheel(wanted, x + turns[t] * alpha, y, z, scales[s]);
                                checks++;
                                if (RotationBetween::Mix(result, from, to, alpha) && Difference(result, wanted) < 0.002f)
                                    continue;
                                if (failures++ < 10)
                                    fprintf(stderr, "scale %d side %d steer %d tilt %d start %d turn %g share %g\n", s,
                                            side, steer, tilt, start, turns[t], alpha);
                            }

    // no turn between a matrix and its mirror image, or from one without a size
    float from[3][3], to[3][3], result[3][3];
    const float none[3] = {0, 1, 1};
    Wheel(from, 0.3f, 0, 0, scales[0]);
    Wheel(to, 0.3f, 0, 0, scales[2]);
    failures += RotationBetween::Mix(result, from, to, 0.5f);
    Wheel(to, 0.3f, 0, 0, none);
    failures += RotationBetween::Mix(result, from, to, 0.5f);

    if (failures)
        fprintf(stderr, "rotation_between_test: %d of %d failed\n", failures, checks + 2);
    else
        printf("rotation_between_test: %d checks passed\n", checks + 2);
    return failures != 0;
}
