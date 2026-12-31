/* r3d_loader_process.c -- Internal R3D processing of loaded models
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_loader_process.h"

#include <r3d_config.h>
#include <raymath.h>
#include <string.h>
#include <float.h>

#include "../../common/r3d_helper.h"
#include "../../common/r3d_hash.h"
#include "../../common/r3d_math.h"

// ========================================
// SKELETON AND ANIMATIONS
// ========================================

static bool validate_skeleton(const R3D_Skeleton* skeleton)
{
    if (skeleton->boneCount == 0) return true;

    if (skeleton->boneCount < 0 || skeleton->boneCount > R3D_LOADER_MAX_BONES)
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid skeleton: %d bones, up to %d are supported", skeleton->boneCount, R3D_LOADER_MAX_BONES);
        return false;
    }

    if (skeleton->bones == NULL || skeleton->localBind == NULL)
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid skeleton: missing bones or local bind pose");
        return false;
    }

    for (int i = 0; i < skeleton->boneCount; i++)
    {
        if (skeleton->bones[i].parent >= i || skeleton->bones[i].parent < -1)
        {
            R3D_TRACELOG(LOG_ERROR, "Invalid skeleton: bone %d must be stored after its parent", i);
            return false;
        }
    }

    return true;
}

static void process_skeleton(R3D_Skeleton* skeleton)
{
    static const Matrix ZERO = {0};

    int count = skeleton->boneCount;
    if (count == 0) return;

    if (memcmp(&skeleton->rootBind, &ZERO, sizeof(Matrix)) == 0)
    {
        skeleton->rootBind = R3D_MATRIX_IDENTITY;
    }

    if (skeleton->modelBind == NULL)
    {
        skeleton->modelBind = r3d_zalloc(count * sizeof(Matrix));
        for (int i = 0; i < count; i++)
        {
            int parent = skeleton->bones[i].parent;
            Matrix parentBind = (parent >= 0) ? skeleton->modelBind[parent] : skeleton->rootBind;
            skeleton->modelBind[i] = MatrixMultiply(skeleton->localBind[i], parentBind);
        }
    }

    if (skeleton->invBind == NULL)
    {
        skeleton->invBind = r3d_zalloc(count * sizeof(Matrix));
        for (int i = 0; i < count; i++) skeleton->invBind[i] = MatrixInvert(skeleton->modelBind[i]);
    }
}

/* Without key, a track would be evaluated as an identity transform instead of the bind pose */
static void fill_track(R3D_AnimationTrack* track, const void* value, size_t valueSize)
{
    if (track->count > 0) return;

    r3d_free((void*)track->times);
    r3d_free((void*)track->values);

    void* values = r3d_zalloc(valueSize);
    memcpy(values, value, valueSize);

    track->times = r3d_zalloc(sizeof(float));
    track->values = values;
    track->count = 1;
}

static bool process_animation(R3D_Animation* animation, const R3D_Skeleton* skeleton)
{
    float duration = 0.0f;

    for (int i = 0; i < animation->channelCount; i++)
    {
        R3D_AnimationChannel* channel = &animation->channels[i];
        if (channel->boneIndex < 0 || channel->boneIndex >= skeleton->boneCount)
        {
            R3D_TRACELOG(LOG_ERROR, "Invalid animation '%s': unknown bone %d", animation->name, channel->boneIndex);
            return false;
        }

        Vector3 translation, scale;
        Quaternion rotation;
        MatrixDecompose(skeleton->localBind[channel->boneIndex], &translation, &rotation, &scale);

        fill_track(&channel->translation, &translation, sizeof(translation));
        fill_track(&channel->rotation, &rotation, sizeof(rotation));
        fill_track(&channel->scale, &scale, sizeof(scale));

        const R3D_AnimationTrack* tracks[] = {&channel->translation, &channel->rotation, &channel->scale};
        for (int j = 0; j < (int)R3D_ARRAY_SIZE(tracks); j++)
        {
            duration = fmaxf(duration, tracks[j]->times[tracks[j]->count - 1]);
        }
    }

    animation->boneCount = skeleton->boneCount;
    if (animation->duration <= 0.0f) animation->duration = duration;
    if (animation->ticksPerSecond <= 0.0f) animation->ticksPerSecond = 1.0f;

    return true;
}

