/* r3d_image.c -- Common R3D Image Functions
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_image.h"

#include <r3d_config.h>
#include <r3d_bcdec.h>
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <string.h>
#include <math.h>
#include <glad.h>

#include "../common/r3d_helper.h"
#include "./r3d_gl.h"

// ========================================
// PIXEL FORMATS
// ========================================

typedef struct {
    R3D_PixelFormat format;
    int blockSize;              //< Size in bytes of a block, or of a pixel if not compressed
    int blockWidth;             //< Zero if not compressed
    int blockHeight;
    GLenum internalFormat;
    GLenum internalFormatSrgb;  //< Same as the linear one if there is no sRGB variant
    GLenum pixelFormat;         //< Zero if compressed
    GLenum pixelType;
    const char* extension;      //< Required extension, null if none
} pixel_format_t;

// From GL_EXT_texture_sRGB, missing in glad but always available with S3TC on desktop
#ifndef GL_COMPRESSED_SRGB_S3TC_DXT1_EXT
#   define GL_COMPRESSED_SRGB_S3TC_DXT1_EXT       0x8C4C
#   define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT 0x8C4D
#   define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT 0x8C4E
#   define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT 0x8C4F
#endif

#define EXT_S3TC "GL_EXT_texture_compression_s3tc"
#define EXT_BPTC "GL_ARB_texture_compression_bptc"
#define EXT_ETC2 "GL_ARB_ES3_compatibility"
#define EXT_ASTC "GL_KHR_texture_compression_astc_ldr"

static const pixel_format_t PIXEL_FORMATS[] =
{
    {R3D_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE,    1,  0, 0, GL_R8,      GL_R8,           GL_RED,  GL_UNSIGNED_BYTE,          NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA,   2,  0, 0, GL_RG8,     GL_RG8,          GL_RG,   GL_UNSIGNED_BYTE,          NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R5G6B5,       2,  0, 0, GL_RGB565,  GL_RGB565,       GL_RGB,  GL_UNSIGNED_SHORT_5_6_5,   NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8,       3,  0, 0, GL_RGB8,    GL_SRGB8,        GL_RGB,  GL_UNSIGNED_BYTE,          NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R5G5B5A1,     2,  0, 0, GL_RGB5_A1, GL_RGB5_A1,      GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R4G4B4A4,     2,  0, 0, GL_RGBA4,   GL_RGBA4,        GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,     4,  0, 0, GL_RGBA8,   GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE,          NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R32,          4,  0, 0, GL_R32F,    GL_R32F,         GL_RED,  GL_FLOAT,                  NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R32G32B32,    12, 0, 0, GL_RGB32F,  GL_RGB32F,       GL_RGB,  GL_FLOAT,                  NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 16, 0, 0, GL_RGBA32F, GL_RGBA32F,      GL_RGBA, GL_FLOAT,                  NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R16,          2,  0, 0, GL_R16F,    GL_R16F,         GL_RED,  GL_HALF_FLOAT,             NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R16G16B16,    6,  0, 0, GL_RGB16F,  GL_RGB16F,       GL_RGB,  GL_HALF_FLOAT,             NULL},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 8,  0, 0, GL_RGBA16F, GL_RGBA16F,      GL_RGBA, GL_HALF_FLOAT,             NULL},

    {R3D_PIXELFORMAT_COMPRESSED_DXT1_RGB,       8,  4, 4, GL_COMPRESSED_RGB_S3TC_DXT1_EXT,       GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,         0, 0, EXT_S3TC},
    {R3D_PIXELFORMAT_COMPRESSED_DXT1_RGBA,      8,  4, 4, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,      GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,   0, 0, EXT_S3TC},
    {R3D_PIXELFORMAT_COMPRESSED_DXT3_RGBA,      16, 4, 4, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,      GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,   0, 0, EXT_S3TC},
    {R3D_PIXELFORMAT_COMPRESSED_DXT5_RGBA,      16, 4, 4, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,      GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,   0, 0, EXT_S3TC},
    {R3D_PIXELFORMAT_COMPRESSED_ETC1_RGB,       8,  4, 4, GL_COMPRESSED_RGB8_ETC2,               GL_COMPRESSED_SRGB8_ETC2,                 0, 0, EXT_ETC2}, // ETC2 can read ETC1
    {R3D_PIXELFORMAT_COMPRESSED_ETC2_RGB,       8,  4, 4, GL_COMPRESSED_RGB8_ETC2,               GL_COMPRESSED_SRGB8_ETC2,                 0, 0, EXT_ETC2},
    {R3D_PIXELFORMAT_COMPRESSED_ETC2_EAC_RGBA,  16, 4, 4, GL_COMPRESSED_RGBA8_ETC2_EAC,          GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,      0, 0, EXT_ETC2},
    {R3D_PIXELFORMAT_COMPRESSED_ASTC_4x4_RGBA,  16, 4, 4, GL_COMPRESSED_RGBA_ASTC_4x4_KHR,       GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR,  0, 0, EXT_ASTC},
    {R3D_PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA,  16, 8, 8, GL_COMPRESSED_RGBA_ASTC_8x8_KHR,       GL_COMPRESSED_SRGB8_ALPHA8_ASTC_8x8_KHR,  0, 0, EXT_ASTC},
    {R3D_PIXELFORMAT_COMPRESSED_BC4_R,          8,  4, 4, GL_COMPRESSED_RED_RGTC1,               GL_COMPRESSED_RED_RGTC1,                  0, 0, NULL},
    {R3D_PIXELFORMAT_COMPRESSED_BC5_RG,         16, 4, 4, GL_COMPRESSED_RG_RGTC2,                GL_COMPRESSED_RG_RGTC2,                   0, 0, NULL},
    {R3D_PIXELFORMAT_COMPRESSED_BC6H_RGB,       16, 4, 4, GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT, GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT,    0, 0, EXT_BPTC},
    {R3D_PIXELFORMAT_COMPRESSED_BC7_RGBA,       16, 4, 4, GL_COMPRESSED_RGBA_BPTC_UNORM,         GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM,      0, 0, EXT_BPTC},
};

// ========================================
// FILE FORMATS
// ========================================

#define MAX_IMAGE_SIZE 65536

#define FOUR_CC(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

/* Identifiers of a format in the files, zero if none. The sRGB variants only differ by their identifier */
typedef struct {
    R3D_PixelFormat format;
    uint32_t dxgi, dxgiSrgb;    //< DXGI_FORMAT, used by DDS
    uint32_t vk, vkSrgb;        //< VkFormat, used by KTX2
    uint32_t fourCC[2];         //< Used by the DDS without DXGI_FORMAT
} file_format_t;

