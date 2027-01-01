/* r3d_loader_fbx.c -- Internal R3D FBX loader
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
#include <raymath.h>
#include <string.h>
#include <limits.h>
#include <math.h>

#include "../../common/r3d_helper.h"
#include "../../common/r3d_math.h"

// ========================================
// UFBX
// ========================================

// Static, to avoid conflicts if the program also uses ufbx

#if defined(_MSC_VER)
#   pragma warning(disable: 4505)    //< Unused static functions, reported at the end of the file
#   pragma warning(push, 0)
#elif defined(__GNUC__)
#   pragma GCC diagnostic push
#   pragma GCC diagnostic ignored "-Wall"
#   pragma GCC diagnostic ignored "-Wextra"
#   pragma GCC diagnostic ignored "-Wpedantic"
#   pragma GCC diagnostic ignored "-Wunused-function"
#endif

#define UFBX_STATIC
#define UFBX_NO_SUBDIVISION
#define UFBX_NO_TESSELLATION
#define UFBX_NO_GEOMETRY_CACHE
#define UFBX_NO_SKINNING_EVALUATION
#define UFBX_NO_FORMAT_OBJ

#include <ufbx.h>
#include <ufbx.c>

#if defined(_MSC_VER)
#   pragma warning(pop)
#elif defined(__GNUC__)
#   pragma GCC diagnostic pop
#endif

// ========================================
// CONSTANTS
// ========================================

#define TICKS_PER_SECOND 1000.0f

/* Rate of the linear keys that replace the curves */
#define SAMPLE_RATE 30.0

// ========================================
// INTERNAL STRUCTS
// ========================================

typedef struct {
    R3D_ModelData* model;
    const R3D_ModelSource* source;
    ufbx_scene* scene;
    ufbx_baked_anim** anims;        //< Null for those that failed
    r3d_loader_node_t* nodes;
    float* nodeScales;              //< Scale removed from each node, see load_nodes()
    r3d_loader_skin_t* skins;       //< One per skin deformer, after the one containing all the bones
    r3d_loader_skeleton_t skeleton;
} context_t;

/* Placement of the vertices in the model, or relative to the bone they follow */
typedef struct {
    Matrix transform;
    Matrix normalMatrix;
    float handedness;               //< -1 if mirrored, 1 otherwise
    int bone;                       //< -1 if none
} placement_t;

typedef struct {
    const ufbx_mesh* mesh;
    const ufbx_vertex_vec2* texcoords;      //< Null if none
    const ufbx_vertex_vec2* texcoords2;     //< Null if none
    const ufbx_skin_deformer* skin;
    const int* skinBones;
    placement_t rigid;
    placement_t skinned;
} mesh_source_t;

// ========================================
// HELPER FUNCTIONS
// ========================================

static inline Vector3 to_vector3(ufbx_vec3 v)
{
    return (Vector3) {(float)v.x, (float)v.y, (float)v.z};
}

static inline Quaternion to_quaternion(ufbx_quat q)
{
    return r3d_quaternion_normalize_or_id((Quaternion) {(float)q.x, (float)q.y, (float)q.z, (float)q.w});
}

