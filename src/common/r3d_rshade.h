/* r3d_rshade.h -- Common Ray-Shade functions
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_RSHADE_H
#define R3D_RSHADE_H

#include <r3d_config.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <glad.h>

#include "./r3d_helper.h"

// ========================================
// CONSTANTS
// ========================================

#define R3D_RSHADE_MAX_VAR_TYPE_LENGTH 32
#define R3D_RSHADE_MAX_VAR_NAME_LENGTH 64

#define R3D_RSHADE_MAX_BLOCK_SIZE 16384     //< Minimum GL_MAX_UNIFORM_BLOCK_SIZE guaranteed by GL 3.3

// ========================================
// HELPER MACROS
// ========================================

// NOTE: All macros are undef at the end

#define IS_SPACE(c) isspace((unsigned char)(c))

// ========================================
// STRUCT TYPES
// ========================================

typedef struct {
    char qualifier[16];
    char type[R3D_RSHADE_MAX_VAR_TYPE_LENGTH];
    char name[R3D_RSHADE_MAX_VAR_NAME_LENGTH];
} r3d_rshade_varying_t;

typedef struct {
    char name[R3D_RSHADE_MAX_VAR_NAME_LENGTH];
    GLenum target;
    GLuint texture;
    struct R3D_ScreenBuffer* buffer;    //< Screen buffer read instead of 'texture', screen shaders only
} r3d_rshade_sampler_t;

typedef struct {
    const char* name;
    int size;       //< std140 size in bytes, matrix columns padded to vec4
    int cols;       //< 1 for scalars and vectors
    int rows;       //< Components per column
    bool isFloat;
} r3d_rshade_type_t;

typedef struct {
    const r3d_rshade_type_t* type;
    int name;       //< Offset of the name in the layout name pool
    int offset;     //< Byte offset in the block (std140)
    int count;      //< Array length, 0 if not an array
} r3d_rshade_uniform_t;

/* Uniform block layout, shared by a shader and its aliases */
typedef struct {
    r3d_rshade_uniform_t* entries;
    char* names;        //< NUL terminated names, one after the other
    int count;
    int namesSize;
    int size;           //< Block size in bytes
} r3d_rshade_uniform_layout_t;

/* Uniform values, one per shader instance */
typedef struct {
    uint8_t* data;      //< CPU copy of the block, 'layout.size' bytes
    GLuint bufferId;
    bool dirty;
} r3d_rshade_uniform_buffer_t;

typedef struct {
    const char* bodyStart;
    const char* bodyEnd;
} r3d_rshade_parsed_function_t;

typedef struct {
    char*  ptr;
    size_t remaining;
    bool   overflow;
} r3d_rshade_writer_t;

// ========================================
// INLINE FUNCTIONS
// ========================================

/* Returns the description of a GLSL uniform type, NULL if unsupported */
static inline const r3d_rshade_type_t* r3d_rshade_find_type(const char* name)
{
    static const r3d_rshade_type_t types[] = {
        {"bool",  4,  1, 1, false},
        {"int",   4,  1, 1, false},
        {"float", 4,  1, 1, true},
        {"ivec2", 8,  1, 2, false},
        {"ivec3", 12, 1, 3, false},
        {"ivec4", 16, 1, 4, false},
        {"vec2",  8,  1, 2, true},
        {"vec3",  12, 1, 3, true},
        {"vec4",  16, 1, 4, true},
        {"mat2",  32, 2, 2, true},
        {"mat3",  48, 3, 3, true},
        {"mat4",  64, 4, 4, true},
    };

    for (size_t i = 0; i < sizeof(types) / sizeof(*types); i++)
    {
        if (strcmp(types[i].name, name) == 0) return &types[i];
    }

    return NULL;
}

/* Returns the size in bytes of a type without padding, as given from C (36 for a mat3) */
static inline int r3d_rshade_get_packed_size(const r3d_rshade_type_t* type)
{
    return type->cols * type->rows * 4;
}