static const file_format_t FILE_FORMATS[] =
{
    {R3D_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE,     61, 0,    9, 0,     {0}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8,        0, 0,     23, 29,   {0}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,      28, 29,   37, 43,   {0}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R32,           41, 0,    100, 0,   {114}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R32G32B32,     6, 0,     106, 0,   {0}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32,  2, 0,     109, 0,   {116}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R16,           54, 0,    76, 0,    {111}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R16G16B16,     0, 0,     90, 0,    {0}},
    {R3D_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16,  10, 0,    97, 0,    {113}},
    {R3D_PIXELFORMAT_COMPRESSED_DXT1_RGB,        0, 0,     131, 132, {0}},
    {R3D_PIXELFORMAT_COMPRESSED_DXT1_RGBA,       71, 72,   133, 134, {FOUR_CC('D', 'X', 'T', '1')}},
    {R3D_PIXELFORMAT_COMPRESSED_DXT3_RGBA,       74, 75,   135, 136, {FOUR_CC('D', 'X', 'T', '3'), FOUR_CC('D', 'X', 'T', '2')}},
    {R3D_PIXELFORMAT_COMPRESSED_DXT5_RGBA,       77, 78,   137, 138, {FOUR_CC('D', 'X', 'T', '5'), FOUR_CC('D', 'X', 'T', '4')}},
    {R3D_PIXELFORMAT_COMPRESSED_BC4_R,           80, 0,    139, 0,   {FOUR_CC('B', 'C', '4', 'U'), FOUR_CC('A', 'T', 'I', '1')}},
    {R3D_PIXELFORMAT_COMPRESSED_BC5_RG,          83, 0,    141, 0,   {FOUR_CC('B', 'C', '5', 'U'), FOUR_CC('A', 'T', 'I', '2')}},
    {R3D_PIXELFORMAT_COMPRESSED_BC6H_RGB,        95, 0,    143, 0,   {0}},
    {R3D_PIXELFORMAT_COMPRESSED_BC7_RGBA,        98, 99,   145, 146, {0}},
    {R3D_PIXELFORMAT_COMPRESSED_ETC2_RGB,        0, 0,     147, 148, {0}},
    {R3D_PIXELFORMAT_COMPRESSED_ETC2_EAC_RGBA,   0, 0,     151, 152, {0}},
    {R3D_PIXELFORMAT_COMPRESSED_ASTC_4x4_RGBA,   0, 0,     157, 158, {0}},
    {R3D_PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA,   0, 0,     171, 172, {0}},
};

#define DDS_HEADER_SIZE         128     //< With the magic number
#define DDS_HEADER_SIZE_DX10    148

#define DDS_PIXEL_ALPHA         0x1
#define DDS_PIXEL_FOUR_CC       0x4
#define DDS_CAPS2_CUBEMAP       0x200
#define DDS_CAPS2_VOLUME        0x200000
#define DDS_DIMENSION_2D        3
#define DDS_MISC_CUBEMAP        0x4
#define DDS_ALPHA_MASK          0x7
#define DDS_ALPHA_OPAQUE        3

#define KTX2_HEADER_SIZE    80
#define KTX2_LEVEL_SIZE     24

// ========================================
// INTERNAL DECLARATIONS
// ========================================

static void image_blit_copy(
    Image* dst, const Image* src,
    int clipX0, int clipY0, int outW, int outH,
    int srcX, int srcY,
    int bpp, int dstStride, int srcStride);

static void image_blit_convert(
    Image* dst, const Image* src,
    int clipX0, int clipY0, int outW, int outH,
    int srcX, int srcY,
    int bppDst, int bppSrc, int dstStride, int srcStride);

static void image_blit_linear(
    Image* dst, const Image* src,
    r3d_rect_t dstRect, r3d_rect_t srcRect,
    int clipX0, int clipY0, int outW, int outH,
    int bppDst, int bppSrc, int dstStride, int srcStride);

static int format_from_dxgi(uint32_t dxgi);
static int format_from_vk(uint32_t vk);
static int format_from_four_cc(uint32_t fourCC);
static uint32_t read_u32(const uint8_t* data);
static uint64_t read_u64(const uint8_t* data);
static bool check_size(uint32_t width, uint32_t height);
static int get_mipmap_count(uint32_t count, int width, int height);
static bool is_dds(const uint8_t* data, int dataSize);
static bool is_dds_with_masks(const uint8_t* data);
static Image load_dds(const uint8_t* data, int dataSize);
static bool is_ktx2(const uint8_t* data, int dataSize);
static Image load_ktx2(const uint8_t* data, int dataSize);

