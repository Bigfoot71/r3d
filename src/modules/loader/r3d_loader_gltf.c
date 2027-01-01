/* r3d_loader_gltf.c -- Internal R3D glTF loader
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_loader_skeleton.h"
#include "./r3d_loader_process.h"
#include "./r3d_loader_formats.h"
#include "./r3d_loader_utils.h"

#include <r3d_config.h>
#include <r3d_cgltf.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "../../common/r3d_helper.h"
#include "../../common/r3d_math.h"

// ========================================
// CONSTANTS
// ========================================

#define TICKS_PER_SECOND 1000.0f

/* Interval between the linear keys that replace a cubic spline */
#define SPLINE_SAMPLE_INTERVAL (1.0f / 60.0f)

// ========================================
// INTERNAL STRUCTS
// ========================================

typedef struct {
    R3D_ModelData* model;
    const R3D_ModelSource* source;
    cgltf_data* gltf;
    r3d_loader_node_t* nodes;
    r3d_loader_skin_t* skins;
    r3d_loader_skeleton_t skeleton;
} context_t;

/* Animation of a node, null where there is none */
typedef struct {
    const cgltf_animation_sampler* translation;
    const cgltf_animation_sampler* rotation;
    const cgltf_animation_sampler* scale;
} node_samplers_t;

// ========================================
// HELPER FUNCTIONS
// ========================================

static cgltf_result read_file(
    const struct cgltf_memory_options* memory, const struct cgltf_file_options* file,
    const char* path, cgltf_size* size, void** data)
{
    (void)memory;
    (void)file;

    int dataSize = 0;
    unsigned char* fileData = LoadFileData(path, &dataSize);
    if (fileData == NULL) return cgltf_result_file_not_found;

    // The file can be larger than the requested size
    if ((cgltf_size)dataSize < *size)
    {
        UnloadFileData(fileData);
        return cgltf_result_data_too_short;
    }

    *size = (cgltf_size)dataSize;
    *data = fileData;

    return cgltf_result_success;
}

static void release_file(
    const struct cgltf_memory_options* memory, const struct cgltf_file_options* file,
    void* data, cgltf_size size)
{
    (void)memory;
    (void)file;
    (void)size;

    UnloadFileData(data);
}

static const char* get_error_text(cgltf_result result)
{
    switch (result)
    {
    case cgltf_result_data_too_short:   return "data too short or out of range";
    case cgltf_result_unknown_format:   return "unknown format";
    case cgltf_result_invalid_json:     return "invalid JSON";
    case cgltf_result_invalid_gltf:     return "invalid glTF";
    case cgltf_result_file_not_found:   return "external buffer not found";
    case cgltf_result_io_error:         return "external buffer cannot be read";
    case cgltf_result_legacy_gltf:      return "glTF 1.0 is not supported";
    default:                            return "unexpected error";
    }
}

/* Decodes the JSON escape sequences, only once since the names can be shared */
static void decode_names(cgltf_data* gltf)
{
    for (cgltf_size i = 0; i < gltf->nodes_count; i++)      if (gltf->nodes[i].name)      cgltf_decode_string(gltf->nodes[i].name);
    for (cgltf_size i = 0; i < gltf->meshes_count; i++)     if (gltf->meshes[i].name)     cgltf_decode_string(gltf->meshes[i].name);
    for (cgltf_size i = 0; i < gltf->materials_count; i++)  if (gltf->materials[i].name)  cgltf_decode_string(gltf->materials[i].name);
    for (cgltf_size i = 0; i < gltf->animations_count; i++) if (gltf->animations[i].name) cgltf_decode_string(gltf->animations[i].name);
}

static inline Matrix to_matrix(const float* m)
{
    return (Matrix) {
        m[0], m[4], m[8],  m[12],
        m[1], m[5], m[9],  m[13],
        m[2], m[6], m[10], m[14],
        m[3], m[7], m[11], m[15],
    };
}

/* Reads an accessor, returns null if it does not have the right type. To be released with r3d_free() */
static float* read_floats(const cgltf_accessor* accessor, int components)
{
    if (accessor == NULL || accessor->count == 0) return NULL;
    if (cgltf_num_components(accessor->type) != (cgltf_size)components) return NULL;

    cgltf_size count = accessor->count * components;
    float* values = r3d_zalloc(count * sizeof(float));

    if (cgltf_accessor_unpack_floats(accessor, values, count) != count)
    {
        r3d_free(values);
        return NULL;
    }

    return values;
}