// ========================================
// MESH PROCESSING
// ========================================

static bool are_indices_valid(const R3D_MeshData* mesh)
{
    for (int i = 0; i < mesh->indexCount; i++)
    {
        if (mesh->indices[i] >= (uint32_t)mesh->vertexCount) return false;
    }
    return true;
}

static bool validate_mesh(const R3D_ModelDataMesh* mesh, int boneCount)
{
    const R3D_MeshData* data = &mesh->data;

    if (!R3D_IsMeshDataValid(*data) || (data->indexCount > 0 && data->indices == NULL))
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid mesh '%s': no vertices or indices", mesh->name);
        return false;
    }

    if (!are_indices_valid(data))
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid mesh '%s': index out of range", mesh->name);
        return false;
    }

    if (boneCount == 0) return true;

    for (int i = 0; i < data->vertexCount; i++)
    {
        const R3D_Vertex* vertex = &data->vertices[i];
        for (int j = 0; j < 4; j++)
        {
            if (vertex->boneWeights[j] > 0 && vertex->boneIndices[j] >= boneCount)
            {
                R3D_TRACELOG(LOG_ERROR, "Invalid mesh '%s': unknown bone %d", mesh->name, vertex->boneIndices[j]);
                return false;
            }
        }
    }

    return true;
}

static inline bool has_normal(const R3D_Vertex* vertex)
{
    return vertex->normal[0] != 0 || vertex->normal[1] != 0 || vertex->normal[2] != 0;
}

static inline bool has_tangent(const R3D_Vertex* vertex)
{
    return vertex->tangent[0] != 0 || vertex->tangent[1] != 0 || vertex->tangent[2] != 0;
}

static inline uint32_t get_index(const R3D_MeshData* mesh, int i)
{
    return (mesh->indexCount > 0) ? mesh->indices[i] : (uint32_t)i;
}