static const pixel_format_t* get_pixel_format(int format);
static bool is_format_supported(const pixel_format_t* info);
static size_t get_level_size(const pixel_format_t* info, int width, int height);
static void set_texture_swizzle(int format);
static GLenum get_wrap_mode(TextureWrap wrap);
static GLenum get_min_filter(R3D_TextureFilter filter, R3D_MipmapMode mipmapMode);

// ========================================
// IMAGE FUNCTIONS
// ========================================

Image r3d_image_load(const char* fileName)
{
    int dataSize = 0;
    unsigned char* fileData = LoadFileData(fileName, &dataSize);
    if (fileData == NULL) return (Image) {0};

    Image image = r3d_image_load_from_memory(GetFileExtension(fileName), fileData, dataSize);
    UnloadFileData(fileData);

    return image;
}

Image r3d_image_load_from_memory(const char* fileType, const unsigned char* fileData, int dataSize)
{
    if (fileData != NULL)
    {
        if (is_ktx2(fileData, dataSize)) return load_ktx2(fileData, dataSize);
        if (is_dds(fileData, dataSize) && !is_dds_with_masks(fileData)) return load_dds(fileData, dataSize);
    }

    return LoadImageFromMemory(fileType, fileData, dataSize);
}

void r3d_image_blit(Image* dst, const Image* src, r3d_rect_t dstRect, r3d_rect_t srcRect)
{
    if (!dst || !dst->data || dst->width <= 0 || dst->height <= 0) return;
    if (!src || !src->data || src->width <= 0 || src->height <= 0) return;
    if (dstRect.w <= 0 || dstRect.h <= 0) return;

    if (srcRect.x < 0) { srcRect.w += srcRect.x; srcRect.x = 0; }
    if (srcRect.y < 0) { srcRect.h += srcRect.y; srcRect.y = 0; }
    if (srcRect.x + srcRect.w > src->width)  srcRect.w = src->width  - srcRect.x;
    if (srcRect.y + srcRect.h > src->height) srcRect.h = src->height - srcRect.y;
    if (srcRect.w <= 0 || srcRect.h <= 0) return;

    int bppSrc = GetPixelDataSize(1, 1, src->format);
    int bppDst = GetPixelDataSize(1, 1, dst->format);

    int dstX0 = dstRect.x, dstY0 = dstRect.y;
    int dstX1 = dstRect.x + dstRect.w, dstY1 = dstRect.y + dstRect.h;

    int clipX0 = (dstX0 < 0) ? 0 : dstX0;
    int clipY0 = (dstY0 < 0) ? 0 : dstY0;
    int clipX1 = (dstX1 > dst->width)  ? dst->width  : dstX1;
    int clipY1 = (dstY1 > dst->height) ? dst->height : dstY1;

    if (clipX1 <= clipX0 || clipY1 <= clipY0) return;

    int outW = clipX1 - clipX0;
    int outH = clipY1 - clipY0;

    int dstStride = dst->width * bppDst;
    int srcStride = src->width * bppSrc;

    bool sameSize   = (dstRect.w == srcRect.w) && (dstRect.h == srcRect.h);
    bool sameFormat = (dst->format == src->format);

    if (sameSize)
    {
        int srcX = srcRect.x + (clipX0 - dstX0);
        int srcY = srcRect.y + (clipY0 - dstY0);

        if (sameFormat)
        {
            image_blit_copy(
                dst, src, clipX0, clipY0, outW, outH,
                srcX, srcY, bppDst, dstStride, srcStride);
        }
        else
        {
            image_blit_convert(
                dst, src, clipX0, clipY0, outW, outH,
                srcX, srcY, bppDst, bppSrc, dstStride, srcStride);
        }
    }
    else
    {
        image_blit_linear(
            dst, src, dstRect, srcRect,
            clipX0, clipY0, outW, outH,
            bppDst, bppSrc, dstStride, srcStride);
    }
}