static bool check_extensions(const cgltf_data* gltf)
{
    // Other required extensions only affect the appearance
    static const char* unsupported[] = {
        "KHR_draco_mesh_compression", "EXT_meshopt_compression", "KHR_meshopt_compression"
    };

    for (cgltf_size i = 0; i < gltf->extensions_required_count; i++)
    {
        for (int j = 0; j < (int)R3D_ARRAY_SIZE(unsupported); j++)
        {
            if (strcmp(gltf->extensions_required[i], unsupported[j]) == 0)
            {
                R3D_TRACELOG(LOG_ERROR, "glTF: Required extension not supported: %s", unsupported[j]);
                return false;
            }
        }
    }

    return true;
}

// ========================================
// IMAGES
// ========================================

static bool load_embedded_image(context_t* ctx, const cgltf_image* image)
{
    // data:image/png;base64,...
    const char* comma = strchr(image->uri, ',');
    if (comma == NULL || comma - image->uri < 7 || strncmp(comma - 7, ";base64", 7) != 0) return false;

    const char* base64 = comma + 1;
    size_t length = strlen(base64);
    while (length > 0 && base64[length - 1] == '=') length--;
    size_t size = length * 3 / 4;
    if (size == 0) return false;

    void* data = NULL;
    cgltf_options options = {0};
    if (cgltf_load_buffer_base64(&options, size, base64, &data) != cgltf_result_success) return false;

    R3D_AddModelDataImageFromMemory(ctx->model, NULL, data, (int)size);
    free(data);

    return true;
}

static void load_image(context_t* ctx, cgltf_image* image)
{
    if (image->buffer_view != NULL)
    {
        const uint8_t* data = cgltf_buffer_view_data(image->buffer_view);
        if (data != NULL)
        {
            R3D_AddModelDataImageFromMemory(ctx->model, NULL, data, (int)image->buffer_view->size);
            return;
        }
    }
    else if (image->uri != NULL && strncmp(image->uri, "data:", 5) == 0)
    {
        if (load_embedded_image(ctx, image)) return;
    }
    else if (image->uri != NULL)
    {
        cgltf_decode_uri(image->uri);
        char* path = r3d_loader_resolve_path(ctx->source->fileName, image->uri, strlen(image->uri));
        if (path != NULL)
        {
            R3D_AddModelDataImageFile(ctx->model, path);
            r3d_free(path);
            return;
        }
    }

    // Empty image, to keep the same indices as the file
    R3D_AddModelDataImage(ctx->model, (Image) {0});
}

// ========================================
// MATERIALS
// ========================================

static TextureWrap get_wrap_mode(cgltf_wrap_mode mode)
{
    switch (mode)
    {
    case cgltf_wrap_mode_clamp_to_edge:   return TEXTURE_WRAP_CLAMP;
    case cgltf_wrap_mode_mirrored_repeat: return TEXTURE_WRAP_MIRROR_REPEAT;
    default: break;
    }
    return TEXTURE_WRAP_REPEAT;
}

static void read_sampler(R3D_TextureSampler* dst, const cgltf_sampler* src)
{
    dst->wrapU = get_wrap_mode(src->wrap_s);
    dst->wrapV = get_wrap_mode(src->wrap_t);

    // Undefined filters keep their default value
    switch (src->mag_filter)
    {
    case cgltf_filter_type_nearest: dst->magFilter = R3D_TEXTURE_FILTER_NEAREST; break;
    case cgltf_filter_type_linear:  dst->magFilter = R3D_TEXTURE_FILTER_LINEAR; break;
    default: break;
    }

    switch (src->min_filter)
    {
    case cgltf_filter_type_nearest:
        dst->minFilter = R3D_TEXTURE_FILTER_NEAREST; dst->mipmapMode = R3D_MIPMAP_NONE; break;
    case cgltf_filter_type_linear:
        dst->minFilter = R3D_TEXTURE_FILTER_LINEAR; dst->mipmapMode = R3D_MIPMAP_NONE; break;
    case cgltf_filter_type_nearest_mipmap_nearest:
        dst->minFilter = R3D_TEXTURE_FILTER_NEAREST; dst->mipmapMode = R3D_MIPMAP_NEAREST; break;
    case cgltf_filter_type_linear_mipmap_nearest:
        dst->minFilter = R3D_TEXTURE_FILTER_LINEAR; dst->mipmapMode = R3D_MIPMAP_NEAREST; break;
    case cgltf_filter_type_nearest_mipmap_linear:
        dst->minFilter = R3D_TEXTURE_FILTER_NEAREST; dst->mipmapMode = R3D_MIPMAP_LINEAR; break;
    case cgltf_filter_type_linear_mipmap_linear:
        dst->minFilter = R3D_TEXTURE_FILTER_LINEAR; dst->mipmapMode = R3D_MIPMAP_LINEAR; break;
    default: break;
    }
}