/* Writes a packed value into the block, spacing matrix columns by 16 bytes (std140) */
static inline void r3d_rshade_write_value(uint8_t* dst, const uint8_t* src, const r3d_rshade_type_t* type)
{
    int columnSize = type->rows * 4;
    for (int c = 0; c < type->cols; c++)
    {
        memcpy(dst + c * 16, src + c * columnSize, columnSize);
    }
}

/* Returns the distance in bytes between two elements of a uniform (std140 rounds array strides to 16) */
static inline int r3d_rshade_get_uniform_stride(const r3d_rshade_uniform_t* uniform)
{
    return uniform->count > 0 ? r3d_align_offset(uniform->type->size, 16) : uniform->type->size;
}

/* Returns the OpenGL texture target for a GLSL sampler type */
static inline GLenum r3d_rshade_get_sampler_target(const char* type)
{
    if (strcmp(type, "sampler1D") == 0)   return GL_TEXTURE_1D;
    if (strcmp(type, "sampler2D") == 0)   return GL_TEXTURE_2D;
    if (strcmp(type, "sampler3D") == 0)   return GL_TEXTURE_3D;
    if (strcmp(type, "samplerCube") == 0) return GL_TEXTURE_CUBE_MAP;

    return 0;
}

/* Returns the std140 alignment requirement for a given type size
 * Only supports 4-byte scalars (scalar_sz=4; max_align=scalar_sz << 2) */
static inline int r3d_rshade_get_std140_alignment(int size)
{
    size--;
    size |= size >> 1;
    size |= size >> 2;
    size |= size >> 4;
    size |= size >> 8;
    size |= size >> 16;
    size++;
    return size > 16 ? 16 : size;
}

/* Skip to next semicolon and advance past it */
static inline void r3d_rshade_skip_to_semicolon(const char** ptr)
{
    while (**ptr && **ptr != ';') (*ptr)++;
    if (**ptr == ';') (*ptr)++;
}

/* Skip to end of line */
static inline void r3d_rshade_skip_to_end_of_line(const char** ptr)
{
    while (**ptr && **ptr != '\n' && **ptr != '\r') (*ptr)++;
    if (**ptr == '\r') (*ptr)++;
    if (**ptr == '\n') (*ptr)++;
}

/* Skip to opening brace */
static inline void r3d_rshade_skip_to_brace(const char** ptr)
{
    while (**ptr && **ptr != '{') (*ptr)++;
}

/* Skip to the matching closing brace */
static inline void r3d_rshade_skip_to_matching_brace(const char** ptr)
{
    int depth = 0;
    while (**ptr)
    {
        if (**ptr == '{') depth++;
        else if (**ptr == '}')
        {
            if (--depth == 0)
            {
                (*ptr)++;
                return;
            }
        }
        (*ptr)++;
    }
}

/* Skip whitespace characters */
static inline void r3d_rshade_skip_whitespace(const char** ptr)
{
    while (**ptr && IS_SPACE(**ptr)) (*ptr)++;
}

/* Skip spaces and tabs, without leaving the current line */
static inline void r3d_rshade_skip_blank(const char** ptr)
{
    while (**ptr == ' ' || **ptr == '\t') (*ptr)++;
}

/* Skip whitespace and all comment types (single-line and multi-line) */
static inline void r3d_rshade_skip_whitespace_and_comments(const char** ptr)
{
    while (**ptr)
    {
        if (IS_SPACE(**ptr))
        {
            (*ptr)++;
            continue;
        }

        if (strncmp(*ptr, "//", 2) == 0)
        {
            r3d_rshade_skip_to_end_of_line(ptr);
            continue;
        }

        if (strncmp(*ptr, "/*", 2) == 0)
        {
            *ptr += 2;
            while (**ptr && strncmp(*ptr, "*/", 2) != 0) (*ptr)++;
            if (**ptr) *ptr += 2;
            continue;
        }

        break;
    }
}

/* Check if current position matches a keyword followed by whitespace */
static inline bool r3d_rshade_match_keyword(const char* ptr, const char* keyword, size_t len)
{
    return strncmp(ptr, keyword, len) == 0 && IS_SPACE(ptr[len]);
}