Image r3d_image_compose_rgb(const Image* sources[3], Color defaultColor)
{
    Image image = {0};

    /* --- Determine dimensions and allocate --- */

    int w = 0, h = 0;
    for (int i = 0; i < 3; i++)
    {
        if (sources[i])
        {
            w = (w < sources[i]->width) ? sources[i]->width : w;
            h = (h < sources[i]->height) ? sources[i]->height : h;
        }
    }

    if (w == 0 || h == 0)
    {
        return image;
    }

    uint8_t* pixels = r3d_zalloc(3 * w * h);

    /* --- Calculate scales --- */

    int scaleX[3] = {0};
    int scaleY[3] = {0};
    for (int i = 0; i < 3; i++)
    {
        if (sources[i] && sources[i]->width > 0 && sources[i]->height > 0)
        {
            scaleX[i] = (sources[i]->width << 16) / w;
            scaleY[i] = (sources[i]->height << 16) / h;
        }
    }

    /* --- Calculate bytes per pixels --- */

    int bpp[3] = {
        sources[0] ? GetPixelDataSize(1, 1, sources[0]->format) : 0,
        sources[1] ? GetPixelDataSize(1, 1, sources[1]->format) : 0,
        sources[2] ? GetPixelDataSize(1, 1, sources[2]->format) : 0,
    };

    /* --- Generate optimized loop based on source combination --- */

    int mask = (sources[0] ? 1 : 0) | (sources[1] ? 2 : 0) | (sources[2] ? 4 : 0);

    #define SAMPLE_TEMPLATE(R_CODE, G_CODE, B_CODE) \
        for (int y = 0; y < h; y++) { \
            for (int x = 0; x < w; x++) { \
                Color color = defaultColor; \
                R_CODE; G_CODE; B_CODE; \
                int offset = 3 * (y * w + x); \
                pixels[offset + 0] = color.r; \
                pixels[offset + 1] = color.g; \
                pixels[offset + 2] = color.b; \
            } \
        }

    #define SAMPLE_R do { \
        int srcX = (x * scaleX[0]) >> 16; \
        int srcY = (y * scaleY[0]) >> 16; \
        if (srcX >= sources[0]->width) srcX = sources[0]->width - 1; \
        if (srcY >= sources[0]->height) srcY = sources[0]->height - 1; \
        Color src = GetPixelColor(((uint8_t*)sources[0]->data) + bpp[0] * (srcY * sources[0]->width + srcX), sources[0]->format); \
        color.r = src.r; \
    } while(0)

    #define SAMPLE_G do { \
        int srcX = (x * scaleX[1]) >> 16; \
        int srcY = (y * scaleY[1]) >> 16; \
        if (srcX >= sources[1]->width) srcX = sources[1]->width - 1; \
        if (srcY >= sources[1]->height) srcY = sources[1]->height - 1; \
        Color src = GetPixelColor(((uint8_t*)sources[1]->data) + bpp[1] * (srcY * sources[1]->width + srcX), sources[1]->format); \
        color.g = src.g; \
    } while(0)

    #define SAMPLE_B do { \
        int srcX = (x * scaleX[2]) >> 16; \
        int srcY = (y * scaleY[2]) >> 16; \
        if (srcX >= sources[2]->width) srcX = sources[2]->width - 1; \
        if (srcY >= sources[2]->height) srcY = sources[2]->height - 1; \
        Color src = GetPixelColor(((uint8_t*)sources[2]->data) + bpp[2] * (srcY * sources[2]->width + srcX), sources[2]->format); \
        color.b = src.b; \
    } while(0)

    #define NOOP do {} while(0)

    switch (mask) {
        case 0: break; // No sources
        case 1: SAMPLE_TEMPLATE(SAMPLE_R, NOOP, NOOP); break;
        case 2: SAMPLE_TEMPLATE(NOOP, SAMPLE_G, NOOP); break;
        case 3: SAMPLE_TEMPLATE(SAMPLE_R, SAMPLE_G, NOOP); break;
        case 4: SAMPLE_TEMPLATE(NOOP, NOOP, SAMPLE_B); break;
        case 5: SAMPLE_TEMPLATE(SAMPLE_R, NOOP, SAMPLE_B); break;
        case 6: SAMPLE_TEMPLATE(NOOP, SAMPLE_G, SAMPLE_B); break;
        case 7: SAMPLE_TEMPLATE(SAMPLE_R, SAMPLE_G, SAMPLE_B); break;
    }

    #undef SAMPLE_TEMPLATE
    #undef SAMPLE_R
    #undef SAMPLE_G  
    #undef SAMPLE_B
    #undef NOOP

    image.data    = pixels;
    image.width   = w;
    image.height  = h;
    image.format  = R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8;
    image.mipmaps = 1;

    return image;
}

size_t r3d_image_get_size(int width, int height, int mipmaps, int format)
{
    const pixel_format_t* info = get_pixel_format(format);
    if (info == NULL) return 0;

    size_t size = 0;
    for (int i = 0; i < mipmaps; i++)
    {
        size += get_level_size(info, R3D_MAX(width >> i, 1), R3D_MAX(height >> i, 1));
    }

    return size;
}

bool r3d_image_is_compressed(int format)
{
    const pixel_format_t* info = get_pixel_format(format);
    return info != NULL && info->blockWidth > 0;
}