/* Returns the index of the DDS image that can be used instead of the standard one, or -1 if none */
static int get_dds_image(const cgltf_data* gltf, const cgltf_texture* texture)
{
    for (cgltf_size i = 0; i < texture->extensions_count; i++)
    {
        const cgltf_extension* extension = &texture->extensions[i];
        if (extension->name == NULL || extension->data == NULL) continue;
        if (strcmp(extension->name, "MSFT_texture_dds") != 0) continue;

        // Not read by cgltf, the data is the JSON object: {"source": 1}
        const char* source = strstr(extension->data, "\"source\"");
        const char* colon = source ? strchr(source, ':') : NULL;
        if (colon == NULL) break;

        char* end = NULL;
        long index = strtol(colon + 1, &end, 10);
        if (end != colon + 1 && index >= 0 && index < (long)gltf->images_count) return (int)index;
    }

    return -1;
}

static R3D_ModelDataTexture get_texture(const context_t* ctx, const cgltf_texture_view* view)
{
    R3D_ModelDataTexture result = {.image = -1, .sampler = ctx->source->sampler};
    if (view->texture == NULL) return result;

    result.image = get_dds_image(ctx->gltf, view->texture);
    if (result.image < 0 && view->texture->image != NULL)
    {
        result.image = (int)cgltf_image_index(ctx->gltf, view->texture->image);
    }
    if (result.image < 0)
    {
        if (view->texture->has_basisu) R3D_TRACELOG(LOG_WARNING, "glTF: Basis Universal textures are not supported");
        return result;
    }

    if (view->texture->sampler != NULL) read_sampler(&result.sampler, view->texture->sampler);

    return result;
}

static void load_material(context_t* ctx, const cgltf_material* src, int index)
{
    char name[sizeof(ctx->model->materials->name)] = {0};
    r3d_loader_copy_name(name, sizeof(name), src->name, "material", index);

    R3D_AddModelDataMaterial(ctx->model, ctx->source->material, name);
    R3D_ModelDataMaterial* dst = &ctx->model->materials[index];
    R3D_Material* params = &dst->params;

    const cgltf_texture_view* baseView = NULL;

    if (src->has_pbr_specular_glossiness)
    {
        const cgltf_pbr_specular_glossiness* pbr = &src->pbr_specular_glossiness;
        baseView = &pbr->diffuse_texture;

        const float* color = pbr->diffuse_factor;
        params->albedo.color = r3d_loader_linear_color(color[0], color[1], color[2], color[3]);
        params->orm.roughness = 1.0f - pbr->glossiness_factor;
        params->orm.metalness = 0.0f;
    }
    else if (src->has_pbr_metallic_roughness)
    {
        const cgltf_pbr_metallic_roughness* pbr = &src->pbr_metallic_roughness;
        baseView = &pbr->base_color_texture;

        const float* color = pbr->base_color_factor;
        params->albedo.color = r3d_loader_linear_color(color[0], color[1], color[2], color[3]);
        params->orm.roughness = pbr->roughness_factor;
        params->orm.metalness = pbr->metallic_factor;

        dst->roughness = get_texture(ctx, &pbr->metallic_roughness_texture);
        dst->metalness = dst->roughness;
    }
    else
    {
        // Default values of the specification
        params->albedo.color = WHITE;
        params->orm.roughness = 1.0f;
        params->orm.metalness = 1.0f;
    }

    if (baseView != NULL)
    {
        dst->albedo = get_texture(ctx, baseView);

        // R3D has one UV transform per material, without rotation
        if (baseView->has_transform && baseView->transform.rotation == 0.0f)
        {
            const cgltf_texture_transform* transform = &baseView->transform;
            params->uvOffset = (Vector2) {transform->offset[0], transform->offset[1]};
            params->uvScale = (Vector2) {transform->scale[0], transform->scale[1]};
        }
    }

    // Materials only use the first UV set
    if (src->occlusion_texture.texcoord == 0) dst->occlusion = get_texture(ctx, &src->occlusion_texture);

    dst->normal = get_texture(ctx, &src->normal_texture);
    if (dst->normal.image >= 0) params->normal.scale = src->normal_texture.scale;

    dst->emission = get_texture(ctx, &src->emissive_texture);
    const float* emissive = src->emissive_factor;
    params->emission.color = r3d_loader_linear_color(emissive[0], emissive[1], emissive[2], 1.0f);
    if (emissive[0] > 0.0f || emissive[1] > 0.0f || emissive[2] > 0.0f)
    {
        params->emission.energy = src->has_emissive_strength ? src->emissive_strength.emissive_strength : 1.0f;
    }

    // Transmission is approximated by transparency
    if (src->has_transmission && src->transmission.transmission_factor > 0.0f && params->albedo.color.a == 255)
    {
        params->albedo.color.a = (unsigned char)(255.0f * R3D_CLAMP(1.0f - src->transmission.transmission_factor, 0.1f, 1.0f));
        params->transparencyMode = R3D_TRANSPARENCY_BLEND;
        params->blendMode = R3D_BLEND_ALPHA;
    }

    switch (src->alpha_mode)
    {
    case cgltf_alpha_mode_mask:
        params->alphaCutoff = src->alpha_cutoff;
        break;
    case cgltf_alpha_mode_blend:
        params->transparencyMode = R3D_TRANSPARENCY_HYBRID;
        params->blendMode = R3D_BLEND_ALPHA;
        break;
    default:
        break;
    }

    if (src->double_sided) params->cullMode = R3D_CULL_NONE;
    if (src->unlit) params->unlit = true;
}