/* Check if current position is a varying keyword (varying, flat, smooth, noperspective) */
static inline bool r3d_rshade_match_varying_keyword(const char* ptr)
{
    return r3d_rshade_match_keyword(ptr, "varying", 7)        ||
           r3d_rshade_match_keyword(ptr, "flat", 4)           ||
           r3d_rshade_match_keyword(ptr, "smooth", 6)         ||
           r3d_rshade_match_keyword(ptr, "noperspective", 13);
}

/* Parse an identifier without copying it, returns its length (0 if none) */
static inline size_t r3d_rshade_parse_identifier_span(const char** ptr, const char** start)
{
    r3d_rshade_skip_whitespace(ptr);

    *start = *ptr;
    while (isalnum((unsigned char)**ptr) || **ptr == '_') (*ptr)++;

    return (size_t)(*ptr - *start);
}

/* Parse an identifier, truncated to fit 'output' */
static inline bool r3d_rshade_parse_identifier(const char** ptr, char* output, size_t maxLen)
{
    const char* start = NULL;
    size_t len = r3d_rshade_parse_identifier_span(ptr, &start);
    r3d_string_copy(output, maxLen, start, len);

    return len > 0;
}

/* Parse an optional '[N]' array suffix, N being an integer literal.
 * Returns the length, 0 without suffix, -1 if N is not a positive literal. */
static inline int r3d_rshade_parse_array_suffix(const char** ptr)
{
    const char* p = *ptr;
    while (IS_SPACE(*p)) p++;
    if (*p != '[') return 0;
    p++;

    char* end = NULL;
    long length = strtol(p, &end, 0);
    if (end == p) return -1;

    if (*end == 'u' || *end == 'U') end++;
    while (IS_SPACE(*end)) end++;
    if (*end != ']' || length <= 0 || length > R3D_RSHADE_MAX_BLOCK_SIZE) return -1;

    *ptr = end + 1;
    return (int)length;
}

/* Parse a GLSL declaration (type + name) and advance past semicolon */
static inline bool r3d_rshade_parse_declaration(const char** ptr, char* type, char* name)
{
    if (!r3d_rshade_parse_identifier(ptr, type, R3D_RSHADE_MAX_VAR_TYPE_LENGTH))
    {
        r3d_rshade_skip_to_semicolon(ptr);
        return false;
    }

    if (!r3d_rshade_parse_identifier(ptr, name, R3D_RSHADE_MAX_VAR_NAME_LENGTH))
    {
        r3d_rshade_skip_to_semicolon(ptr);
        return false;
    }

    r3d_rshade_skip_to_semicolon(ptr);
    return true;
}

/* Count comma-separated arguments at depth 1 inside a constructor.
 * ptr must point to the character just after the opening '('. */
static inline int r3d_rshade_count_constructor_args(const char* ptr)
{
    int depth = 1;
    int count = 0;
    bool hasContent = false;

    while (*ptr && depth > 0)
    {
        if (*ptr == '(')
        {
            depth++;
            hasContent = true;
        }
        else if (*ptr == ')')
        {
            if (depth == 1 && hasContent) count++;
            depth--;
        }
        else if (*ptr == ',' && depth == 1)
        {
            count++;
            hasContent = false;
        }
        else if (!IS_SPACE(*ptr))
        {
            hasContent = true;
        }
        ptr++;
    }

    return count;
}

/* Parse a single scalar token (float or int) from *ptr without advancing it. */
static inline void r3d_rshade_read_scalar(const char* ptr, bool isFloat, float* fOut, int32_t* iOut)
{
    if (isFloat)
    {
        float  v = 0.0f;
        sscanf(ptr, "%f", &v);
        *fOut = v;
    }
    else
    {
        int32_t v = 0;
        sscanf(ptr, "%d", &v);
        *iOut = v;
    }
}

/* Parse a GLSL literal value and write it to 'dst'.
 * Returns true if a default value was found and parsed. */