Image r3d_image_decompress(const Image* image)
{
    if (image->data == NULL) return (Image) {0};

    Image result = {
        .width = image->width,
        .height = image->height,
        .mipmaps = 1
    };

    switch (image->format)
    {
    case R3D_PIXELFORMAT_COMPRESSED_DXT1_RGB:
    case R3D_PIXELFORMAT_COMPRESSED_DXT1_RGBA:
    case R3D_PIXELFORMAT_COMPRESSED_DXT3_RGBA:
    case R3D_PIXELFORMAT_COMPRESSED_DXT5_RGBA:
    case R3D_PIXELFORMAT_COMPRESSED_BC7_RGBA: result.format = R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8; break;
    case R3D_PIXELFORMAT_COMPRESSED_BC4_R:    result.format = R3D_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE; break;
    case R3D_PIXELFORMAT_COMPRESSED_BC5_RG:   result.format = R3D_PIXELFORMAT_UNCOMPRESSED_R8G8B8; break;
    case R3D_PIXELFORMAT_COMPRESSED_BC6H_RGB: result.format = R3D_PIXELFORMAT_UNCOMPRESSED_R16G16B16; break;
    default: return (Image) {0};
    }

    size_t size = r3d_image_get_size(result.width, result.height, 1, result.format);
    if (size > UINT_MAX) return (Image) {0};
    result.data = r3d_zalloc(size);

    const uint8_t* src = image->data;
    int blockSize = get_pixel_format(image->format)->blockSize;
    int pixelSize = get_pixel_format(result.format)->blockSize;

    for (int y = 0; y < result.height; y += 4)
    {
        for (int x = 0; x < result.width; x += 4, src += blockSize)
        {
            union { uint8_t u8[64]; uint16_t u16[48]; } block;  //< 4x4 pixels
            int pitch = 4 * pixelSize;

            switch (image->format)
            {
            case R3D_PIXELFORMAT_COMPRESSED_DXT1_RGB:
            case R3D_PIXELFORMAT_COMPRESSED_DXT1_RGBA: bcdec_bc1(src, block.u8, pitch); break;
            case R3D_PIXELFORMAT_COMPRESSED_DXT3_RGBA: bcdec_bc2(src, block.u8, pitch); break;
            case R3D_PIXELFORMAT_COMPRESSED_DXT5_RGBA: bcdec_bc3(src, block.u8, pitch); break;
            case R3D_PIXELFORMAT_COMPRESSED_BC7_RGBA:  bcdec_bc7(src, block.u8, pitch); break;
            case R3D_PIXELFORMAT_COMPRESSED_BC4_R:     bcdec_bc4(src, block.u8, pitch); break;
            case R3D_PIXELFORMAT_COMPRESSED_BC6H_RGB:  bcdec_bc6h_half(src, block.u16, 4 * 3, 0); break;
            case R3D_PIXELFORMAT_COMPRESSED_BC5_RG:
                {
                    uint8_t rg[32];
                    bcdec_bc5(src, rg, 4 * 2);
                    for (int i = 0; i < 16; i++)
                    {
                        block.u8[3 * i + 0] = rg[2 * i + 0];
                        block.u8[3 * i + 1] = rg[2 * i + 1];
                        block.u8[3 * i + 2] = 0;
                    }
                }
                break;
            default: break;
            }

            // The blocks can exceed the image
            int w = R3D_MIN(4, result.width - x);
            int h = R3D_MIN(4, result.height - y);
            for (int row = 0; row < h; row++)
            {
                uint8_t* dst = (uint8_t*)result.data + ((size_t)(y + row) * result.width + x) * pixelSize;
                memcpy(dst, block.u8 + row * pitch, (size_t)w * pixelSize);
            }
        }
    }

    // Transparent pixels are black in the variant without alpha
    if (image->format == R3D_PIXELFORMAT_COMPRESSED_DXT1_RGB)
    {
        uint8_t* pixels = result.data;
        for (size_t i = 3; i < size; i += 4) pixels[i] = 255;
    }

    return result;
}

Texture2D r3d_image_upload(const Image* image, const R3D_TextureSampler* sampler, bool isColor)
{
    Texture2D texture = {0};

    const pixel_format_t* info = get_pixel_format(image->format);
    if (info == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "Image format not supported (%i)", image->format);
        return texture;
    }

    if (!is_format_supported(info))
    {
        Image decompressed = r3d_image_decompress(image);
        if (decompressed.data == NULL)
        {
            R3D_TRACELOG(LOG_WARNING, "Compressed format not supported by the GPU (%i)", image->format);
            return texture;
        }

        R3D_TRACELOG(LOG_DEBUG, "Compressed format not supported by the GPU, image decompressed (%i)", image->format);
        texture = r3d_image_upload(&decompressed, sampler, isColor);
        UnloadImage(decompressed);
        return texture;
    }

    glGenTextures(1, &texture.id);
    texture.width = image->width;
    texture.height = image->height;
    texture.mipmaps = image->mipmaps;
    texture.format = image->format;

    glBindTexture(GL_TEXTURE_2D, texture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    set_texture_swizzle(image->format);

    GLenum internalFormat = isColor ? info->internalFormatSrgb : info->internalFormat;
    const uint8_t* data = image->data;

    for (int i = 0; i < image->mipmaps; i++)
    {
        int width = R3D_MAX(image->width >> i, 1);
        int height = R3D_MAX(image->height >> i, 1);
        size_t size = get_level_size(info, width, height);

        if (info->blockWidth > 0)
        {
            glCompressedTexImage2D(GL_TEXTURE_2D, i, internalFormat, width, height, 0, (GLsizei)size, data);
        }
        else
        {
            glTexImage2D(GL_TEXTURE_2D, i, internalFormat, width, height, 0, info->pixelFormat, info->pixelType, data);
        }

        if (data) data += size;
    }

    // The smallest mipmaps can be missing
    if (image->mipmaps > 1)
    {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, image->mipmaps - 1);
    }

    r3d_image_set_sampler(&texture, sampler);

    return texture;
}

void r3d_image_set_sampler(Texture2D* texture, const R3D_TextureSampler* sampler)
{
    glBindTexture(GL_TEXTURE_2D, texture->id);

    R3D_MipmapMode mipmapMode = sampler->mipmapMode;

    if (texture->mipmaps == 1 && mipmapMode != R3D_MIPMAP_NONE)
    {
        if (r3d_image_is_compressed(texture->format))
        {
            mipmapMode = R3D_MIPMAP_NONE;
        }
        else
        {
            glGenerateMipmap(GL_TEXTURE_2D);
            texture->mipmaps = r3d_get_mip_levels_2d(texture->width, texture->height);
        }
    }

    bool linear = (sampler->magFilter == R3D_TEXTURE_FILTER_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, get_wrap_mode(sampler->wrapU));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, get_wrap_mode(sampler->wrapV));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, get_min_filter(sampler->minFilter, mipmapMode));

    float maxAnisotropy = 1.0f;
    if (r3d_gl_has_anisotropy(&maxAnisotropy))
    {
        // With some drivers, the anisotropy would replace the nearest filter
        float anisotropy = (sampler->minFilter == R3D_TEXTURE_FILTER_NEAREST) ? 1.0f : sampler->anisotropy;
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, R3D_CLAMP(anisotropy, 1.0f, maxAnisotropy));
    }

    glBindTexture(GL_TEXTURE_2D, 0);
}

