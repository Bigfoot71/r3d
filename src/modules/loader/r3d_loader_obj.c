/* r3d_loader_obj.c -- Internal R3D Wavefront OBJ loader
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_loader_process.h"
#include "./r3d_loader_formats.h"
#include "./r3d_loader_utils.h"
#include "./r3d_loader_image.h"

#include <r3d_config.h>
#include <raymath.h>
#include <string.h>
#include <math.h>

#include "../../common/r3d_helper.h"

// ========================================
// INTERNAL STRUCTS
// ========================================

/* Growable array */
typedef struct {
    void* data;
    int count;
    int capacity;
} array_t;

/* Piece of a line, not null-terminated */
typedef struct {
    const char* start;
    const char* end;
} text_t;

typedef struct {
    Vector3 position;
    Color color;
} position_t;

/* Indices of the attributes of a vertex, -1 if missing */
typedef struct {
    int position;
    int texcoord;
    int normal;
} corner_t;

/* Faces of the same object with the same material */
typedef struct {
    array_t corners;        // corner_t
    R3D_PrimitiveType type;
    int object;
    int material;
    char name[32];
} group_t;

typedef struct {
    R3D_ModelData* model;
    const R3D_ModelSource* source;
    array_t positions;      // position_t
    array_t texcoords;      // Vector2
    array_t normals;        // Vector3
    array_t groups;         // group_t
    array_t materials;      // char*, full name of each material
    array_t polygon;        // corner_t, current polygon
    int* firstVertex;       // First vertex + 1 of each position in the mesh being built, zero if none
    char name[32];          // Current object
    int object;
    int material;           // -1 if none
    int group[3];           // For triangles, lines and points, -1 if none
} context_t;

/* Values applied once the material is completely read */
typedef struct {
    float shininess;
    float transparency;
    bool hasShininess;
    bool hasRoughness;
    bool hasEmission;
} mtl_state_t;

// ========================================
// HELPER FUNCTIONS
// ========================================

static void* array_push(array_t* array, const void* element, size_t elementSize)
{
    if (array->count == array->capacity)
    {
        array->capacity = array->capacity ? 2 * array->capacity : 64;
        array->data = r3d_realloc(array->data, array->capacity * elementSize);
    }
    void* dst = (char*)array->data + array->count++ * elementSize;
    memcpy(dst, element, elementSize);
    return dst;
}

static inline bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

static void skip_spaces(text_t* text)
{
    while (text->start < text->end && is_space(*text->start)) text->start++;
}

/* Reads the next line without the surrounding spaces, comments are read as empty lines */
static bool next_line(text_t* file, text_t* line)
{
    if (file->start >= file->end) return false;

    const char* end = memchr(file->start, '\n', file->end - file->start);
    line->start = file->start;
    line->end = end ? end : file->end;
    file->start = end ? end + 1 : file->end;

    skip_spaces(line);
    if (line->start < line->end && *line->start == '#') line->end = line->start;
    while (line->end > line->start && is_space(line->end[-1])) line->end--;

    return true;
}

static text_t next_word(text_t* line)
{
    skip_spaces(line);
    text_t word = {.start = line->start};
    while (line->start < line->end && !is_space(*line->start)) line->start++;
    word.end = line->start;
    skip_spaces(line);
    return word;
}

static bool is_word(text_t word, const char* expected)
{
    size_t length = strlen(expected);
    return (size_t)(word.end - word.start) == length && memcmp(word.start, expected, length) == 0;
}

/* Reads up to 'count' numbers and returns how many were found */
static int read_numbers(text_t* line, float* values, int count)
{
    int found = 0;
    for (; found < count; found++)
    {
        skip_spaces(line);
        double value = 0.0;
        const char* next = r3d_loader_parse_number(line->start, line->end, &value);
        if (next == line->start) break;
        line->start = next;
        values[found] = (float)value;
    }
    return found;
}

static bool read_int(const char** text, const char* end, int* value)
{
    const char* c = *text;
    bool negative = false;
    if (c < end && (*c == '-' || *c == '+')) negative = (*c++ == '-');

    const char* first = c;
    int64_t result = 0;
    for (; c < end && *c >= '0' && *c <= '9'; c++)
    {
        if (result < INT32_MAX) result = result * 10 + (*c - '0');
    }
    if (c == first) return false;

    result = R3D_MIN(result, INT32_MAX);
    *value = (int)(negative ? -result : result);
    *text = c;

    return true;
}