static inline bool r3d_rshade_parse_default_value(const char** ptr, const r3d_rshade_type_t* type, uint8_t* dst)
{
    r3d_rshade_skip_whitespace(ptr);
    if (**ptr != '=') return false;

    (*ptr)++;
    r3d_rshade_skip_whitespace(ptr);

    // Scalars
    if (strcmp(type->name, "float") == 0)
    {
        float v = 0.0f; sscanf(*ptr, "%f", &v);
        memcpy(dst, &v, 4);
        return true;
    }
    if (strcmp(type->name, "int") == 0)
    {
        int v = 0; sscanf(*ptr, "%d", &v);
        memcpy(dst, &v, 4);
        return true;
    }
    if (strcmp(type->name, "bool") == 0)
    {
        // Accept both true/false keywords and 1/0 literals
        int v = (strncmp(*ptr, "true", 4) == 0) ? 1
              : (strncmp(*ptr, "false", 5) == 0) ? 0
              : ((*ptr)[0] != '0');
        memcpy(dst, &v, 4);
        return true;
    }

    // Vectors and matrices
    // std140: each column occupies a 16-byte slot (vec4 stride),
    // so the byte offset of component [col][row] is: col * 16 + row * 4.
    // For vectors (cols=1) this degenerates to simple contiguous layout.

    int cols = type->cols;
    int rows = type->rows;
    bool isFloat = type->isFloat;

    // Advance past the constructor name to '('
    while (**ptr && **ptr != '(') (*ptr)++;
    if (**ptr != '(') return false;
    (*ptr)++;

    int argCount = r3d_rshade_count_constructor_args(*ptr);

    if (argCount == 1)
    {
        // Single-scalar constructor
        r3d_rshade_skip_whitespace(ptr);

        float   fScalar = 0.0f;
        int32_t iScalar = 0;
        r3d_rshade_read_scalar(*ptr, isFloat, &fScalar, &iScalar);

        for (int c = 0; c < cols; c++)
        {
            for (int r = 0; r < rows; r++)
            {
                int byteOffset = c * 16 + r * 4;

                /* For matrices, only the diagonal gets the scalar value.
                 * For vectors (cols == 1), every component gets it. */
                bool active = (cols == 1) || (r == c);

                if (isFloat)
                {
                    float v = active ? fScalar : 0.0f;
                    memcpy(dst + byteOffset, &v, 4);
                }
                else
                {
                    int32_t v = active ? iScalar : 0;
                    memcpy(dst + byteOffset, &v, 4);
                }
            }
        }

        // Skip to closing ')'
        while (**ptr && **ptr != ')') (*ptr)++;
        if (**ptr == ')') (*ptr)++;
    }
    else
    {
        // Full component list
        for (int c = 0; c < cols; c++)
        {
            for (int r = 0; r < rows; r++)
            {
                r3d_rshade_skip_whitespace(ptr);

                int byteOffset = c * 16 + r * 4;
                if (isFloat)
                {
                    float v = 0.0f; sscanf(*ptr, "%f", &v);
                    memcpy(dst + byteOffset, &v, 4);
                }
                else
                {
                    int32_t v = 0; sscanf(*ptr, "%d", &v);
                    memcpy(dst + byteOffset, &v, 4);
                }

                while (**ptr && **ptr != ',' && **ptr != ')') (*ptr)++;
                if (**ptr == ',') (*ptr)++;
            }
        }
    }

    return true;
}

/* Parse varying declaration with optional interpolation qualifier */
static inline bool r3d_rshade_parse_varying(const char** ptr, r3d_rshade_varying_t* varying)
{
    varying->qualifier[0] = '\0';

    // Check for interpolation qualifier before "varying"
    size_t qualLen = 0;
    if      (strncmp(*ptr, "flat", 4) == 0 && IS_SPACE((*ptr)[4]))            qualLen = 4;
    else if (strncmp(*ptr, "noperspective", 13) == 0 && IS_SPACE((*ptr)[13])) qualLen = 13;
    else if (strncmp(*ptr, "smooth", 6) == 0 && IS_SPACE((*ptr)[6]))          qualLen = 6;

    if (qualLen > 0)
    {
        memcpy(varying->qualifier, *ptr, qualLen);
        varying->qualifier[qualLen] = '\0';
        *ptr += qualLen;
        r3d_rshade_skip_whitespace(ptr);

        // Must be followed by "varying"
        if (!r3d_rshade_match_keyword(*ptr, "varying", 7))
        {
            r3d_rshade_skip_to_semicolon(ptr);
            return false;
        }
    }

    // Skip "varying" keyword
    *ptr += 7;

    return r3d_rshade_parse_declaration(ptr, varying->type, varying->name);
}