// ========================================
// SKELETON
// ========================================

static void load_nodes(context_t* ctx)
{
    const cgltf_data* gltf = ctx->gltf;
    if (gltf->nodes_count == 0) return;

    ctx->nodes = r3d_zalloc(gltf->nodes_count * sizeof(*ctx->nodes));

    for (cgltf_size i = 0; i < gltf->nodes_count; i++)
    {
        const cgltf_node* node = &gltf->nodes[i];
        float local[16], world[16];
        cgltf_node_transform_local(node, local);
        cgltf_node_transform_world(node, world);

        ctx->nodes[i] = (r3d_loader_node_t) {
            .name   = node->name,
            .local  = to_matrix(local),
            .world  = to_matrix(world),
            .parent = node->parent ? (int)cgltf_node_index(gltf, node->parent) : -1,
        };
    }

    for (cgltf_size i = 0; i < gltf->animations_count; i++)
    {
        for (cgltf_size j = 0; j < gltf->animations[i].channels_count; j++)
        {
            const cgltf_animation_channel* channel = &gltf->animations[i].channels[j];
            if (channel->target_node && channel->target_path != cgltf_animation_path_type_weights)
            {
                ctx->nodes[cgltf_node_index(gltf, channel->target_node)].isAnimated = true;
            }
        }
    }
}

static void load_skins(context_t* ctx)
{
    const cgltf_data* gltf = ctx->gltf;
    if (gltf->skins_count == 0) return;

    ctx->skins = r3d_zalloc(gltf->skins_count * sizeof(*ctx->skins));

    for (cgltf_size i = 0; i < gltf->skins_count; i++)
    {
        const cgltf_skin* src = &gltf->skins[i];
        r3d_loader_skin_t* dst = &ctx->skins[i];
        *dst = r3d_loader_skin_alloc((int)src->joints_count);
        dst->count = (int)src->joints_count;

        for (int j = 0; j < dst->count; j++)
        {
            float values[16];
            const cgltf_accessor* matrices = src->inverse_bind_matrices;
            bool hasMatrix = matrices && (cgltf_size)j < matrices->count && cgltf_accessor_read_float(matrices, j, values, 16);

            dst->joints[j] = (int)cgltf_node_index(gltf, src->joints[j]);
            dst->invBinds[j] = hasMatrix ? to_matrix(values) : R3D_MATRIX_IDENTITY;
        }
    }
}

// ========================================
// MESHES
// ========================================