void r3d_image_set_white_channel(Texture2D* texture, int channel)
{
    static const GLenum swizzles[4] = {
        GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G, GL_TEXTURE_SWIZZLE_B, GL_TEXTURE_SWIZZLE_A
    };

    glBindTexture(GL_TEXTURE_2D, texture->id);
    glTexParameteri(GL_TEXTURE_2D, swizzles[channel], GL_ONE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// ========================================
// INTERNAL FUNCTIONS
// ========================================

void image_blit_copy(
    Image* dst, const Image* src,
    int clipX0, int clipY0, int outW, int outH,
    int srcX, int srcY,
    int bpp, int dstStride, int srcStride)
{
    uint8_t* dstData = dst->data;
    uint8_t* srcData = src->data;

    size_t rowBytes = (size_t)outW * bpp;

    for (int y = 0; y < outH; y++)
    {
        uint8_t* srow = srcData + (size_t)(srcY + y) * srcStride + (size_t)srcX * bpp;
        uint8_t* drow = dstData + (size_t)(clipY0 + y) * dstStride + (size_t)clipX0 * bpp;
        memcpy(drow, srow, rowBytes);
    }
}

void image_blit_convert(
    Image* dst, const Image* src,
    int clipX0, int clipY0, int outW, int outH,
    int srcX, int srcY,
    int bppDst, int bppSrc, int dstStride, int srcStride)
{
    uint8_t* dstData = dst->data;
    uint8_t* srcData = src->data;

    for (int y = 0; y < outH; y++)
    {
        uint8_t* srow = srcData + (size_t)(srcY + y) * srcStride + (size_t)srcX * bppSrc;
        uint8_t* drow = dstData + (size_t)(clipY0 + y) * dstStride + (size_t)clipX0 * bppDst;

        for (int x = 0; x < outW; x++)
        {
            uint8_t* sp = srow + (size_t)x * bppSrc;
            uint8_t* dp = drow + (size_t)x * bppDst;
            SetPixelColor(dp, GetPixelColor(sp, src->format), dst->format);
        }
    }
}

void image_blit_linear(
    Image* dst, const Image* src,
    r3d_rect_t dstRect, r3d_rect_t srcRect,
    int clipX0, int clipY0, int outW, int outH,
    int bppDst, int bppSrc, int dstStride, int srcStride)
{
    uint8_t* dstData = dst->data;
    uint8_t* srcData = src->data;

    float scaleX = (float)srcRect.w / (float)dstRect.w;
    float scaleY = (float)srcRect.h / (float)dstRect.h;

    int srcXMax = srcRect.x + srcRect.w - 1;
    int srcYMax = srcRect.y + srcRect.h - 1;

    float sYAcc = srcRect.y + ((clipY0 - dstRect.y) + 0.5f) * scaleY - 0.5f;

    for (int y = 0; y < outH; y++, sYAcc += scaleY)
    {
        float sy = (sYAcc < srcRect.y) ? (float)srcRect.y : sYAcc;
        int sY0 = (int)sy;
        int sY1 = (sY0 + 1 > srcYMax) ? srcYMax : sY0 + 1;
        if (sY0 > srcYMax) sY0 = srcYMax;
        float fy = sy - (float)sY0;

        uint8_t* srow0 = srcData + (size_t)sY0 * srcStride;
        uint8_t* srow1 = srcData + (size_t)sY1 * srcStride;
        uint8_t* drow  = dstData + (size_t)(clipY0 + y) * dstStride;

        float sXAcc = srcRect.x + ((clipX0 - dstRect.x) + 0.5f) * scaleX - 0.5f;

        for (int x = 0; x < outW; x++, sXAcc += scaleX)
        {
            float sx = (sXAcc < srcRect.x) ? (float)srcRect.x : sXAcc;
            int sX0 = (int)sx;
            int sX1 = (sX0 + 1 > srcXMax) ? srcXMax : sX0 + 1;
            if (sX0 > srcXMax) sX0 = srcXMax;
            float fx = sx - (float)sX0;

            Color c00 = GetPixelColor(srow0 + (size_t)sX0 * bppSrc, src->format);
            Color c10 = GetPixelColor(srow0 + (size_t)sX1 * bppSrc, src->format);
            Color c01 = GetPixelColor(srow1 + (size_t)sX0 * bppSrc, src->format);
            Color c11 = GetPixelColor(srow1 + (size_t)sX1 * bppSrc, src->format);

            float w00 = (1.0f - fx) * (1.0f - fy);
            float w10 = fx * (1.0f - fy);
            float w01 = (1.0f - fx) * fy;
            float w11 = fx * fy;

            Color c = {
                (uint8_t)(c00.r*w00 + c10.r*w10 + c01.r*w01 + c11.r*w11),
                (uint8_t)(c00.g*w00 + c10.g*w10 + c01.g*w01 + c11.g*w11),
                (uint8_t)(c00.b*w00 + c10.b*w10 + c01.b*w01 + c11.b*w11),
                (uint8_t)(c00.a*w00 + c10.a*w10 + c01.a*w01 + c11.a*w11)
            };

            uint8_t* dp = drow + (size_t)(clipX0 + x) * bppDst;
            SetPixelColor(dp, c, dst->format);
        }
    }
}

int format_from_dxgi(uint32_t dxgi)
{
    for (int i = 0; i < (int)R3D_ARRAY_SIZE(FILE_FORMATS) && dxgi != 0; i++)
    {
        // The variant without type always comes just before, some tools use it
        const file_format_t* info = &FILE_FORMATS[i];
        if (info->dxgi == 0) continue;
        if (dxgi == info->dxgi || dxgi == info->dxgi - 1 || dxgi == info->dxgiSrgb) return info->format;
    }
    return 0;
}

int format_from_vk(uint32_t vk)
{
    for (int i = 0; i < (int)R3D_ARRAY_SIZE(FILE_FORMATS) && vk != 0; i++)
    {
        if (FILE_FORMATS[i].vk == vk || FILE_FORMATS[i].vkSrgb == vk) return FILE_FORMATS[i].format;
    }
    return 0;
}

int format_from_four_cc(uint32_t fourCC)
{
    for (int i = 0; i < (int)R3D_ARRAY_SIZE(FILE_FORMATS) && fourCC != 0; i++)
    {
        if (FILE_FORMATS[i].fourCC[0] == fourCC || FILE_FORMATS[i].fourCC[1] == fourCC) return FILE_FORMATS[i].format;
    }
    return 0;
}

uint32_t read_u32(const uint8_t* data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

uint64_t read_u64(const uint8_t* data)
{
    return (uint64_t)read_u32(data) | ((uint64_t)read_u32(data + 4) << 32);
}

bool check_size(uint32_t width, uint32_t height)
{
    return width > 0 && height > 0 && width <= MAX_IMAGE_SIZE && height <= MAX_IMAGE_SIZE;
}

/* Number of mipmaps to read, zero being replaced by one and excess values being ignored */
int get_mipmap_count(uint32_t count, int width, int height)
{
    uint32_t max = (uint32_t)r3d_get_mip_levels_2d(width, height);
    return (int)R3D_CLAMP(count, 1, max);
}

bool is_dds(const uint8_t* data, int dataSize)
{
    return dataSize >= DDS_HEADER_SIZE && memcmp(data, "DDS ", 4) == 0;
}

/* The format is described by masks instead of an identifier, which raylib can read */
bool is_dds_with_masks(const uint8_t* data)
{
    return (read_u32(data + 80) & DDS_PIXEL_FOUR_CC) == 0;
}

Image load_dds(const uint8_t* data, int dataSize)
{
    Image image = {0};

    uint32_t height = read_u32(data + 12);
    uint32_t width = read_u32(data + 16);
    uint32_t mipmapCount = read_u32(data + 28);
    uint32_t pixelFlags = read_u32(data + 80);
    uint32_t fourCC = read_u32(data + 84);
    uint32_t caps2 = read_u32(data + 112);

    size_t offset = DDS_HEADER_SIZE;
    bool is2D = (caps2 & (DDS_CAPS2_CUBEMAP | DDS_CAPS2_VOLUME)) == 0;
    bool isOpaque = false;
    int format = 0;

    if (fourCC == FOUR_CC('D', 'X', '1', '0'))
    {
        if (dataSize < DDS_HEADER_SIZE_DX10)
        {
            R3D_TRACELOG(LOG_WARNING, "DDS: Incomplete file");
            return image;
        }

        offset = DDS_HEADER_SIZE_DX10;
        fourCC = read_u32(data + 128);
        format = format_from_dxgi(fourCC);
        isOpaque = (read_u32(data + 144) & DDS_ALPHA_MASK) == DDS_ALPHA_OPAQUE;

        is2D = is2D && read_u32(data + 132) == DDS_DIMENSION_2D;
        is2D = is2D && (read_u32(data + 136) & DDS_MISC_CUBEMAP) == 0;
        is2D = is2D && read_u32(data + 140) <= 1;
    }
    else
    {
        format = format_from_four_cc(fourCC);
        isOpaque = (pixelFlags & DDS_PIXEL_ALPHA) == 0;
    }

    if (!is2D)
    {
        R3D_TRACELOG(LOG_WARNING, "DDS: Only 2D textures are supported");
        return image;
    }
    if (format == 0)
    {
        R3D_TRACELOG(LOG_WARNING, "DDS: Format not supported (%u)", fourCC);
        return image;
    }
    if (!check_size(width, height))
    {
        R3D_TRACELOG(LOG_WARNING, "DDS: Invalid size (%ux%u)", width, height);
        return image;
    }

    if (format == R3D_PIXELFORMAT_COMPRESSED_DXT1_RGBA && isOpaque)
    {
        format = R3D_PIXELFORMAT_COMPRESSED_DXT1_RGB;
    }

    // Mipmaps are stored like those of raylib, the missing ones are ignored
    int mipmaps = get_mipmap_count(mipmapCount, width, height);
    size_t available = (size_t)dataSize - offset;
    while (mipmaps > 0 && r3d_image_get_size(width, height, mipmaps, format) > available) mipmaps--;

    if (mipmaps == 0)
    {
        R3D_TRACELOG(LOG_WARNING, "DDS: Incomplete file");
        return image;
    }

    size_t size = r3d_image_get_size(width, height, mipmaps, format);

    image.data = r3d_zalloc(size);
    image.width = (int)width;
    image.height = (int)height;
    image.mipmaps = mipmaps;
    image.format = format;
    memcpy(image.data, data + offset, size);

    return image;
}

bool is_ktx2(const uint8_t* data, int dataSize)
{
    return dataSize >= KTX2_HEADER_SIZE && memcmp(data, "\xABKTX 20\xBB\r\n\x1A\n", 12) == 0;
}

Image load_ktx2(const uint8_t* data, int dataSize)
{
    Image image = {0};

    uint32_t vkFormat = read_u32(data + 12);
    uint32_t width = read_u32(data + 20);
    uint32_t height = read_u32(data + 24);
    uint32_t depth = read_u32(data + 28);
    uint32_t layerCount = read_u32(data + 32);
    uint32_t faceCount = read_u32(data + 36);
    uint32_t levelCount = read_u32(data + 40);
    uint32_t supercompression = read_u32(data + 44);

    if (depth > 0 || layerCount > 1 || faceCount != 1)
    {
        R3D_TRACELOG(LOG_WARNING, "KTX2: Only 2D textures are supported");
        return image;
    }
    if (vkFormat == 0 || supercompression != 0)
    {
        R3D_TRACELOG(LOG_WARNING, "KTX2: Basis Universal and supercompressed textures are not supported");
        return image;
    }

    int format = format_from_vk(vkFormat);
    if (format == 0)
    {
        R3D_TRACELOG(LOG_WARNING, "KTX2: Format not supported (%u)", vkFormat);
        return image;
    }
    if (!check_size(width, height))
    {
        R3D_TRACELOG(LOG_WARNING, "KTX2: Invalid size (%ux%u)", width, height);
        return image;
    }

    // Levels can be stored in any order, the first ones are kept as long as they are valid
    const uint8_t* levels[32] = {0};
    int levelMax = get_mipmap_count(levelCount, width, height);
    int mipmaps = 0;

    while (mipmaps < levelMax && KTX2_HEADER_SIZE + (mipmaps + 1) * KTX2_LEVEL_SIZE <= dataSize)
    {
        const uint8_t* level = data + KTX2_HEADER_SIZE + mipmaps * KTX2_LEVEL_SIZE;
        uint64_t offset = read_u64(level);
        uint64_t length = read_u64(level + 8);

        size_t expected = r3d_image_get_size(R3D_MAX(width >> mipmaps, 1), R3D_MAX(height >> mipmaps, 1), 1, format);
        if (length != expected || offset > (uint64_t)dataSize || length > (uint64_t)dataSize - offset) break;

        levels[mipmaps++] = data + offset;
    }

    if (mipmaps == 0)
    {
        R3D_TRACELOG(LOG_WARNING, "KTX2: Incomplete file");
        return image;
    }

    image.data = r3d_zalloc(r3d_image_get_size(width, height, mipmaps, format));
    image.width = (int)width;
    image.height = (int)height;
    image.mipmaps = mipmaps;
    image.format = format;

    uint8_t* dst = image.data;
    for (int i = 0; i < mipmaps; i++)
    {
        size_t size = r3d_image_get_size(R3D_MAX(width >> i, 1), R3D_MAX(height >> i, 1), 1, format);
        memcpy(dst, levels[i], size);
        dst += size;
    }

    return image;
}

const pixel_format_t* get_pixel_format(int format)
{
    for (int i = 0; i < (int)R3D_ARRAY_SIZE(PIXEL_FORMATS); i++)
    {
        if ((int)PIXEL_FORMATS[i].format == format) return &PIXEL_FORMATS[i];
    }
    return NULL;
}

bool is_format_supported(const pixel_format_t* info)
{
    return info->extension == NULL || r3d_gl_has_extension(info->extension);
}

size_t get_level_size(const pixel_format_t* info, int width, int height)
{
    if (info->blockWidth == 0) return (size_t)width * height * info->blockSize;

    // The blocks can exceed the image
    size_t columns = (width + info->blockWidth - 1) / info->blockWidth;
    size_t rows = (height + info->blockHeight - 1) / info->blockHeight;
    return columns * rows * info->blockSize;
}

void set_texture_swizzle(int format)
{
    static const GLint grayscale[]  = {GL_RED, GL_RED, GL_RED, GL_ONE};
    static const GLint gray_alpha[] = {GL_RED, GL_RED, GL_RED, GL_GREEN};
    
    const GLint *mask = NULL;
    if (format == R3D_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE) mask = grayscale;
    else if (format == R3D_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA) mask = gray_alpha;
    else if (format == R3D_PIXELFORMAT_COMPRESSED_BC4_R) mask = grayscale;
    
    if (mask)
    {
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, mask);
    }
}

GLenum get_wrap_mode(TextureWrap wrap)
{
    switch (wrap)
    {
    case TEXTURE_WRAP_CLAMP:         return GL_CLAMP_TO_EDGE;
    case TEXTURE_WRAP_MIRROR_REPEAT: return GL_MIRRORED_REPEAT;
    case TEXTURE_WRAP_MIRROR_CLAMP:  return GL_MIRROR_CLAMP_TO_EDGE;
    case TEXTURE_WRAP_REPEAT:
    default: break;
    }
    return GL_REPEAT;
}

GLenum get_min_filter(R3D_TextureFilter filter, R3D_MipmapMode mipmapMode)
{
    bool linear = (filter == R3D_TEXTURE_FILTER_LINEAR);

    switch (mipmapMode)
    {
    case R3D_MIPMAP_NEAREST: return linear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
    case R3D_MIPMAP_LINEAR:  return linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
    case R3D_MIPMAP_NONE:
    default: break;
    }
    return linear ? GL_LINEAR : GL_NEAREST;
}