/* Parse a 'uniform' declaration and register it as a sampler or a block entry.
 * The pointer must be positioned just after the 'uniform' keyword.
 * Returns false, after logging why, if the declaration cannot be supported. */
static inline bool r3d_rshade_parse_uniform(const char** ptr,
    r3d_rshade_sampler_t* samplers, int* samplerCount, int maxSamplers,
    r3d_rshade_uniform_layout_t* layout, r3d_rshade_uniform_buffer_t* buffer)
{
    r3d_rshade_skip_whitespace(ptr);
    const char* decl = *ptr;
    int declLen = (int)strcspn(decl, ";");

    #define FAIL(...) do { \
        R3D_TRACELOG(LOG_ERROR, "Uniform '%.*s': " __VA_ARGS__); \
        r3d_rshade_skip_to_semicolon(ptr); \
        return false; \
    } while (0)

    // Type, precision qualifiers are skipped (no effect on desktop GL)
    char type[R3D_RSHADE_MAX_VAR_TYPE_LENGTH];
    while (r3d_rshade_parse_identifier(ptr, type, sizeof(type)) &&
          (strcmp(type, "lowp") == 0 || strcmp(type, "mediump") == 0 || strcmp(type, "highp") == 0));

    // Name, with the array size after the type or after the name
    const char* name = NULL;
    size_t nameLen = 0;
    int count = r3d_rshade_parse_array_suffix(ptr);
    if (count >= 0) nameLen = r3d_rshade_parse_identifier_span(ptr, &name);
    if (count == 0) count = r3d_rshade_parse_array_suffix(ptr);

    if (count < 0) FAIL("array size must be a positive integer literal", declLen, decl);
    if (type[0] == '\0' || nameLen == 0) FAIL("invalid declaration", declLen, decl);

    // Samplers are bound by texture unit, not stored in the block
    GLenum samplerTarget = r3d_rshade_get_sampler_target(type);
    if (samplerTarget != 0)
    {
        if (count > 0) FAIL("sampler arrays are not supported", declLen, decl);
        if (*samplerCount >= maxSamplers) FAIL("too many samplers (R3D_MAX_SHADER_SAMPLERS is %d)", declLen, decl, maxSamplers);
        if (nameLen >= R3D_RSHADE_MAX_VAR_NAME_LENGTH) FAIL("sampler name too long", declLen, decl);

        r3d_rshade_sampler_t* s = &samplers[(*samplerCount)++];
        r3d_string_copy(s->name, sizeof(s->name), name, nameLen);
        s->target = samplerTarget;
        s->texture = 0;
        s->buffer = NULL;

        r3d_rshade_skip_to_semicolon(ptr);
        return true;
    }

    const r3d_rshade_type_t* info = r3d_rshade_find_type(type);
    if (info == NULL) FAIL("unsupported type", declLen, decl);

    // std140: arrays start on 16 bytes, each element too
    int stride = (count > 0) ? r3d_align_offset(info->size, 16) : info->size;
    int align = (count > 0) ? 16 : r3d_rshade_get_std140_alignment(info->size);
    int offset = r3d_align_offset(layout->size, align);
    int end = offset + stride * (count > 0 ? count : 1);

    if (end > R3D_RSHADE_MAX_BLOCK_SIZE) {
        FAIL("the uniforms exceed %d bytes, the block size guaranteed by OpenGL (std140 pads array elements to 16 bytes)",
             declLen, decl, R3D_RSHADE_MAX_BLOCK_SIZE);
    }

    #undef FAIL

    // Grow the layout and the values to the exact size needed
    layout->entries = r3d_realloc(layout->entries, (layout->count + 1) * sizeof(*layout->entries));
    layout->names = r3d_realloc(layout->names, layout->namesSize + nameLen + 1);
    buffer->data = r3d_realloc(buffer->data, end);
    memset(buffer->data + layout->size, 0, end - layout->size);

    r3d_rshade_uniform_t* u = &layout->entries[layout->count++];
    u->type = info;
    u->name = layout->namesSize;
    u->offset = offset;
    u->count = count;

    memcpy(layout->names + layout->namesSize, name, nameLen);
    layout->names[layout->namesSize + nameLen] = '\0';
    layout->namesSize += (int)nameLen + 1;
    layout->size = end;

    // Uniforms start zeroed, a default value can be given to non-arrays
    r3d_rshade_skip_whitespace(ptr);
    if (**ptr == '=')
    {
        if (count > 0) R3D_TRACELOG(LOG_WARNING, "Uniform '%.*s': default values of arrays are not supported, ignored", declLen, decl);
        else r3d_rshade_parse_default_value(ptr, info, buffer->data + offset);
    }

    r3d_rshade_skip_to_semicolon(ptr);
    return true;
}