static inline Matrix to_matrix(const ufbx_matrix* m)
{
    return (Matrix) {
        (float)m->m00, (float)m->m01, (float)m->m02, (float)m->m03,
        (float)m->m10, (float)m->m11, (float)m->m12, (float)m->m13,
        (float)m->m20, (float)m->m21, (float)m->m22, (float)m->m23,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
}

static void log_error(const char* action, const ufbx_error* error)
{
    R3D_TRACELOG(LOG_ERROR, "FBX: %s: %s %s", action, error->description.data, error->info);
}

// ========================================
// IMAGES
// ========================================

/* The paths are often those of another computer, the image is then searched next to the model */
static char* find_image(const context_t* ctx, const ufbx_texture_file* file)
{
    const char* modelPath = ctx->source->fileName;
    ufbx_string original = (file->relative_filename.length > 0) ? file->relative_filename : file->absolute_filename;
    if (modelPath == NULL || original.length == 0) return NULL;

    size_t nameStart = original.length;
    while (nameStart > 0 && original.data[nameStart - 1] != '/' && original.data[nameStart - 1] != '\\') nameStart--;

    char* path = r3d_loader_resolve_path(modelPath, original.data, original.length);
    if (path && FileExists(path)) return path;

    char* sibling = r3d_loader_resolve_path(modelPath, original.data + nameStart, original.length - nameStart);
    if (sibling && FileExists(sibling))
    {
        r3d_free(path);
        return sibling;
    }
    r3d_free(sibling);

    // The missing file is reported by the decoding
    return path;
}

static void load_image(context_t* ctx, const ufbx_texture_file* file)
{
    if (file->content.size > 0 && file->content.size <= INT_MAX)
    {
        const char* name = (file->relative_filename.length > 0) ? file->relative_filename.data : file->absolute_filename.data;
        R3D_AddModelDataImageFromMemory(ctx->model, GetFileExtension(name), file->content.data, (int)file->content.size);
        return;
    }

    char* path = find_image(ctx, file);
    if (path != NULL)
    {
        R3D_AddModelDataImageFile(ctx->model, path);
        r3d_free(path);
        return;
    }

    // Empty image, to keep the same indices as the file
    R3D_AddModelDataImage(ctx->model, (Image) {0});
}

// ========================================
// MATERIALS
// ========================================

/* Returns the texture of a map, the first one if there are several layers */
static const ufbx_texture* get_file_texture(const ufbx_material_map* map)
{
    if (map->texture == NULL || !map->texture_enabled || map->texture->file_textures.count == 0) return NULL;
    const ufbx_texture* texture = map->texture->file_textures.data[0];
    return texture->has_file ? texture : NULL;
}

static R3D_ModelDataTexture get_texture(const context_t* ctx, const ufbx_material_map* map)
{
    R3D_ModelDataTexture result = {.image = -1, .sampler = ctx->source->sampler};

    const ufbx_texture* texture = get_file_texture(map);
    if (texture == NULL) return result;

    result.image = (int)texture->file_index;
    if (texture->wrap_u == UFBX_WRAP_CLAMP) result.sampler.wrapU = TEXTURE_WRAP_CLAMP;
    if (texture->wrap_v == UFBX_WRAP_CLAMP) result.sampler.wrapV = TEXTURE_WRAP_CLAMP;

    return result;
}

static inline float get_factor(const ufbx_material_map* map, float fallback)
{
    return map->has_value ? (float)map->value_real : fallback;
}

static float get_opacity(const ufbx_material_pbr_maps* pbr)
{
    // Transmission is approximated by transparency, legacy materials also use it for that
    const ufbx_vec3 color = pbr->transmission_color.has_value ? pbr->transmission_color.value_vec3 : (ufbx_vec3) {{{1, 1, 1}}};
    float transmission = get_factor(&pbr->transmission_factor, 0.0f) * (float)(color.x + color.y + color.z) / 3.0f;
    float opacity = get_factor(&pbr->opacity, 1.0f) * (1.0f - transmission);

    // Zero is a mistake, some exporters invert it
    return (opacity > 0.001f) ? R3D_SATURATE(opacity) : 1.0f;
}

static void load_material(context_t* ctx, const ufbx_material* src, int index)
{
    char name[sizeof(ctx->model->materials->name)] = {0};
    r3d_loader_copy_name(name, sizeof(name), src->name.data, "material", index);

    R3D_AddModelDataMaterial(ctx->model, ctx->source->material, name);
    R3D_ModelDataMaterial* dst = &ctx->model->materials[index];
    R3D_Material* params = &dst->params;
    const ufbx_material_pbr_maps* pbr = &src->pbr;

    dst->albedo    = get_texture(ctx, &pbr->base_color);
    dst->emission  = get_texture(ctx, &pbr->emission_color);
    dst->normal    = get_texture(ctx, &pbr->normal_map);
    dst->occlusion = get_texture(ctx, &pbr->ambient_occlusion);
    dst->roughness = get_texture(ctx, &pbr->roughness);
    dst->metalness = get_texture(ctx, &pbr->metalness);

    // The texture replaces the color, which is often unrelated
    float opacity = get_opacity(pbr);
    if (dst->albedo.image < 0 && pbr->base_color.has_value)
    {
        Vector3 color = Vector3Scale(to_vector3(pbr->base_color.value_vec3), get_factor(&pbr->base_factor, 1.0f));
        params->albedo.color = r3d_loader_linear_color(color.x, color.y, color.z, opacity);
    }
    else params->albedo.color = r3d_loader_linear_color(1.0f, 1.0f, 1.0f, opacity);

    // Glossiness maps are not supported, but ufbx converts the value
    bool hasRoughness = pbr->roughness.has_value || pbr->glossiness.has_value;
    float roughness = hasRoughness ? (float)pbr->roughness.value_real : 1.0f;
    params->orm.roughness = (dst->roughness.image >= 0) ? 1.0f : roughness;
    params->orm.metalness = (dst->metalness.image >= 0) ? 1.0f : get_factor(&pbr->metalness, 0.0f);

    // The color cannot exceed 1, the rest goes into the energy
    Vector3 emission = (dst->emission.image >= 0) ? Vector3One() : to_vector3(pbr->emission_color.value_vec3);
    float brightest = fmaxf(emission.x, fmaxf(emission.y, emission.z));
    float energy = get_factor(&pbr->emission_factor, 1.0f) * fmaxf(brightest, 1.0f);
    if (brightest > 0.0f && energy > 0.0f)
    {
        emission = Vector3Scale(emission, 1.0f / fmaxf(brightest, 1.0f));
        params->emission.color = r3d_loader_linear_color(emission.x, emission.y, emission.z, 1.0f);
        params->emission.energy = energy;
    }

    const ufbx_texture* opacityTexture = get_file_texture(&pbr->opacity);
    if (opacityTexture == NULL) opacityTexture = get_file_texture(&pbr->transmission_color);
    if (opacityTexture == NULL) opacityTexture = get_file_texture(&pbr->transmission_factor);

    if (opacityTexture != NULL && (int)opacityTexture->file_index == dst->albedo.image)
    {
        // Opacity maps are only supported in the alpha channel of the albedo
        params->transparencyMode = R3D_TRANSPARENCY_HYBRID;
        params->blendMode = R3D_BLEND_ALPHA;
    }
    else if (params->albedo.color.a < 255)
    {
        params->transparencyMode = R3D_TRANSPARENCY_BLEND;
        params->blendMode = R3D_BLEND_ALPHA;
    }

    // R3D has one UV transform per material, without rotation
    const ufbx_texture* baseTexture = get_file_texture(&pbr->base_color);
    if (baseTexture != NULL && baseTexture->has_uv_transform)
    {
        const ufbx_matrix* m = &baseTexture->uv_to_texture;
        if (fabs(m->m01) < 1e-6 && fabs(m->m10) < 1e-6)
        {
            // V goes up in FBX files
            params->uvScale = (Vector2) {(float)m->m00, (float)m->m11};
            params->uvOffset = (Vector2) {(float)m->m03, (float)(1.0 - m->m11 - m->m13)};
        }
    }

    if (src->features.double_sided.enabled) params->cullMode = R3D_CULL_NONE;
    if (src->features.unlit.enabled) params->unlit = true;
}

// ========================================
// SKELETON
// ========================================

/* Exporters often write constant animations */
static bool is_moving(const ufbx_baked_node* baked, const ufbx_node* node)
{
    const ufbx_transform* rest = &node->local_transform;

    for (size_t i = 0; i < baked->translation_keys.count; i++)
    {
        Vector3 delta = Vector3Subtract(to_vector3(baked->translation_keys.data[i].value), to_vector3(rest->translation));
        if (Vector3Length(delta) > 1e-4f) return true;
    }
    for (size_t i = 0; i < baked->rotation_keys.count; i++)
    {
        if (fabs(ufbx_quat_dot(baked->rotation_keys.data[i].value, rest->rotation)) < 1.0 - 1e-7) return true;
    }
    for (size_t i = 0; i < baked->scale_keys.count; i++)
    {
        Vector3 delta = Vector3Subtract(to_vector3(baked->scale_keys.data[i].value), to_vector3(rest->scale));
        if (Vector3Length(delta) > 1e-4f * Vector3Length(to_vector3(rest->scale))) return true;
    }

    return false;
}

/* Returns the nodes that are bones, only those used by the skins if there are too many */
static bool* select_joints(const ufbx_scene* scene)
{
    bool* joints = r3d_zalloc(scene->nodes.count * sizeof(bool));
    size_t count = 0;

    // Bones without skin or animation are useless
    if (scene->skin_deformers.count == 0 && scene->anim_stacks.count == 0) return joints;

    for (size_t i = 0; i < scene->nodes.count; i++)
    {
        joints[i] = (scene->nodes.data[i]->bone != NULL);
        count += joints[i];
    }

    if (count > R3D_LOADER_MAX_BONES && scene->skin_deformers.count > 0)
    {
        memset(joints, 0, scene->nodes.count * sizeof(bool));
    }

    for (size_t i = 0; i < scene->skin_clusters.count; i++)
    {
        const ufbx_node* bone = scene->skin_clusters.data[i]->bone_node;
        if (bone != NULL) joints[bone->typed_id] = true;
    }

    return joints;
}

/*
 * There is often a scale above the skeleton (e.g. 100 with Blender), which would affect everything
 * attached to a bone. It is removed from the bones, without changing the result:
 *   bone' = 1/scale * bone,  invBind' = invBind * scale
 */
static void load_nodes(context_t* ctx, const bool* joints)
{
    const ufbx_scene* scene = ctx->scene;
    ctx->nodes = r3d_zalloc(scene->nodes.count * sizeof(*ctx->nodes));
    ctx->nodeScales = r3d_zalloc(scene->nodes.count * sizeof(*ctx->nodeScales));
    bool* inSkeleton = r3d_zalloc(scene->nodes.count * sizeof(bool));

    // Parents always come first
    for (size_t i = 0; i < scene->nodes.count; i++)
    {
        const ufbx_node* node = scene->nodes.data[i];
        int parent = node->parent ? (int)node->parent->typed_id : -1;
        Matrix local = to_matrix(&node->node_to_parent);
        Matrix world = to_matrix(&node->node_to_world);
        float parentScale = (parent >= 0) ? ctx->nodeScales[parent] : 1.0f;

        // Only the scale of the first bone is removed, the others are relative to it
        inSkeleton[i] = joints[i] || (parent >= 0 && inSkeleton[parent]);
        float scale = cbrtf(fabsf(MatrixDeterminant(world)));
        if (parent >= 0 && inSkeleton[parent]) scale = parentScale;
        if (!(scale > 1e-6f) || fabsf(scale - 1.0f) < 1e-3f) scale = 1.0f;
        ctx->nodeScales[i] = scale;

        Matrix invScale = MatrixScale(1.0f / scale, 1.0f / scale, 1.0f / scale);
        local = MatrixMultiply(invScale, local);
        local = MatrixMultiply(local, MatrixScale(parentScale, parentScale, parentScale));

        ctx->nodes[i] = (r3d_loader_node_t) {
            .name   = node->name.data,
            .local  = local,
            .world  = MatrixMultiply(invScale, world),
            .parent = parent,
        };
    }

    for (size_t i = 0; i < scene->anim_stacks.count; i++)
    {
        const ufbx_baked_anim* anim = ctx->anims[i];
        for (size_t j = 0; anim && j < anim->nodes.count; j++)
        {
            uint32_t node = anim->nodes.data[j].typed_id;
            if (is_moving(&anim->nodes.data[j], scene->nodes.data[node])) ctx->nodes[node].isAnimated = true;
        }
    }

    r3d_free(inSkeleton);
}

/* Returns the transform of a mesh when it was bound to its bones */
static Matrix get_bind_transform(const ufbx_skin_deformer* skin)
{
    const ufbx_skin_cluster* cluster = skin->clusters.data[0];
    ufbx_matrix transform = ufbx_matrix_mul(&cluster->bind_to_world, &cluster->geometry_to_bone);
    return to_matrix(&transform);
}

static void load_skins(context_t* ctx, const bool* joints)
{
    const ufbx_scene* scene = ctx->scene;
    ctx->skins = r3d_zalloc((scene->skin_deformers.count + 1) * sizeof(*ctx->skins));

    // Same order of bones for all the files with this hierarchy, even with only animations
    ctx->skins[0] = r3d_loader_skin_alloc((int)scene->nodes.count);
    for (size_t i = 0; i < scene->nodes.count; i++)
    {
        if (joints[i]) ctx->skins[0].joints[ctx->skins[0].count++] = (int)i;
    }

    for (size_t i = 0; i < scene->skin_deformers.count; i++)
    {
        const ufbx_skin_deformer* src = scene->skin_deformers.data[i];
        r3d_loader_skin_t* dst = &ctx->skins[i + 1];
        *dst = r3d_loader_skin_alloc((int)src->clusters.count);
        if (src->clusters.count == 0) continue;

        // The vertices are already in bind pose
        Matrix invTransform = MatrixInvert(get_bind_transform(src));

        for (size_t j = 0; j < src->clusters.count; j++)
        {
            const ufbx_skin_cluster* cluster = src->clusters.data[j];
            uint32_t node = cluster->bone_node->typed_id;
            float scale = ctx->nodeScales[node];

            Matrix invBind = MatrixMultiply(invTransform, to_matrix(&cluster->geometry_to_bone));
            dst->invBinds[dst->count] = MatrixMultiply(invBind, MatrixScale(scale, scale, scale));
            dst->joints[dst->count++] = (int)node;
        }
    }
}

// ========================================
// MESHES
// ========================================

static placement_t make_placement(Matrix transform, int bone)
{
    return (placement_t) {
        .transform = transform,
        .normalMatrix = r3d_matrix_normal(&transform),
        .handedness = (MatrixDeterminant(transform) < 0.0f) ? -1.0f : 1.0f,
        .bone = bone,
    };
}

/* The first UV set is the one of the albedo texture if specified, the second one is the first of the others */
static void find_texcoords(mesh_source_t* source, const ufbx_material* material)
{
    const ufbx_uv_set_list* sets = &source->mesh->uv_sets;
    const ufbx_texture* texture = material ? get_file_texture(&material->pbr.base_color) : NULL;

    size_t first = 0;
    for (size_t i = 0; texture && i < sets->count; i++)
    {
        if (strcmp(sets->data[i].name.data, texture->uv_set.data) != 0) continue;
        first = i;
        break;
    }

    size_t second = (first == 0) ? 1 : 0;
    source->texcoords = (first < sets->count) ? &sets->data[first].vertex_uv : NULL;
    source->texcoords2 = (second < sets->count) ? &sets->data[second].vertex_uv : NULL;
}

static void load_weights(const mesh_source_t* source, R3D_Vertex* vertex, const ufbx_skin_vertex* influences)
{
    // Already sorted
    int bones[4] = {0};
    float weights[4] = {0};
    int count = (int)R3D_MIN(influences->num_weights, 4);

    for (int i = 0; i < count; i++)
    {
        const ufbx_skin_weight* weight = &source->skin->weights.data[influences->weight_begin + i];
        bones[i] = source->skinBones[weight->cluster_index];
        weights[i] = (float)weight->weight;
    }

    r3d_loader_set_weights(vertex, bones, weights, count);
}

static void load_vertex(const mesh_source_t* source, R3D_Vertex* vertex, Vector2* texcoord, uint32_t index)
{
    const ufbx_mesh* mesh = source->mesh;
    const placement_t* placement = &source->rigid;

    if (source->skin != NULL)
    {
        const ufbx_skin_vertex* influences = &source->skin->vertices.data[mesh->vertex_indices.data[index]];
        if (influences->num_weights > 0)
        {
            placement = &source->skinned;
            load_weights(source, vertex, influences);
        }
    }

    if (placement->bone >= 0)
    {
        vertex->boneIndices[0] = (uint8_t)placement->bone;
        vertex->boneWeights[0] = 255;
    }

    vertex->position = to_vector3(ufbx_get_vertex_vec3(&mesh->vertex_position, index));
    vertex->position = r3d_vector3_transform(vertex->position, &placement->transform);

    if (mesh->vertex_normal.exists)
    {
        Vector3 normal = to_vector3(ufbx_get_vertex_vec3(&mesh->vertex_normal, index));
        normal = Vector3Normalize(r3d_vector3_transform_linear(normal, &placement->normalMatrix));
        R3D_PackNormal(vertex->normal, normal);

        if (mesh->vertex_tangent.exists && mesh->vertex_bitangent.exists)
        {
            Vector3 tangent = to_vector3(ufbx_get_vertex_vec3(&mesh->vertex_tangent, index));
            Vector3 bitangent = to_vector3(ufbx_get_vertex_vec3(&mesh->vertex_bitangent, index));
            tangent = Vector3Normalize(r3d_vector3_transform_linear(tangent, &placement->transform));
            bitangent = r3d_vector3_transform_linear(bitangent, &placement->transform);
            float handedness = (Vector3DotProduct(Vector3CrossProduct(normal, tangent), bitangent) < 0.0f) ? -1.0f : 1.0f;
            R3D_PackTangent(vertex->tangent, (Vector4) {tangent.x, tangent.y, tangent.z, handedness});
        }
    }

    if (source->texcoords != NULL)
    {
        // V goes up in FBX files
        ufbx_vec2 uv = ufbx_get_vertex_vec2(source->texcoords, index);
        *texcoord = (Vector2) {(float)uv.x, (float)(1.0 - uv.y)};
        R3D_PackTexCoord(vertex->texcoord, *texcoord);
    }
    if (source->texcoords2 != NULL)
    {
        ufbx_vec2 uv = ufbx_get_vertex_vec2(source->texcoords2, index);
        R3D_PackTexCoord(vertex->texcoord2, (Vector2) {(float)uv.x, (float)(1.0 - uv.y)});
    }

    // Unlike those of the materials, generally in sRGB
    vertex->color = WHITE;
    if (mesh->vertex_color.exists)
    {
        ufbx_vec4 color = ufbx_get_vertex_vec4(&mesh->vertex_color, index);
        vertex->color = r3d_loader_color((float)color.x, (float)color.y, (float)color.z, (float)color.w);
    }
}

static void load_part(context_t* ctx, const mesh_source_t* source, const ufbx_mesh_part* part, int material, const char* name)
{
    const ufbx_mesh* mesh = source->mesh;
    if (part->num_triangles == 0 || part->num_triangles > INT_MAX / 3) return;

    // One vertex per corner, identical ones are then merged
    size_t cornerCount = 3 * part->num_triangles, corner = 0;
    R3D_Vertex* vertices = r3d_zalloc(cornerCount * sizeof(R3D_Vertex));
    Vector2* texcoords = r3d_zalloc(cornerCount * sizeof(Vector2));
    uint32_t* indices = r3d_zalloc(cornerCount * sizeof(uint32_t));

    size_t triangleSize = 3 * R3D_MAX(mesh->max_face_triangles, 1);
    uint32_t* triangles = r3d_zalloc(triangleSize * sizeof(uint32_t));

    bool isMirrored = (source->skin ? source->skinned : source->rigid).handedness < 0.0f;

    for (size_t i = 0; i < part->num_faces; i++)
    {
        ufbx_face face = mesh->faces.data[part->face_indices.data[i]];
        if (face.num_indices < 3) continue;

        uint32_t count = 3 * ufbx_triangulate_face(triangles, triangleSize, mesh, face);
        for (uint32_t j = 0; j < count && corner < cornerCount; j++, corner++)
        {
            // Mirroring reverses the winding
            uint32_t index = triangles[isMirrored ? j + 2 - 2 * (j % 3) : j];
            load_vertex(source, &vertices[corner], &texcoords[corner], index);
        }
    }

    ufbx_vertex_stream streams[] = {
        {.data = vertices,  .vertex_count = corner, .vertex_size = sizeof(R3D_Vertex)},
        {.data = texcoords, .vertex_count = corner, .vertex_size = sizeof(Vector2)},
    };

    ufbx_error error;
    size_t vertexCount = ufbx_generate_indices(streams, R3D_ARRAY_SIZE(streams), indices, corner, NULL, &error);
    if (error.type == UFBX_ERROR_NONE && vertexCount > 0)
    {
        R3D_MeshData data = R3D_LoadMeshData((int)vertexCount, (int)corner);
        data.vertexCount = data.vertexCapacity;
        data.indexCount = data.indexCapacity;
        memcpy(data.vertices, vertices, vertexCount * sizeof(R3D_Vertex));
        memcpy(data.indices, indices, corner * sizeof(uint32_t));

        bool hasTangents = mesh->vertex_tangent.exists && mesh->vertex_bitangent.exists;
        if (!hasTangents) r3d_loader_generate_tangents(&data, R3D_PRIMITIVE_TRIANGLES, source->texcoords ? texcoords : NULL);

        R3D_AddModelDataMesh(ctx->model, R3D_PRIMITIVE_TRIANGLES, data, material, name);
    }
    else R3D_TRACELOG(LOG_WARNING, "FBX: Mesh '%s' ignored, it is invalid", name);

    r3d_free(vertices);
    r3d_free(texcoords);
    r3d_free(indices);
    r3d_free(triangles);
}

static bool needs_rigid_placement(const ufbx_skin_deformer* skin)
{
    if (skin == NULL) return true;
    for (size_t i = 0; i < skin->vertices.count; i++)
    {
        if (skin->vertices.data[i].num_weights == 0) return true;
    }
    return false;
}

static void load_mesh(context_t* ctx, const ufbx_node* node)
{
    const ufbx_mesh* mesh = node->mesh;
    mesh_source_t source = {.mesh = mesh};

    char name[sizeof(ctx->model->meshes->name)] = {0};
    r3d_loader_copy_name(name, sizeof(name), node->name.data, "mesh", (int)mesh->typed_id);

    if (mesh->skin_deformers.count > 0 && mesh->skin_deformers.data[0]->clusters.count > 0)
    {
        source.skin = mesh->skin_deformers.data[0];
        source.skinBones = ctx->skins[source.skin->typed_id + 1].bones;
        source.skinned = make_placement(get_bind_transform(source.skin), -1);
    }

    // Vertices without weights follow the object
    if (needs_rigid_placement(source.skin))
    {
        Matrix transform = to_matrix(&node->geometry_to_world);
        bool isAttached = (ctx->skeleton.boneCount > 0);
        int bone = isAttached ? r3d_loader_skeleton_attach(&ctx->skeleton, (int)node->typed_id, &transform) : -1;
        source.rigid = make_placement(transform, bone);
    }

    for (size_t i = 0; i < mesh->material_parts.count; i++)
    {
        const ufbx_material* material = (i < node->materials.count) ? node->materials.data[i] : NULL;
        find_texcoords(&source, material);
        load_part(ctx, &source, &mesh->material_parts.data[i], material ? (int)material->typed_id : -1, name);
    }
}

// ========================================
// ANIMATIONS
// ========================================

static void bake_animations(context_t* ctx)
{
    ctx->anims = r3d_zalloc(R3D_MAX(ctx->scene->anim_stacks.count, 1) * sizeof(*ctx->anims));

    ufbx_bake_opts options = {
        .trim_start_time        = true,
        .resample_rate          = SAMPLE_RATE,
        .key_reduction_enabled  = true,
        .key_reduction_rotation = true,
    };

    for (size_t i = 0; i < ctx->scene->anim_stacks.count; i++)
    {
        ufbx_error error;
        ctx->anims[i] = ufbx_bake_anim(ctx->scene, ctx->scene->anim_stacks.data[i]->anim, &options, &error);
        if (ctx->anims[i] == NULL) log_error("Animation ignored", &error);
    }
}

static R3D_AnimationTrack load_vector_track(ufbx_baked_vec3_list keys, float scale)
{
    if (keys.count == 0) return (R3D_AnimationTrack) {0};

    float* times = r3d_zalloc(keys.count * sizeof(float));
    Vector3* values = r3d_zalloc(keys.count * sizeof(Vector3));
    for (size_t i = 0; i < keys.count; i++)
    {
        times[i] = (float)keys.data[i].time * TICKS_PER_SECOND;
        values[i] = Vector3Scale(to_vector3(keys.data[i].value), scale);
    }

    return (R3D_AnimationTrack) {.times = times, .values = values, .count = (int)keys.count};
}

static R3D_AnimationTrack load_rotation_track(ufbx_baked_quat_list keys)
{
    if (keys.count == 0) return (R3D_AnimationTrack) {0};

    float* times = r3d_zalloc(keys.count * sizeof(float));
    Quaternion* values = r3d_zalloc(keys.count * sizeof(Quaternion));
    for (size_t i = 0; i < keys.count; i++)
    {
        times[i] = (float)keys.data[i].time * TICKS_PER_SECOND;
        values[i] = to_quaternion(keys.data[i].value);
    }

    return (R3D_AnimationTrack) {.times = times, .values = values, .count = (int)keys.count};
}

static void load_animations(context_t* ctx)
{
    const ufbx_scene* scene = ctx->scene;
    int boneCount = ctx->skeleton.boneCount;
    if (scene->anim_stacks.count == 0 || boneCount == 0) return;

    R3D_AnimationLib* lib = &ctx->model->animLib;
    lib->animations = r3d_zalloc(scene->anim_stacks.count * sizeof(R3D_Animation));
    const ufbx_baked_node** bakedNodes = r3d_zalloc(scene->nodes.count * sizeof(*bakedNodes));

    for (size_t i = 0; i < scene->anim_stacks.count; i++)
    {
        const ufbx_baked_anim* anim = ctx->anims[i];
        if (anim == NULL) continue;

        memset(bakedNodes, 0, scene->nodes.count * sizeof(*bakedNodes));
        for (size_t j = 0; j < anim->nodes.count; j++) bakedNodes[anim->nodes.data[j].typed_id] = &anim->nodes.data[j];

        R3D_Animation animation = {
            .channels = r3d_zalloc(boneCount * sizeof(R3D_AnimationChannel)),
            .ticksPerSecond = TICKS_PER_SECOND,
            .duration = (float)anim->playback_duration * TICKS_PER_SECOND,
        };

        for (int j = 0; j < boneCount; j++)
        {
            int node = ctx->skeleton.bones[j].node;
            const ufbx_baked_node* baked = bakedNodes[node];
            if (baked == NULL) continue;

            // Scale removed from the bones, see load_nodes()
            int parent = ctx->nodes[node].parent;
            float parentScale = (parent >= 0) ? ctx->nodeScales[parent] : 1.0f;

            animation.channels[animation.channelCount++] = (R3D_AnimationChannel) {
                .translation = load_vector_track(baked->translation_keys, parentScale),
                .rotation    = load_rotation_track(baked->rotation_keys),
                .scale       = load_vector_track(baked->scale_keys, parentScale / ctx->nodeScales[node]),
                .boneIndex   = j,
            };
        }

        // Only nodes without bone or blend shapes are animated
        if (animation.channelCount == 0)
        {
            r3d_free(animation.channels);
            continue;
        }

        r3d_loader_copy_name(animation.name, sizeof(animation.name), scene->anim_stacks.data[i]->name.data, "animation", (int)i);
        lib->animations[lib->count++] = animation;
    }

    r3d_free(bakedNodes);
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_loader_fbx(R3D_ModelData* modelData, const R3D_ModelSource* source, void* userData)
{
    (void)userData;

    // Converted to meters with Y up. The geometry is modified too, to not leave a scale in the nodes
    ufbx_load_opts options = {
        .file_format                = UFBX_FILE_FORMAT_FBX,
        .target_axes                = ufbx_axes_right_handed_y_up,
        .target_unit_meters         = 1.0f,
        .space_conversion           = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY,
        .inherit_mode_handling      = UFBX_INHERIT_MODE_HANDLING_COMPENSATE,
        .handedness_conversion_axis = UFBX_MIRROR_AXIS_X,
        .use_blender_pbr_material   = true,
        .clean_skin_weights         = true,
    };

    ufbx_error error;
    ufbx_scene* scene = ufbx_load_memory(source->fileData, (size_t)source->dataSize, &options, &error);
    if (scene == NULL)
    {
        log_error("Invalid file", &error);
        return false;
    }

    context_t ctx = {.model = modelData, .source = source, .scene = scene};

    for (size_t i = 0; i < scene->texture_files.count; i++) load_image(&ctx, &scene->texture_files.data[i]);
    for (size_t i = 0; i < scene->materials.count; i++) load_material(&ctx, scene->materials.data[i], (int)i);

    // Needed to know which nodes are animated
    bake_animations(&ctx);

    bool* joints = select_joints(scene);
    int skinCount = (int)scene->skin_deformers.count + 1;
    load_nodes(&ctx, joints);
    load_skins(&ctx, joints);
    ctx.skeleton = r3d_loader_skeleton_build(ctx.nodes, (int)scene->nodes.count, ctx.skins, skinCount);

    for (size_t i = 0; i < scene->nodes.count; i++)
    {
        const ufbx_node* node = scene->nodes.data[i];
        if (node->mesh != NULL && node->visible) load_mesh(&ctx, node);
    }

    r3d_loader_skeleton_store(&ctx.skeleton, &modelData->skeleton);
    load_animations(&ctx);

    for (size_t i = 0; i < scene->anim_stacks.count; i++) ufbx_free_baked_anim(ctx.anims[i]);
    r3d_loader_skeleton_free(&ctx.skeleton);
    r3d_loader_skin_free(ctx.skins, skinCount);
    r3d_free(ctx.anims);
    r3d_free(ctx.nodes);
    r3d_free(ctx.nodeScales);
    r3d_free(joints);
    ufbx_free_scene(scene);

    return true;
}
