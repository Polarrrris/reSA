// New (not PC's): the turn between two steps' matrices for FrameSteps.cpp, apart from the game so that
// port/linux/tests/rotation_between.cpp can check it. The axes may have any length and be mirrored: both are kept.
// CQuaternion::Set isn't used: PC's takes a difference for x where y is the largest (it's the sum),
// so half of the turns of a wheel on the driver's side came out about another axis
#pragma once

#include <math.h>

namespace RotationBetween
{
// The matrix's turn as x, y, z, w and its axes' lengths, the first negative for a mirrored one. False when the axes
// aren't at right angles, or one has no length
inline bool Read(const float axis[3][3], float quat[4], float length[3])
{
    float u[3][3];
    for (int i = 0; i < 3; i++)
    {
        length[i] = sqrtf(axis[i][0] * axis[i][0] + axis[i][1] * axis[i][1] + axis[i][2] * axis[i][2]);
        if (!(length[i] > 1e-6f))
            return false;
        for (int k = 0; k < 3; k++)
            u[i][k] = axis[i][k] / length[i];
    }
    for (int i = 0; i < 3; i++)
    {
        const int j = (i + 1) % 3;
        if (fabsf(u[i][0] * u[j][0] + u[i][1] * u[j][1] + u[i][2] * u[j][2]) > 0.02f)
            return false;
    }
    const float side = u[0][0] * (u[1][1] * u[2][2] - u[1][2] * u[2][1]) -
                       u[0][1] * (u[1][0] * u[2][2] - u[1][2] * u[2][0]) +
                       u[0][2] * (u[1][0] * u[2][1] - u[1][1] * u[2][0]);
    if (side < 0.0f)
    {
        length[0] = -length[0];
        for (int k = 0; k < 3; k++)
            u[0][k] = -u[0][k];
    }

    const float trace = u[0][0] + u[1][1] + u[2][2];
    if (trace > 0.0f)
    {
        const float s = 2.0f * sqrtf(trace + 1.0f);
        quat[0] = (u[1][2] - u[2][1]) / s;
        quat[1] = (u[2][0] - u[0][2]) / s;
        quat[2] = (u[0][1] - u[1][0]) / s;
        quat[3] = 0.25f * s;
        return true;
    }
    int i = u[1][1] > u[0][0] ? 1 : 0;
    if (u[2][2] > u[i][i])
        i = 2;
    const int j = (i + 1) % 3, k = (i + 2) % 3;
    const float s = 2.0f * sqrtf(1.0f + u[i][i] - u[j][j] - u[k][k]);
    quat[i] = 0.25f * s;
    quat[j] = (u[i][j] + u[j][i]) / s;
    quat[k] = (u[i][k] + u[k][i]) / s;
    quat[3] = (u[j][k] - u[k][j]) / s;
    return true;
}

// From one to the other the shorter way round. False, and nothing written, when there's no turn between them
inline bool Mix(float result[3][3], const float from[3][3], const float to[3][3], float alpha)
{
    float a[4], b[4], fromLength[3], toLength[3];
    if (!Read(from, a, fromLength) || !Read(to, b, toLength) || (fromLength[0] < 0.0f) != (toLength[0] < 0.0f))
        return false;

    float cosine = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const float sign = cosine < 0.0f ? -1.0f : 1.0f;
    cosine *= sign;
    float shareA = 1.0f - alpha, shareB = alpha;
    if (cosine < 0.9995f)
    {
        const float angle = acosf(cosine);
        shareA = sinf(angle * shareA) / sinf(angle);
        shareB = sinf(angle * shareB) / sinf(angle);
    }
    float q[4], sqr = 0.0f;
    for (int i = 0; i < 4; i++)
    {
        q[i] = a[i] * shareA + b[i] * shareB * sign;
        sqr += q[i] * q[i];
    }
    const float scale = 1.0f / sqrtf(sqr);
    const float x = q[0] * scale, y = q[1] * scale, z = q[2] * scale, w = q[3] * scale;
    const float turn[3][3] = {
        {1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + z * w), 2.0f * (x * z - y * w)},
        {2.0f * (x * y - z * w), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + x * w)},
        {2.0f * (x * z + y * w), 2.0f * (y * z - x * w), 1.0f - 2.0f * (x * x + y * y)},
    };
    for (int i = 0; i < 3; i++)
    {
        const float length = fromLength[i] + (toLength[i] - fromLength[i]) * alpha;
        for (int k = 0; k < 3; k++)
            result[i][k] = turn[i][k] * length;
    }
    return true;
}
}  // namespace RotationBetween