// ========================================
// MATERIALS
// ========================================

static int add_image(context_t* ctx, text_t path)
{
    char* fullPath = r3d_loader_resolve_path(ctx->source->fileName, path.start, path.end - path.start);
    if (fullPath == NULL) return -1;

    int index = 0;
    for (; index < ctx->model->imageCount; index++)
    {
        const char* other = ctx->model->images[index].fileName;
        if (other != NULL && strcmp(other, fullPath) == 0) break;
    }
    if (index == ctx->model->imageCount) R3D_AddModelDataImageFile(ctx->model, fullPath);

    r3d_free(fullPath);

    return index;
}

/* Reads options followed by a path, which can contain spaces */
static R3D_ModelDataTexture read_texture(context_t* ctx, text_t line, float* bumpScale)
{
    R3D_ModelDataTexture texture = {.image = -1, .sampler = ctx->source->sampler};

    while (line.start < line.end && *line.start == '-')
    {
        text_t rest = line;
        text_t option = next_word(&rest);
        float values[3];

        if (is_word(option, "-o") || is_word(option, "-s") || is_word(option, "-t"))
        {
            read_numbers(&rest, values, 3);
        }
        else if (is_word(option, "-mm"))
        {
            read_numbers(&rest, values, 2);
        }
        else if (is_word(option, "-bm"))
        {
            if (read_numbers(&rest, values, 1) == 1 && bumpScale) *bumpScale = values[0];
        }
        else if (is_word(option, "-boost") || is_word(option, "-texres"))
        {
            read_numbers(&rest, values, 1);
        }
        else if (is_word(option, "-clamp"))
        {
            if (is_word(next_word(&rest), "on"))
            {
                texture.sampler.wrapU = TEXTURE_WRAP_CLAMP;
                texture.sampler.wrapV = TEXTURE_WRAP_CLAMP;
            }
        }
        else if (is_word(option, "-blendu") || is_word(option, "-blendv") || is_word(option, "-cc") ||
                 is_word(option, "-imfchan") || is_word(option, "-type") || is_word(option, "-colorspace"))
        {
            next_word(&rest);
        }
        else break;

        line = rest;
        skip_spaces(&line);
    }

    if (line.start < line.end) texture.image = add_image(ctx, line);

    return texture;
}

/* Converts a shininess map to a roughness map */
static R3D_ModelDataTexture invert_texture(context_t* ctx, R3D_ModelDataTexture texture)
{
    if (texture.image < 0) return texture;

    // The original image can be used elsewhere
    int index = R3D_AddModelDataImageFile(ctx->model, ctx->model->images[texture.image].fileName);
    R3D_ModelDataImage* image = &ctx->model->images[index];

    bool owned = false;
    image->image = r3d_loader_decode_image(image, &owned);
    r3d_loader_decompress_image(&image->image, &owned);

    texture.image = -1;
    if (image->image.data != NULL)
    {
        ImageColorInvert(&image->image);
        texture.image = index;
    }

    return texture;
}

static Color read_color(text_t* line)
{
    float values[3] = {0};
    int count = read_numbers(line, values, 3);
    if (count == 1) values[1] = values[2] = values[0];

    return r3d_loader_color(values[0], values[1], values[2], 1.0f);
}

static void finish_material(R3D_ModelDataMaterial* material, const mtl_state_t* state)
{
    R3D_Material* params = &material->params;

    // Roughness from the specular exponent (0 = matte, 1000 = very shiny)
    if (!state->hasRoughness)
    {
        if (material->roughness.image >= 0) params->orm.roughness = 1.0f;
        else if (state->hasShininess && state->shininess > 0.0f)
        {
            params->orm.roughness = 1.0f - sqrtf(fminf(state->shininess / 1000.0f, 1.0f));
        }
    }

    // The default metalness would cancel the texture
    if (material->metalness.image >= 0 && params->orm.metalness == 0.0f) params->orm.metalness = 1.0f;

    if (material->emission.image >= 0 && !state->hasEmission)
    {
        params->emission.color = WHITE;
        params->emission.energy = 1.0f;
    }

    // Fully transparent materials are certainly a mistake
    if (state->transparency > 0.0f && state->transparency < 1.0f)
    {
        params->albedo.color.a = (unsigned char)((1.0f - state->transparency) * 255.0f + 0.5f);
        params->transparencyMode = R3D_TRANSPARENCY_BLEND;
        params->blendMode = R3D_BLEND_ALPHA;
    }
}