/* Check if current position is vertex() or fragment() function entry point */
static inline r3d_rshade_parsed_function_t* r3d_rshade_check_shader_entry(const char* ptr,
    r3d_rshade_parsed_function_t* vertexFunc, r3d_rshade_parsed_function_t* fragmentFunc)
{
    if (!r3d_rshade_match_keyword(ptr, "void", 4))
    {
        return NULL;
    }

    const char* ahead = ptr + 4;
    while (*ahead && IS_SPACE(*ahead)) ahead++;

    if (strncmp(ahead, "vertex", 6) == 0)   return vertexFunc;
    if (strncmp(ahead, "fragment", 8) == 0) return fragmentFunc;

    return NULL;
}

/* Check if line should be skipped during global code copy */
static inline bool r3d_rshade_should_skip_line(const char* ptr, bool hasVaryings,
    r3d_rshade_parsed_function_t* vertexFunc, r3d_rshade_parsed_function_t* fragmentFunc)
{
    return strncmp(ptr, "#pragma", 7) == 0 ||
           r3d_rshade_match_keyword(ptr, "uniform", 7) ||
           (hasVaryings && r3d_rshade_match_varying_keyword(ptr)) ||
           (r3d_rshade_check_shader_entry(ptr, vertexFunc, fragmentFunc) != NULL);
}

/* Write a single character to the buffer */
static inline void r3d_rshade_writer_putc(r3d_rshade_writer_t* w, char c)
{
    if (w->overflow || w->remaining < 2)
    {
        w->overflow = true;
        return;
    }
    *w->ptr++ = c;
    w->remaining--;
}

/* Write raw data to the buffer */
static inline void r3d_rshade_writer_write(r3d_rshade_writer_t* w, const char* src, size_t len)
{
    if (w->overflow) return;
    if (len + 1 > w->remaining)
    {
        w->overflow = true;
        return;
    }
    memcpy(w->ptr, src, len);
    w->ptr += len;
    w->remaining -= len;
}

/* Write formatted text to the buffer */
static inline void r3d_rshade_writer_printf(r3d_rshade_writer_t* w, const char* fmt, ...)
{
    if (w->overflow) return;
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(w->ptr, w->remaining, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= w->remaining)
    {
        w->overflow = true;
        return;
    }
    w->ptr += n;
    w->remaining -= n;
}

/* Write varyings with in/out qualifier */
static inline void r3d_rshade_write_varyings(r3d_rshade_writer_t* w,
    const char* inout, r3d_rshade_varying_t* varyings, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (varyings[i].qualifier[0] != '\0')
        {
            r3d_rshade_writer_printf(w, "%s %s %s %s;\n",
                varyings[i].qualifier, inout, varyings[i].type, varyings[i].name);
        }
        else
        {
            r3d_rshade_writer_printf(w, "%s %s %s;\n",
                inout, varyings[i].type, varyings[i].name);
        }
    }
    if (count > 0) r3d_rshade_writer_putc(w, '\n');
}