static void load_indices(R3D_MeshData* mesh, const cgltf_primitive* primitive)
{
    int count = primitive->indices ? (int)primitive->indices->count : mesh->vertexCount;
    bool isStrip = (primitive->type == cgltf_primitive_type_triangle_strip);
    bool isFan = (primitive->type == cgltf_primitive_type_triangle_fan);

    if (count == 0 || (primitive->indices == NULL && !isStrip && !isFan)) return;

    uint32_t* indices = r3d_zalloc(count * sizeof(uint32_t));
    for (int i = 0; i < count; i++) indices[i] = (uint32_t)i;
    if (primitive->indices) cgltf_accessor_unpack_indices(primitive->indices, indices, sizeof(uint32_t), count);

    // Strips and fans are converted to lists
    if (isStrip || isFan)
    {
        int triangleCount = R3D_MAX(count - 2, 0);
        uint32_t* list = r3d_zalloc(R3D_MAX(3 * triangleCount, 1) * sizeof(uint32_t));
        for (int i = 0; i < triangleCount; i++)
        {
            list[3 * i + 0] = isFan ? indices[0] : indices[i + (i % 2)];
            list[3 * i + 1] = isFan ? indices[i + 1] : indices[i + 1 - (i % 2)];
            list[3 * i + 2] = indices[i + 2];
        }
        r3d_free(indices);
        indices = list;
        count = 3 * triangleCount;
    }

    mesh->indices = indices;
    mesh->indexCount = mesh->indexCapacity = count;
}

static void load_weights(const context_t* ctx, R3D_MeshData* mesh, const cgltf_primitive* primitive, const cgltf_skin* skin)
{
    #define MAX_SETS 2

    const int* skinBones = ctx->skins[cgltf_skin_index(ctx->gltf, skin)].bones;
    const cgltf_accessor* joints[MAX_SETS] = {0};
    float* weights[MAX_SETS] = {0};

    for (int i = 0; i < MAX_SETS; i++)
    {
        joints[i] = cgltf_find_accessor(primitive, cgltf_attribute_type_joints, i);
        weights[i] = read_floats(cgltf_find_accessor(primitive, cgltf_attribute_type_weights, i), 4);
    }

    for (int i = 0; i < mesh->vertexCount; i++)
    {
        int bones[4 * MAX_SETS] = {0};
        float values[4 * MAX_SETS] = {0};
        int count = 0;

        for (int j = 0; j < MAX_SETS; j++)
        {
            cgltf_uint indices[4];
            if (!joints[j] || !weights[j] || !cgltf_accessor_read_uint(joints[j], i, indices, 4)) continue;
            for (int k = 0; k < 4; k++)
            {
                if (indices[k] >= skin->joints_count) continue;
                bones[count] = skinBones[indices[k]];
                values[count++] = weights[j][4 * i + k];
            }
        }

        r3d_loader_set_weights(&mesh->vertices[i], bones, values, count);
    }

    for (int i = 0; i < MAX_SETS; i++) r3d_free(weights[i]);

    #undef MAX_SETS
}