static void load_material_file(context_t* ctx, text_t path)
{
    char* fullPath = r3d_loader_resolve_path(ctx->source->fileName, path.start, path.end - path.start);
    if (fullPath == NULL) return;

    int dataSize = 0;
    unsigned char* fileData = LoadFileData(fullPath, &dataSize);
    if (fileData == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "OBJ: Failed to read material file: '%s'", fullPath);
        r3d_free(fullPath);
        return;
    }
    r3d_free(fullPath);

    text_t file = {(const char*)fileData, (const char*)fileData + dataSize};
    text_t line;

    R3D_ModelDataMaterial* material = NULL;
    mtl_state_t state = {0};

    while (next_line(&file, &line))
    {
        text_t keyword = next_word(&line);
        if (keyword.start == keyword.end) continue;

        if (is_word(keyword, "newmtl"))
        {
            if (material) finish_material(material, &state);
            state = (mtl_state_t) {0};

            size_t length = line.end - line.start;
            char* name = r3d_zalloc(length + 1);
            memcpy(name, line.start, length);
            array_push(&ctx->materials, &name, sizeof(name));

            int index = R3D_AddModelDataMaterial(ctx->model, ctx->source->material, name);
            material = &ctx->model->materials[index];
            continue;
        }

        if (material == NULL) continue;

        R3D_Material* params = &material->params;
        float value = 0.0f;

        if (is_word(keyword, "Kd"))
        {
            unsigned char alpha = params->albedo.color.a;
            params->albedo.color = read_color(&line);
            params->albedo.color.a = alpha;
        }
        else if (is_word(keyword, "Ke"))
        {
            Color color = read_color(&line);
            params->emission.color = color;
            state.hasEmission = (color.r || color.g || color.b);
            if (state.hasEmission) params->emission.energy = 1.0f;
        }
        else if (is_word(keyword, "Ns"))
        {
            state.hasShininess = (read_numbers(&line, &state.shininess, 1) == 1);
        }
        else if (is_word(keyword, "Pr"))
        {
            state.hasRoughness = (read_numbers(&line, &params->orm.roughness, 1) == 1);
        }
        else if (is_word(keyword, "Pm"))
        {
            read_numbers(&line, &params->orm.metalness, 1);
        }
        else if (is_word(keyword, "d"))
        {
            if (line.start < line.end && *line.start == '-') next_word(&line); // -halo
            if (read_numbers(&line, &value, 1) == 1) state.transparency = 1.0f - value;
        }
        else if (is_word(keyword, "Tr"))
        {
            if (read_numbers(&line, &value, 1) == 1) state.transparency = value;
        }
        else if (is_word(keyword, "Tf"))
        {
            // Less reliable than the others, 1 is also written for opaque materials
            float tf[3] = {0};
            int count = read_numbers(&line, tf, 3);
            if (count == 1) tf[1] = tf[2] = tf[0];
            if (count > 0 && state.transparency == 0.0f) state.transparency = tf[0] * 0.2126f + tf[1] * 0.7152f + tf[2] * 0.0722f;
            if (state.transparency >= 1.0f) state.transparency = 0.0f;
        }
        else if (is_word(keyword, "illum"))
        {
            if (read_numbers(&line, &value, 1) == 1) params->unlit = (value == 0.0f);
        }
        else if (is_word(keyword, "map_Kd")) material->albedo    = read_texture(ctx, line, NULL);
        else if (is_word(keyword, "map_Ke")) material->emission  = read_texture(ctx, line, NULL);
        else if (is_word(keyword, "map_Pr")) material->roughness = read_texture(ctx, line, NULL);
        else if (is_word(keyword, "map_Pm")) material->metalness = read_texture(ctx, line, NULL);
        else if (is_word(keyword, "map_Ns"))
        {
            if (material->roughness.image < 0) material->roughness = invert_texture(ctx, read_texture(ctx, line, NULL));
        }
        else if (is_word(keyword, "norm") || is_word(keyword, "map_Kn"))
        {
            // NOTE: Bump maps (map_bump) contain heights, they are not supported
            material->normal = read_texture(ctx, line, &params->normal.scale);
        }
    }

    if (material) finish_material(material, &state);

    UnloadFileData(fileData);
}