static inline bool is_same_position(Vector3 a, Vector3 b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

/* Each triangle gets its own vertices, the mesh is no longer indexed */
static void generate_flat_normals(R3D_MeshData* mesh)
{
    int count = (mesh->indexCount > 0) ? mesh->indexCount : mesh->vertexCount;
    count -= count % 3;
    if (count == 0) return;

    R3D_Vertex* vertices = r3d_zalloc(count * sizeof(*vertices));

    for (int i = 0; i < count; i += 3)
    {
        for (int j = 0; j < 3; j++) vertices[i + j] = mesh->vertices[get_index(mesh, i + j)];

        Vector3 edge1 = Vector3Subtract(vertices[i + 1].position, vertices[i].position);
        Vector3 edge2 = Vector3Subtract(vertices[i + 2].position, vertices[i].position);
        Vector3 normal = Vector3Normalize(Vector3CrossProduct(edge1, edge2));

        for (int j = 0; j < 3; j++) R3D_PackNormal(vertices[i + j].normal, normal);
    }

    r3d_free(mesh->vertices);
    r3d_free(mesh->indices);

    *mesh = (R3D_MeshData) {.vertices = vertices, .vertexCapacity = count, .vertexCount = count};
}

/* Vertices at the same position share their normal, existing normals are kept */
static void generate_smooth_normals(R3D_MeshData* mesh)
{
    int vertexCount = mesh->vertexCount;
    int tableSize = r3d_next_power_of_two(vertexCount) * 2;

    Vector3* normals = r3d_zalloc(vertexCount * sizeof(Vector3));
    int* shared = r3d_zalloc(vertexCount * sizeof(int));    // First vertex at the same position
    int* table = r3d_zalloc(tableSize * sizeof(int));       // Vertex index + 1, zero if empty

    for (int i = 0; i < vertexCount; i++)
    {
        // Turns negative zeros into positive ones, which have another hash
        Vector3 position = Vector3AddValue(mesh->vertices[i].position, 0.0f);
        uint32_t slot = r3d_hash_fnv1a_32(&position, sizeof(position)) & (tableSize - 1);

        while (table[slot] != 0 && !is_same_position(mesh->vertices[table[slot] - 1].position, position))
        {
            slot = (slot + 1) & (tableSize - 1);
        }

        if (table[slot] == 0) table[slot] = i + 1;
        shared[i] = table[slot] - 1;
    }

    int count = (mesh->indexCount > 0) ? mesh->indexCount : vertexCount;
    for (int i = 0; i + 2 < count; i += 3)
    {
        int v[3];
        Vector3 p[3];
        for (int j = 0; j < 3; j++)
        {
            v[j] = shared[get_index(mesh, i + j)];
            p[j] = mesh->vertices[v[j]].position;
        }

        Vector3 normal = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(p[1], p[0]), Vector3Subtract(p[2], p[0])));

        // The weighting by the angle makes it independent of the triangulation
        for (int j = 0; j < 3; j++)
        {
            float angle = Vector3Angle(Vector3Subtract(p[(j + 1) % 3], p[j]), Vector3Subtract(p[(j + 2) % 3], p[j]));
            normals[v[j]] = Vector3Add(normals[v[j]], Vector3Scale(normal, angle));
        }
    }

    for (int i = 0; i < vertexCount; i++)
    {
        if (has_normal(&mesh->vertices[i])) continue;
        Vector3 normal = r3d_vector3_normalize_or(normals[shared[i]], (Vector3) {0.0f, 1.0f, 0.0f});
        R3D_PackNormal(mesh->vertices[i].normal, normal);
    }

    r3d_free(normals);
    r3d_free(shared);
    r3d_free(table);
}

static void normalize_weights(R3D_Vertex* vertex)
{
    int sum = 0, largest = 0;
    for (int i = 0; i < 4; i++)
    {
        sum += vertex->boneWeights[i];
        if (vertex->boneWeights[i] > vertex->boneWeights[largest]) largest = i;
    }

    if (sum == 255) return;

    if (sum == 0)
    {
        vertex->boneWeights[0] = 255;
        return;
    }

    int newSum = 0;
    for (int i = 0; i < 4; i++)
    {
        vertex->boneWeights[i] = (uint8_t)((vertex->boneWeights[i] * 255 + sum / 2) / sum);
        newSum += vertex->boneWeights[i];
    }

    // Compensates the rounding
    vertex->boneWeights[largest] = (uint8_t)(vertex->boneWeights[largest] + 255 - newSum);
}