static void load_primitive(context_t* ctx, const cgltf_node* node, const cgltf_primitive* primitive, const char* name)
{
    static const R3D_PrimitiveType types[] = {
        [cgltf_primitive_type_points]         = R3D_PRIMITIVE_POINTS,
        [cgltf_primitive_type_lines]          = R3D_PRIMITIVE_LINES,
        [cgltf_primitive_type_line_loop]      = R3D_PRIMITIVE_LINE_LOOP,
        [cgltf_primitive_type_line_strip]     = R3D_PRIMITIVE_LINE_STRIP,
        [cgltf_primitive_type_triangles]      = R3D_PRIMITIVE_TRIANGLES,
        [cgltf_primitive_type_triangle_strip] = R3D_PRIMITIVE_TRIANGLES,
        [cgltf_primitive_type_triangle_fan]   = R3D_PRIMITIVE_TRIANGLES,
    };

    const cgltf_accessor* positionAccessor = cgltf_find_accessor(primitive, cgltf_attribute_type_position, 0);
    float* positions = read_floats(positionAccessor, 3);
    if (positions == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "glTF: Mesh '%s' ignored, it has no valid positions", name);
        return;
    }

    float* normals = read_floats(cgltf_find_accessor(primitive, cgltf_attribute_type_normal, 0), 3);
    float* tangents = read_floats(cgltf_find_accessor(primitive, cgltf_attribute_type_tangent, 0), 4);
    float* texcoords = read_floats(cgltf_find_accessor(primitive, cgltf_attribute_type_texcoord, 0), 2);
    float* texcoords2 = read_floats(cgltf_find_accessor(primitive, cgltf_attribute_type_texcoord, 1), 2);

    const cgltf_accessor* colorAccessor = cgltf_find_accessor(primitive, cgltf_attribute_type_color, 0);
    int colorComponents = (colorAccessor && colorAccessor->type == cgltf_type_vec4) ? 4 : 3;
    float* colors = read_floats(colorAccessor, colorComponents);

    int vertexCount = (int)positionAccessor->count;
    R3D_MeshData mesh = R3D_LoadMeshData(vertexCount, 0);
    mesh.vertexCount = vertexCount;

    // The specification ignores the transform of the node for skinned meshes
    bool isSkinned = (node->skin != NULL) && cgltf_find_accessor(primitive, cgltf_attribute_type_weights, 0);
    int nodeIndex = (int)cgltf_node_index(ctx->gltf, node);
    Matrix transform = isSkinned ? R3D_MATRIX_IDENTITY : ctx->nodes[nodeIndex].world;
    bool isAttached = (!isSkinned && ctx->skeleton.boneCount > 0);
    int parentBone = isAttached ? r3d_loader_skeleton_attach(&ctx->skeleton, nodeIndex, &transform) : -1;
    bool isTransformed = !r3d_matrix_is_identity(transform);
    Matrix normalMatrix = r3d_matrix_normal(&transform);
    bool isMirrored = isTransformed && (MatrixDeterminant(transform) < 0.0f);

    for (int i = 0; i < vertexCount; i++)
    {
        R3D_Vertex* vertex = &mesh.vertices[i];

        vertex->position = (Vector3) {positions[3 * i], positions[3 * i + 1], positions[3 * i + 2]};
        if (isTransformed) vertex->position = r3d_vector3_transform(vertex->position, &transform);

        if (normals)
        {
            Vector3 normal = {normals[3 * i], normals[3 * i + 1], normals[3 * i + 2]};
            if (isTransformed) normal = r3d_vector3_transform_linear(normal, &normalMatrix);
            R3D_PackNormal(vertex->normal, Vector3Normalize(normal));
        }

        // Tangents are meaningless without their normals
        if (normals && tangents)
        {
            Vector3 tangent = {tangents[4 * i], tangents[4 * i + 1], tangents[4 * i + 2]};
            if (isTransformed) tangent = r3d_vector3_transform_linear(tangent, &transform);
            tangent = Vector3Normalize(tangent);
            float handedness = isMirrored ? -tangents[4 * i + 3] : tangents[4 * i + 3];
            R3D_PackTangent(vertex->tangent, (Vector4) {tangent.x, tangent.y, tangent.z, handedness});
        }

        if (texcoords) R3D_PackTexCoord(vertex->texcoord, (Vector2) {texcoords[2 * i], texcoords[2 * i + 1]});
        if (texcoords2) R3D_PackTexCoord(vertex->texcoord2, (Vector2) {texcoords2[2 * i], texcoords2[2 * i + 1]});

        vertex->color = WHITE;
        if (colors)
        {
            const float* color = &colors[colorComponents * i];
            vertex->color = r3d_loader_linear_color(color[0], color[1], color[2], colorComponents == 4 ? color[3] : 1.0f);
        }

        if (parentBone >= 0)
        {
            vertex->boneIndices[0] = (uint8_t)parentBone;
            vertex->boneWeights[0] = 255;
        }
    }

    load_indices(&mesh, primitive);

    R3D_PrimitiveType type = types[primitive->type];
    if (!normals || !tangents) r3d_loader_generate_tangents(&mesh, type, (const Vector2*)texcoords);

    r3d_free(positions);
    r3d_free(normals);
    r3d_free(tangents);
    r3d_free(texcoords);
    r3d_free(texcoords2);
    r3d_free(colors);

    if (isMirrored && type == R3D_PRIMITIVE_TRIANGLES)
    {
        // Mirroring reverses the winding
        for (int i = 0; i + 2 < mesh.indexCount; i += 3) R3D_SWAP(uint32_t, mesh.indices[i + 1], mesh.indices[i + 2]);
        for (int i = 0; i + 2 < mesh.vertexCount && mesh.indexCount == 0; i += 3) R3D_SWAP(R3D_Vertex, mesh.vertices[i + 1], mesh.vertices[i + 2]);
    }

    if (isSkinned) load_weights(ctx, &mesh, primitive, node->skin);

    int material = primitive->material ? (int)cgltf_material_index(ctx->gltf, primitive->material) : -1;
    R3D_AddModelDataMesh(ctx->model, type, mesh, material, name);
}

