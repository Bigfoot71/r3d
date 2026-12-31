/* r3d_loader_utils.c -- Internal R3D helpers for the model formats
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_loader_utils.h"

#include <r3d_config.h>
#include <string.h>
#include <math.h>

#include "../../common/r3d_helper.h"

// ========================================
// MODULE FUNCTIONS
// ========================================

char* r3d_loader_resolve_path(const char* modelPath, const char* path, size_t pathLen)
{
    if (modelPath == NULL || pathLen == 0) return NULL;

    // 'path' may not be null-terminated
    char* relative = r3d_zalloc(pathLen + 1);
    memcpy(relative, path, pathLen);

    // Files made on Windows can contain backslashes
    for (char* c = relative; *c; c++)
    {
        if (*c == '\\') *c = '/';
    }

    if (r3d_is_absolute_path(relative)) return relative;

    size_t dirLen = 0;
    for (size_t i = 0; modelPath[i] != '\0'; i++)
    {
        if (modelPath[i] == '/' || modelPath[i] == '\\') dirLen = i + 1;
    }

    char* result = r3d_zalloc(dirLen + pathLen + 1);
    memcpy(result, modelPath, dirLen);
    memcpy(result + dirLen, relative, pathLen);
    r3d_free(relative);

    return result;
}

const char* r3d_loader_parse_number(const char* text, const char* end, double* value)
{
    static const double powers[] = {
        1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
        1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22
    };

    const char* c = text;
    bool negative = false;
    if (c < end && (*c == '-' || *c == '+')) negative = (*c++ == '-');

    // The mantissa is exact up to 19 digits, the next ones only change the exponent
    uint64_t mantissa = 0;
    int digits = 0, exponent = 0;
    bool hasDigits = false, isFraction = false;

    for (; c < end; c++)
    {
        if (*c == '.' && !isFraction)
        {
            isFraction = true;
            continue;
        }
        if (*c < '0' || *c > '9') break;

        hasDigits = true;
        if (digits < 19)
        {
            mantissa = mantissa * 10 + (uint64_t)(*c - '0');
            if (mantissa > 0) digits++;
            if (isFraction) exponent--;
        }
        else if (!isFraction) exponent++;
    }

    if (!hasDigits) return text;

    if (c < end && (*c == 'e' || *c == 'E'))
    {
        const char* e = c + 1;
        bool negativeExp = false;
        if (e < end && (*e == '-' || *e == '+')) negativeExp = (*e++ == '-');
        if (e < end && *e >= '0' && *e <= '9')
        {
            int written = 0;
            for (; e < end && *e >= '0' && *e <= '9'; e++)
            {
                if (written < 10000) written = written * 10 + (*e - '0');
            }
            exponent += negativeExp ? -written : written;
            c = e;
        }
    }

    double result = (double)mantissa;
    if (mantissa > 0)
    {
        for (; exponent > 0 && result < 1e300; exponent -= R3D_MIN(exponent, 22)) result *= powers[R3D_MIN(exponent, 22)];
        for (; exponent < 0 && result > 0.0; exponent += R3D_MIN(-exponent, 22)) result /= powers[R3D_MIN(-exponent, 22)];
    }

    *value = negative ? -result : result;

    return c;
}

double r3d_loader_atof(const char* text)
{
    double value = 0.0;
    r3d_loader_parse_number(text, text + strlen(text), &value);
    return value;
}

void r3d_loader_copy_name(char* dst, size_t dstSize, const char* name, const char* fallback, int index)
{
    if (name != NULL && name[0] != '\0') r3d_string_copy(dst, dstSize, name, strlen(name));
    else r3d_string_format(dst, dstSize, "%s_%d", fallback, index);
}

Color r3d_loader_color(float r, float g, float b, float a)
{
    return (Color) {
        (unsigned char)(R3D_SATURATE(r) * 255.0f + 0.5f),
        (unsigned char)(R3D_SATURATE(g) * 255.0f + 0.5f),
        (unsigned char)(R3D_SATURATE(b) * 255.0f + 0.5f),
        (unsigned char)(R3D_SATURATE(a) * 255.0f + 0.5f),
    };
}

static inline float linear_to_srgb(float value)
{
    value = R3D_SATURATE(value);
    return (value < 0.0031308f) ? 12.92f * value : 1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
}

Color r3d_loader_linear_color(float r, float g, float b, float a)
{
    return r3d_loader_color(linear_to_srgb(r), linear_to_srgb(g), linear_to_srgb(b), a);
}

void r3d_loader_set_weights(R3D_Vertex* vertex, const int* bones, const float* weights, int count)
{
    int slots[4] = {-1, -1, -1, -1};
    float total = 0.0f;

    for (int i = 0; i < count; i++)
    {
        if (!(weights[i] > 0.0f)) continue;

        // Insertion in descending order
        int current = i;
        for (int j = 0; j < 4; j++)
        {
            if (slots[j] < 0 || weights[current] > weights[slots[j]]) R3D_SWAP(int, slots[j], current);
            if (current < 0) break;
        }
    }

    for (int j = 0; j < 4 && slots[j] >= 0; j++) total += weights[slots[j]];
    if (total <= 0.0f) return;

    for (int j = 0; j < 4 && slots[j] >= 0; j++)
    {
        vertex->boneIndices[j] = (uint8_t)bones[slots[j]];
        vertex->boneWeights[j] = (uint8_t)(weights[slots[j]] / total * 255.0f + 0.5f);
    }
}