static Vector3 skin_position(const R3D_Vertex* vertex, const Matrix* matrices)
{
    Vector3 position = {0};
    bool isWeighted = false;

    for (int i = 0; i < 4; i++)
    {
        if (vertex->boneWeights[i] == 0) continue;
        Vector3 transformed = r3d_vector3_transform(vertex->position, &matrices[vertex->boneIndices[i]]);
        position = Vector3Add(position, Vector3Scale(transformed, vertex->boneWeights[i] / 255.0f));
        isWeighted = true;
    }

    return isWeighted ? position : vertex->position;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_loader_process_model(R3D_ModelData* data, const R3D_Material* defaultMaterial)
{
    if (!R3D_IsModelDataValid(*data))
    {
        R3D_TRACELOG(LOG_ERROR, "The model does not contain anything supported");
        return false;
    }

    if (!validate_skeleton(&data->skeleton)) return false;
    process_skeleton(&data->skeleton);

    for (int i = 0; i < data->animLib.count; i++)
    {
        if (!process_animation(&data->animLib.animations[i], &data->skeleton)) return false;
    }

    R3D_AnimationLib* animLib = &data->animLib;
    if (animLib->count == 0)
    {
        r3d_free(animLib->animations);
        animLib->animations = NULL;
    }

    // Meshes need a material to be drawn
    int fallback = -1;
    for (int i = 0; i < data->meshCount; i++)
    {
        int* material = &data->meshes[i].material;
        if (*material >= 0 && *material < data->materialCount) continue;
        if (fallback < 0) fallback = R3D_AddModelDataMaterial(data, *defaultMaterial, "default");
        *material = fallback;
    }

    for (int i = 0; i < data->meshCount; i++)
    {
        if (!validate_mesh(&data->meshes[i], data->skeleton.boneCount)) return false;
    }

    return true;
}

bool r3d_loader_validate_model(const R3D_ModelData* data)
{
    if (!validate_skeleton(&data->skeleton)) return false;

    if (data->skeleton.boneCount > 0 && (data->skeleton.modelBind == NULL || data->skeleton.invBind == NULL))
    {
        R3D_TRACELOG(LOG_ERROR, "Invalid skeleton: missing bind pose");
        return false;
    }

    for (int i = 0; i < data->meshCount; i++)
    {
        if (!validate_mesh(&data->meshes[i], data->skeleton.boneCount)) return false;

        if (data->meshes[i].material < 0 || data->meshes[i].material >= data->materialCount)
        {
            R3D_TRACELOG(LOG_ERROR, "Invalid mesh '%s': unknown material %d", data->meshes[i].name, data->meshes[i].material);
            return false;
        }
    }

    return true;
}

void r3d_loader_process_mesh(R3D_MeshData* mesh, R3D_PrimitiveType type, R3D_ImportFlags flags)
{
    int normalCount = 0, tangentCount = 0;
    for (int i = 0; i < mesh->vertexCount; i++)
    {
        normalCount += has_normal(&mesh->vertices[i]);
        tangentCount += has_tangent(&mesh->vertices[i]);
    }

    if (normalCount < mesh->vertexCount)
    {
        if (type != R3D_PRIMITIVE_TRIANGLES) R3D_GenMeshDataNormals(mesh, type);
        else if (normalCount > 0 || R3D_BIT_ANY(flags, R3D_IMPORT_SMOOTH_NORMALS)) generate_smooth_normals(mesh);
        else generate_flat_normals(mesh);
    }

    if (tangentCount == 0) R3D_GenMeshDataTangents(mesh, type);

    for (int i = 0; i < mesh->vertexCount; i++) normalize_weights(&mesh->vertices[i]);
}

void r3d_loader_generate_tangents(R3D_MeshData* mesh, R3D_PrimitiveType type, const Vector2* texcoords)
{
    if (texcoords == NULL || !are_indices_valid(mesh)) return;

    for (int i = 0; i < mesh->vertexCount; i++)
    {
        if (!has_normal(&mesh->vertices[i])) return;
    }

    R3D_GenMeshDataTangentsEx(mesh, type, texcoords);
}

BoundingBox r3d_loader_compute_bounds(const R3D_MeshData* mesh, const R3D_Skeleton* skeleton)
{
    if (skeleton->boneCount == 0) return R3D_CalculateMeshDataBoundingBox(*mesh);

    Matrix matrices[R3D_LOADER_MAX_BONES];
    for (int i = 0; i < skeleton->boneCount; i++)
    {
        matrices[i] = MatrixMultiply(skeleton->invBind[i], skeleton->modelBind[i]);
    }

    BoundingBox bounds = {
        .min = {+FLT_MAX, +FLT_MAX, +FLT_MAX},
        .max = {-FLT_MAX, -FLT_MAX, -FLT_MAX},
    };

    for (int i = 0; i < mesh->vertexCount; i++)
    {
        Vector3 position = skin_position(&mesh->vertices[i], matrices);
        bounds.min = Vector3Min(bounds.min, position);
        bounds.max = Vector3Max(bounds.max, position);
    }

    return bounds;
}