/* Returns -1 if the material is not defined */
static int find_material(context_t* ctx, text_t name)
{
    size_t length = name.end - name.start;
    char** names = ctx->materials.data;

    for (int i = 0; i < ctx->materials.count; i++)
    {
        if (strlen(names[i]) == length && memcmp(names[i], name.start, length) == 0) return i;
    }

    return -1;
}

// ========================================
// GEOMETRY
// ========================================

/* Reads a 'position/texcoord/normal' reference, where the last two are optional */
static bool read_corner(const context_t* ctx, text_t word, corner_t* corner)
{
    int* outputs[3] = {&corner->position, &corner->texcoord, &corner->normal};
    int counts[3] = {ctx->positions.count, ctx->texcoords.count, ctx->normals.count};

    *corner = (corner_t) {-1, -1, -1};

    const char* c = word.start;
    for (int i = 0; i < 3; i++)
    {
        int index = 0;
        if (read_int(&c, word.end, &index))
        {
            // Indices start at 1, negative ones are relative to the end
            index = (index < 0) ? counts[i] + index : index - 1;
            if (index >= 0 && index < counts[i]) *outputs[i] = index;
        }
        if (c >= word.end || *c != '/') break;
        c++;
    }

    return corner->position >= 0;
}

static group_t* get_group(context_t* ctx, R3D_PrimitiveType type)
{
    int slot = (type == R3D_PRIMITIVE_TRIANGLES) ? 0 : (type == R3D_PRIMITIVE_LINES) ? 1 : 2;
    group_t* groups = ctx->groups.data;

    if (ctx->group[slot] < 0)
    {
        // An object can go back to a previous material
        for (int i = ctx->groups.count - 1; i >= 0 && groups[i].object == ctx->object; i--)
        {
            if (groups[i].material == ctx->material && groups[i].type == type)
            {
                ctx->group[slot] = i;
                break;
            }
        }
    }

    if (ctx->group[slot] < 0)
    {
        group_t group = {.type = type, .object = ctx->object, .material = ctx->material};
        memcpy(group.name, ctx->name, sizeof(group.name));
        array_push(&ctx->groups, &group, sizeof(group));
        ctx->group[slot] = ctx->groups.count - 1;
        groups = ctx->groups.data;
    }

    return &groups[ctx->group[slot]];
}

static void reset_groups(context_t* ctx)
{
    ctx->group[0] = ctx->group[1] = ctx->group[2] = -1;
}