static void load_node(context_t* ctx, const cgltf_node* node)
{
    if (node->mesh != NULL)
    {
        char name[sizeof(ctx->model->meshes->name)] = {0};
        r3d_loader_copy_name(name, sizeof(name), node->mesh->name, "mesh", (int)cgltf_mesh_index(ctx->gltf, node->mesh));

        for (cgltf_size i = 0; i < node->mesh->primitives_count; i++)
        {
            load_primitive(ctx, node, &node->mesh->primitives[i], name);
        }
    }

    for (cgltf_size i = 0; i < node->children_count; i++)
    {
        load_node(ctx, node->children[i]);
    }
}

// ========================================
// ANIMATIONS
// ========================================

/* Evaluates the segment after a key, each key being an input tangent, a value and an output tangent */
static void evaluate_spline(float* dst, const float* keys, int components, float t, float duration)
{
    const float* p0 = keys + components;
    const float* m0 = keys + 2 * components;
    const float* m1 = keys + 3 * components;
    const float* p1 = keys + 4 * components;

    float t2 = t * t, t3 = t2 * t;
    for (int i = 0; i < components; i++)
    {
        dst[i] = (2.0f*t3 - 3.0f*t2 + 1.0f) * p0[i] + (t3 - 2.0f*t2 + t) * duration * m0[i]
               + (3.0f*t2 - 2.0f*t3) * p1[i] + (t3 - t2) * duration * m1[i];
    }
}

/* Returns the number of linear keys to add after a key to replace its interpolation */
static int get_added_keys(cgltf_interpolation_type type, float duration)
{
    if (type == cgltf_interpolation_type_step) return 1;
    if (type != cgltf_interpolation_type_cubic_spline) return 0;
    return R3D_CLAMP((int)(duration / SPLINE_SAMPLE_INTERVAL), 0, 1024);
}

static R3D_AnimationTrack load_track(const cgltf_animation_sampler* sampler, int components)
{
    float* times = read_floats(sampler->input, 1);
    float* values = read_floats(sampler->output, components);

    if (times == NULL || values == NULL)
    {
        r3d_free(times);
        r3d_free(values);
        return (R3D_AnimationTrack) {0};
    }

    int keyCount = (int)sampler->input->count;
    int count = keyCount;
    for (int i = 0; i + 1 < keyCount; i++) count += get_added_keys(sampler->interpolation, times[i + 1] - times[i]);

    float* outTimes = r3d_zalloc(count * sizeof(float));
    float* outValues = r3d_zalloc(count * components * sizeof(float));

    bool isSpline = (sampler->interpolation == cgltf_interpolation_type_cubic_spline);
    int stride = isSpline ? 3 * components : components;
    size_t valueSize = components * sizeof(float);

    float* outTime = outTimes;
    float* outValue = outValues;

    for (int i = 0; i < keyCount; i++)
    {
        const float* key = &values[i * stride];
        const float* value = isSpline ? key + components : key;

        *outTime++ = times[i] * TICKS_PER_SECOND;
        memcpy(outValue, value, valueSize);
        outValue += components;
        if (i + 1 >= keyCount) break;

        float duration = times[i + 1] - times[i];
        int added = get_added_keys(sampler->interpolation, duration);

        for (int j = 1; j <= added; j++)
        {
            // Splines are sampled, steps hold their value until the next key
            float t = isSpline ? (float)j / (float)(added + 1) : 1.0f;
            if (isSpline) evaluate_spline(outValue, key, components, t, duration);
            else memcpy(outValue, value, valueSize);

            *outTime++ = isSpline ? (times[i] + t * duration) * TICKS_PER_SECOND : times[i + 1] * TICKS_PER_SECOND;
            outValue += components;
        }
    }

    if (components == 4)
    {
        Quaternion* rotations = (Quaternion*)outValues;
        for (int i = 0; i < count; i++) rotations[i] = r3d_quaternion_normalize_or_id(rotations[i]);
    }

    r3d_free(times);
    r3d_free(values);

    return (R3D_AnimationTrack) {.times = outTimes, .values = outValues, .count = count};
}