/* Write sampler uniform declarations */
static inline void r3d_rshade_write_samplers(r3d_rshade_writer_t* w,
    r3d_rshade_sampler_t* samplers, int count)
{
    for (int i = 0; i < count; i++)
    {
        const char* typeStr;
        switch (samplers[i].target)
        {
        case GL_TEXTURE_1D:       typeStr = "sampler1D";   break;
        case GL_TEXTURE_2D:       typeStr = "sampler2D";   break;
        case GL_TEXTURE_3D:       typeStr = "sampler3D";   break;
        case GL_TEXTURE_CUBE_MAP: typeStr = "samplerCube"; break;
        default:                  typeStr = "sampler2D";   break;
        }
        r3d_rshade_writer_printf(w, "uniform %s %s;\n", typeStr, samplers[i].name);
    }
    if (count > 0) r3d_rshade_writer_putc(w, '\n');
}

/* Write uniform block (UBO) declaration */
static inline void r3d_rshade_write_uniform_block(r3d_rshade_writer_t* w, const r3d_rshade_uniform_layout_t* layout)
{
    if (layout->count <= 0) return;

    r3d_rshade_writer_printf(w, "layout(std140) uniform UserBlock {\n");
    for (int i = 0; i < layout->count; i++)
    {
        const r3d_rshade_uniform_t* u = &layout->entries[i];
        const char* name = layout->names + u->name;
        if (u->count > 0) r3d_rshade_writer_printf(w, "    %s %s[%d];\n", u->type->name, name, u->count);
        else r3d_rshade_writer_printf(w, "    %s %s;\n", u->type->name, name);
    }
    r3d_rshade_writer_printf(w, "};\n\n");
}

/* Write shader function body (vertex or fragment) */
static inline void r3d_rshade_write_shader_function(r3d_rshade_writer_t* w,
    const char* name, r3d_rshade_parsed_function_t* func)
{
    if (!func->bodyStart) return;

    r3d_rshade_writer_printf(w, "void %s() ", name);
    r3d_rshade_writer_write(w, func->bodyStart, (size_t)(func->bodyEnd - func->bodyStart));
    r3d_rshade_writer_putc(w, '\n');
}

/* Copy global code while skipping uniforms, varyings, and entry points */
static inline void r3d_rshade_copy_global_code(r3d_rshade_writer_t* w,
    const char* code, bool hasVaryings,
    r3d_rshade_parsed_function_t* vertexFunc,
    r3d_rshade_parsed_function_t* fragmentFunc)
{
    const char* ptr = code;

    while (*ptr && !w->overflow)
    {
        const char* lineStart = ptr;
        r3d_rshade_skip_whitespace_and_comments(&ptr);

        if (!*ptr) break;

        // Whitespace and comments are kept even before a skipped declaration,
        // its line break ends a possible preprocessor line ('#define N 4')
        r3d_rshade_writer_write(w, lineStart, (size_t)(ptr - lineStart));

        if (r3d_rshade_should_skip_line(ptr, hasVaryings, vertexFunc, fragmentFunc))
        {
            if (r3d_rshade_check_shader_entry(ptr, vertexFunc, fragmentFunc))
            {
                r3d_rshade_skip_to_matching_brace(&ptr);
            }
            else if (strncmp(ptr, "#pragma", 7) == 0)
            {
                r3d_rshade_skip_to_end_of_line(&ptr);
            }
            else
            {
                r3d_rshade_skip_to_semicolon(&ptr);
            }
            continue;
        }

        if (*ptr) r3d_rshade_writer_putc(w, *ptr++);
    }
}

// ========================================
// UNDEF HELPER MACROS
// ========================================

#undef IS_SPACE

#endif // R3D_RSHADE_H