static inline float cross_2d(Vector2 a, Vector2 b, Vector2 c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

static void add_triangle(group_t* group, corner_t a, corner_t b, corner_t c)
{
    array_push(&group->corners, &a, sizeof(a));
    array_push(&group->corners, &b, sizeof(b));
    array_push(&group->corners, &c, sizeof(c));
}

/* Triangulates the current polygon by ear clipping, it can be concave */
static void add_polygon(context_t* ctx)
{
    corner_t* corners = ctx->polygon.data;
    int count = ctx->polygon.count;
    if (count < 3) return;

    group_t* group = get_group(ctx, R3D_PRIMITIVE_TRIANGLES);
    if (count == 3)
    {
        add_triangle(group, corners[0], corners[1], corners[2]);
        return;
    }

    // Projection on the main plane of the polygon, from its normal (Newell's method)
    const position_t* positions = ctx->positions.data;
    Vector3 normal = {0};
    for (int i = 0; i < count; i++)
    {
        Vector3 a = positions[corners[i].position].position;
        Vector3 b = positions[corners[(i + 1) % count].position].position;
        normal.x += (a.y - b.y) * (a.z + b.z);
        normal.y += (a.z - b.z) * (a.x + b.x);
        normal.z += (a.x - b.x) * (a.y + b.y);
    }

    Vector2* points = r3d_zalloc(count * sizeof(Vector2));
    Vector3 size = {fabsf(normal.x), fabsf(normal.y), fabsf(normal.z)};
    for (int i = 0; i < count; i++)
    {
        Vector3 p = positions[corners[i].position].position;
        if (size.x >= size.y && size.x >= size.z) points[i] = (normal.x > 0.0f) ? (Vector2) {p.y, p.z} : (Vector2) {p.z, p.y};
        else if (size.y >= size.z)                points[i] = (normal.y > 0.0f) ? (Vector2) {p.z, p.x} : (Vector2) {p.x, p.z};
        else                                      points[i] = (normal.z > 0.0f) ? (Vector2) {p.x, p.y} : (Vector2) {p.y, p.x};
    }

    while (count > 3)
    {
        int ear = -1;
        for (int k = 1; k <= count && ear < 0; k++)
        {
            int i = k % count;
            Vector2 a = points[(i + count - 1) % count], b = points[i], c = points[(i + 1) % count];
            if (cross_2d(a, b, c) <= 0.0f) continue;

            bool isEmpty = true;
            for (int j = 2; j < count - 1 && isEmpty; j++)
            {
                Vector2 p = points[(i + j) % count];
                isEmpty = !(cross_2d(a, b, p) >= 0.0f && cross_2d(b, c, p) >= 0.0f && cross_2d(c, a, p) >= 0.0f);
            }
            if (isEmpty) ear = i;
        }

        // Degenerate polygons have no ear
        if (ear < 0) ear = 1;

        add_triangle(group, corners[(ear + count - 1) % count], corners[ear], corners[(ear + 1) % count]);
        memmove(&corners[ear], &corners[ear + 1], (count - ear - 1) * sizeof(*corners));
        memmove(&points[ear], &points[ear + 1], (count - ear - 1) * sizeof(*points));
        count--;
    }
    add_triangle(group, corners[0], corners[1], corners[2]);

    r3d_free(points);
}

/* Identical corners share their vertex */
static void build_mesh(context_t* ctx, const group_t* group)
{
    const position_t* positions = ctx->positions.data;
    const Vector2* texcoords = ctx->texcoords.data;
    const Vector3* normals = ctx->normals.data;
    const corner_t* corners = group->corners.data;
    int count = group->corners.count;

    corner_t* unique = r3d_zalloc(count * sizeof(corner_t));    // Corner of each vertex
    int* next = r3d_zalloc(count * sizeof(int));                // Next vertex + 1 at the same position
    Vector2* meshTexcoords = r3d_zalloc(count * sizeof(Vector2));

    R3D_MeshData mesh = R3D_LoadMeshData(count, count);
    mesh.indexCount = count;

    for (int i = 0; i < count; i++)
    {
        corner_t corner = corners[i];
        int* link = &ctx->firstVertex[corner.position];
        while (*link != 0 && memcmp(&unique[*link - 1], &corner, sizeof(corner)) != 0) link = &next[*link - 1];

        if (*link == 0)
        {
            R3D_Vertex* vertex = &mesh.vertices[mesh.vertexCount];
            vertex->position = positions[corner.position].position;
            vertex->color = positions[corner.position].color;

            // V goes up in OBJ files
            if (corner.texcoord >= 0)
            {
                Vector2 texcoord = texcoords[corner.texcoord];
                texcoord.y = 1.0f - texcoord.y;
                meshTexcoords[mesh.vertexCount] = texcoord;
                R3D_PackTexCoord(vertex->texcoord, texcoord);
            }

            if (corner.normal >= 0) R3D_PackNormal(vertex->normal, Vector3Normalize(normals[corner.normal]));

            unique[mesh.vertexCount++] = corner;
            *link = mesh.vertexCount;
        }

        mesh.indices[i] = (uint32_t)(*link - 1);
    }

    for (int i = 0; i < count; i++) ctx->firstVertex[corners[i].position] = 0;

    r3d_loader_generate_tangents(&mesh, group->type, meshTexcoords);

    r3d_free(meshTexcoords);
    r3d_free(unique);
    r3d_free(next);

    R3D_ShrinkMeshData(&mesh);
    R3D_AddModelDataMesh(ctx->model, group->type, mesh, group->material, group->name);
}

static void read_statement(context_t* ctx, text_t keyword, text_t line)
{
    float values[6];

    if (is_word(keyword, "v"))
    {
        // Position with an optional weight, which is ignored, or an optional color
        int count = read_numbers(&line, values, 6);
        position_t vertex = {.color = WHITE};
        if (count >= 3) vertex.position = (Vector3) {values[0], values[1], values[2]};
        if (count == 6) vertex.color = r3d_loader_color(values[3], values[4], values[5], 1.0f);
        array_push(&ctx->positions, &vertex, sizeof(vertex));
    }
    else if (is_word(keyword, "vt"))
    {
        float texcoord[2] = {0};
        read_numbers(&line, texcoord, 2);
        array_push(&ctx->texcoords, texcoord, sizeof(texcoord));
    }
    else if (is_word(keyword, "vn"))
    {
        Vector3 normal = {0};
        if (read_numbers(&line, values, 3) == 3) normal = (Vector3) {values[0], values[1], values[2]};
        array_push(&ctx->normals, &normal, sizeof(normal));
    }
    else if (is_word(keyword, "f") || is_word(keyword, "l") || is_word(keyword, "p"))
    {
        ctx->polygon.count = 0;
        while (line.start < line.end)
        {
            corner_t corner;
            if (read_corner(ctx, next_word(&line), &corner)) array_push(&ctx->polygon, &corner, sizeof(corner));
        }

        const corner_t* corners = ctx->polygon.data;
        int count = ctx->polygon.count;

        if (*keyword.start == 'f') add_polygon(ctx);
        else if (*keyword.start == 'l' && count >= 2)
        {
            group_t* group = get_group(ctx, R3D_PRIMITIVE_LINES);
            for (int i = 0; i + 1 < count; i++)
            {
                array_push(&group->corners, &corners[i], sizeof(*corners));
                array_push(&group->corners, &corners[i + 1], sizeof(*corners));
            }
        }
        else if (*keyword.start == 'p' && count >= 1)
        {
            group_t* group = get_group(ctx, R3D_PRIMITIVE_POINTS);
            for (int i = 0; i < count; i++) array_push(&group->corners, &corners[i], sizeof(*corners));
        }
    }
    else if (is_word(keyword, "o") || is_word(keyword, "g"))
    {
        r3d_string_copy(ctx->name, sizeof(ctx->name), line.start, line.end - line.start);
        ctx->object++;
        reset_groups(ctx);
    }
    else if (is_word(keyword, "usemtl"))
    {
        ctx->material = find_material(ctx, line);
        reset_groups(ctx);
    }
    else if (is_word(keyword, "mtllib"))
    {
        load_material_file(ctx, line);
    }
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_loader_obj(R3D_ModelData* modelData, const R3D_ModelSource* source, void* userData)
{
    (void)userData;

    context_t ctx = {.model = modelData, .source = source, .material = -1, .group = {-1, -1, -1}};

    text_t file = {(const char*)source->fileData, (const char*)source->fileData + source->dataSize};
    text_t line;

    // Byte order mark
    if (source->dataSize >= 3 && memcmp(source->fileData, "\xEF\xBB\xBF", 3) == 0) file.start += 3;

    char* joined = NULL;    // Lines joined by a backslash
    size_t joinedSize = 0;

    while (next_line(&file, &line))
    {
        bool isContinued = (line.end > line.start && line.end[-1] == '\\');
        if (isContinued || joined != NULL)
        {
            size_t length = line.end - line.start - isContinued;

            joined = r3d_realloc(joined, joinedSize + length + 1);
            memcpy(joined + joinedSize, line.start, length);
            joinedSize += length;
            joined[joinedSize++] = ' ';
            if (isContinued && file.start < file.end) continue;

            line = (text_t) {joined, joined + joinedSize - 1};
        }

        text_t keyword = next_word(&line);
        if (keyword.start < keyword.end) read_statement(&ctx, keyword, line);

        r3d_free(joined);
        joined = NULL;
        joinedSize = 0;
    }

    ctx.firstVertex = r3d_zalloc(R3D_MAX(ctx.positions.count, 1) * sizeof(int));

    group_t* groups = ctx.groups.data;
    for (int i = 0; i < ctx.groups.count; i++)
    {
        if (groups[i].corners.count > 0) build_mesh(&ctx, &groups[i]);
        r3d_free(groups[i].corners.data);
    }

    char** names = ctx.materials.data;
    for (int i = 0; i < ctx.materials.count; i++) r3d_free(names[i]);

    r3d_free(ctx.positions.data);
    r3d_free(ctx.texcoords.data);
    r3d_free(ctx.normals.data);
    r3d_free(ctx.groups.data);
    r3d_free(ctx.materials.data);
    r3d_free(ctx.polygon.data);
    r3d_free(ctx.firstVertex);

    // Materials alone are useless
    return (modelData->meshCount > 0);
}