static void load_animations(context_t* ctx)
{
    const cgltf_data* gltf = ctx->gltf;
    if (gltf->animations_count == 0 || ctx->skeleton.boneCount == 0) return;

    R3D_AnimationLib* lib = &ctx->model->animLib;
    lib->animations = r3d_zalloc(gltf->animations_count * sizeof(R3D_Animation));

    node_samplers_t* samplers = r3d_zalloc(gltf->nodes_count * sizeof(node_samplers_t));

    for (cgltf_size i = 0; i < gltf->animations_count; i++)
    {
        const cgltf_animation* src = &gltf->animations[i];
        memset(samplers, 0, gltf->nodes_count * sizeof(node_samplers_t));

        for (cgltf_size j = 0; j < src->channels_count; j++)
        {
            const cgltf_animation_channel* channel = &src->channels[j];
            if (channel->target_node == NULL) continue;
            node_samplers_t* target = &samplers[cgltf_node_index(gltf, channel->target_node)];

            switch (channel->target_path)
            {
            case cgltf_animation_path_type_translation: target->translation = channel->sampler; break;
            case cgltf_animation_path_type_rotation:    target->rotation = channel->sampler; break;
            case cgltf_animation_path_type_scale:       target->scale = channel->sampler; break;
            default: break;
            }
        }

        R3D_Animation animation = {.ticksPerSecond = TICKS_PER_SECOND};
        animation.channels = r3d_zalloc(ctx->skeleton.boneCount * sizeof(R3D_AnimationChannel));

        for (int j = 0; j < ctx->skeleton.boneCount; j++)
        {
            const node_samplers_t* source = &samplers[ctx->skeleton.bones[j].node];
            if (!source->translation && !source->rotation && !source->scale) continue;

            R3D_AnimationChannel* channel = &animation.channels[animation.channelCount++];
            channel->boneIndex = j;
            if (source->translation) channel->translation = load_track(source->translation, 3);
            if (source->rotation) channel->rotation = load_track(source->rotation, 4);
            if (source->scale) channel->scale = load_track(source->scale, 3);
        }

        // Only nodes without bone or morph targets are animated
        if (animation.channelCount == 0)
        {
            r3d_free(animation.channels);
            continue;
        }

        r3d_loader_copy_name(animation.name, sizeof(animation.name), src->name, "animation", (int)i);
        lib->animations[lib->count++] = animation;
    }

    r3d_free(samplers);
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_loader_gltf(R3D_ModelData* modelData, const R3D_ModelSource* source, void* userData)
{
    (void)userData;

    cgltf_options options = {.file = {.read = read_file, .release = release_file}};
    cgltf_data* gltf = NULL;

    cgltf_result result = cgltf_parse(&options, source->fileData, source->dataSize, &gltf);
    if (result == cgltf_result_success && !check_extensions(gltf))
    {
        cgltf_free(gltf);
        return false;
    }

    if (result == cgltf_result_success) result = cgltf_load_buffers(&options, gltf, source->fileName);
    if (result == cgltf_result_success) result = cgltf_validate(gltf);
    if (result != cgltf_result_success)
    {
        R3D_TRACELOG(LOG_ERROR, "glTF: %s", get_error_text(result));
        cgltf_free(gltf);
        return false;
    }

    decode_names(gltf);

    context_t ctx = {.model = modelData, .source = source, .gltf = gltf};

    for (cgltf_size i = 0; i < gltf->images_count; i++) load_image(&ctx, &gltf->images[i]);
    for (cgltf_size i = 0; i < gltf->materials_count; i++) load_material(&ctx, &gltf->materials[i], (int)i);

    load_nodes(&ctx);
    load_skins(&ctx);
    ctx.skeleton = r3d_loader_skeleton_build(ctx.nodes, (int)gltf->nodes_count, ctx.skins, (int)gltf->skins_count);

    const cgltf_scene* scene = gltf->scene ? gltf->scene : gltf->scenes;
    if (scene != NULL)
    {
        for (cgltf_size i = 0; i < scene->nodes_count; i++) load_node(&ctx, scene->nodes[i]);
    }
    else
    {
        for (cgltf_size i = 0; i < gltf->nodes_count; i++)
        {
            if (gltf->nodes[i].parent == NULL) load_node(&ctx, &gltf->nodes[i]);
        }
    }

    r3d_loader_skeleton_store(&ctx.skeleton, &modelData->skeleton);
    load_animations(&ctx);

    r3d_loader_skeleton_free(&ctx.skeleton);
    r3d_loader_skin_free(ctx.skins, (int)gltf->skins_count);
    r3d_free(ctx.nodes);
    cgltf_free(gltf);

    return true;
}
