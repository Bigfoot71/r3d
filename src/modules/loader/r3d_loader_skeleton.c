/* r3d_loader_skeleton.c -- Internal R3D skeleton builder
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_loader_skeleton.h"
#include "./r3d_loader_utils.h"

#include <raymath.h>
#include <string.h>
#include <math.h>

#include "../../common/r3d_helper.h"
#include "../../common/r3d_math.h"

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static inline bool is_undefined(const Matrix* matrix)
{
    static const Matrix UNDEFINED = {0};
    return memcmp(matrix, &UNDEFINED, sizeof(Matrix)) == 0;
}

/* Matrices computed separately for each skin can slightly differ */
static bool is_same_matrix(const Matrix* a, const Matrix* b)
{
    float16 va = MatrixToFloatV(*a), vb = MatrixToFloatV(*b);

    float largest = 0.0f;
    for (int i = 0; i < 16; i++) largest = fmaxf(largest, fabsf(va.v[i]));
    for (int i = 0; i < 16; i++)
    {
        if (!(fabsf(va.v[i] - vb.v[i]) <= 1e-5f * largest)) return false;
    }

    return true;
}

/*
 * Returns the nodes that need a bone: the joints of the skins, plus
 * - Those between two joints.
 * - Those above the joints, up to the highest one that is animated.
 * - All those above the joints, if the root bones do not have the same parent.
 */
static bool* select_nodes(const r3d_loader_node_t* nodes, int nodeCount, const r3d_loader_skin_t* skins, int skinCount)
{
    bool* selected = r3d_zalloc(nodeCount * sizeof(bool));
    bool* wanted = r3d_zalloc(nodeCount * sizeof(bool));

    for (int i = 0; i < nodeCount; i++) wanted[i] = nodes[i].isAnimated;

    for (int i = 0; i < skinCount; i++)
    {
        for (int j = 0; j < skins[i].count; j++)
        {
            selected[skins[i].joints[j]] = true;
            wanted[skins[i].joints[j]] = true;
        }
    }

    int rootParent = -1;
    bool hasRoot = false, sameParent = true;

    for (int i = 0; i < skinCount; i++)
    {
        for (int j = 0; j < skins[i].count; j++)
        {
            int joint = skins[i].joints[j];
            int highest = joint;
            for (int node = nodes[joint].parent; node >= 0; node = nodes[node].parent)
            {
                if (wanted[node]) highest = node;
            }
            for (int node = joint; node != highest; node = nodes[node].parent) selected[node] = true;
            selected[highest] = true;

            if (hasRoot && nodes[highest].parent != rootParent) sameParent = false;
            rootParent = nodes[highest].parent;
            hasRoot = true;
        }
    }

    for (int i = 0; i < skinCount && !sameParent; i++)
    {
        for (int j = 0; j < skins[i].count; j++)
        {
            for (int node = skins[i].joints[j]; node >= 0; node = nodes[node].parent) selected[node] = true;
        }
    }

    r3d_free(wanted);

    return selected;
}

static int add_bone(r3d_loader_skeleton_t* builder, int node, Matrix invBind, int parent)
{
    builder->bones = r3d_realloc(builder->bones, (builder->boneCount + 1) * sizeof(*builder->bones));
    builder->bones[builder->boneCount] = (r3d_loader_bone_t) {.invBind = invBind, .node = node, .parent = parent};
    return builder->boneCount++;
}

/* Returns the first bone of a node, created if needed with those above */
static int require_node_bone(r3d_loader_skeleton_t* builder, int node, const bool* selected)
{
    if (builder->nodeBones[node] >= 0) return builder->nodeBones[node];

    int parent = -1;
    int parentNode = builder->nodes[node].parent;
    if (parentNode >= 0 && selected[parentNode]) parent = require_node_bone(builder, parentNode, selected);

    // The bind matrix is set later
    int bone = add_bone(builder, node, (Matrix) {0}, parent);
    builder->nodeBones[node] = bone;

    return bone;
}

static int require_joint_bone(r3d_loader_skeleton_t* builder, int node, Matrix invBind, const bool* selected)
{
    int first = require_node_bone(builder, node, selected);
    if (is_undefined(&builder->bones[first].invBind)) builder->bones[first].invBind = invBind;

    for (int i = first; i < builder->boneCount; i++)
    {
        if (builder->bones[i].node == node && is_same_matrix(&builder->bones[i].invBind, &invBind)) return i;
    }

    return add_bone(builder, node, invBind, builder->bones[first].parent);
}

// ========================================
// MODULE FUNCTIONS
// ========================================

r3d_loader_skin_t r3d_loader_skin_alloc(int capacity)
{
    capacity = R3D_MAX(capacity, 1);
    return (r3d_loader_skin_t) {
        .joints   = r3d_zalloc(capacity * sizeof(int)),
        .invBinds = r3d_zalloc(capacity * sizeof(Matrix)),
        .bones    = r3d_zalloc(capacity * sizeof(int)),
    };
}

void r3d_loader_skin_free(r3d_loader_skin_t* skins, int count)
{
    for (int i = 0; i < count; i++)
    {
        r3d_free(skins[i].joints);
        r3d_free(skins[i].invBinds);
        r3d_free(skins[i].bones);
    }
    r3d_free(skins);
}

r3d_loader_skeleton_t r3d_loader_skeleton_build(const r3d_loader_node_t* nodes, int nodeCount, r3d_loader_skin_t* skins, int skinCount)
{
    r3d_loader_skeleton_t builder = {.nodes = nodes, .nodeCount = nodeCount, .staticBone = -1};
    if (nodeCount == 0) return builder;

    builder.nodeBones = r3d_zalloc(nodeCount * sizeof(int));
    for (int i = 0; i < nodeCount; i++) builder.nodeBones[i] = -1;
    if (skinCount == 0) return builder;

    bool* selected = select_nodes(nodes, nodeCount, skins, skinCount);

    // The order of the joints is kept, except that parents come first
    for (int i = 0; i < skinCount; i++)
    {
        for (int j = 0; j < skins[i].count; j++)
        {
            skins[i].bones[j] = require_joint_bone(&builder, skins[i].joints[j], skins[i].invBinds[j], selected);
        }
    }

    // Bones that are not joints, meshes can be attached to them
    for (int i = 0; i < builder.boneCount; i++)
    {
        r3d_loader_bone_t* bone = &builder.bones[i];
        if (is_undefined(&bone->invBind)) bone->invBind = MatrixInvert(nodes[bone->node].world);
    }

    r3d_free(selected);

    return builder;
}

int r3d_loader_skeleton_attach(r3d_loader_skeleton_t* builder, int node, Matrix* transform)
{
    for (; node >= 0; node = builder->nodes[node].parent)
    {
        int bone = builder->nodeBones[node];
        if (bone < 0) continue;

        // The bind pose can be different from the pose of the nodes
        Matrix bind = MatrixMultiply(builder->bones[bone].invBind, builder->nodes[node].world);
        *transform = MatrixMultiply(*transform, MatrixInvert(bind));
        return bone;
    }

    if (builder->staticBone < 0) builder->staticBone = builder->boneCount;

    return builder->staticBone;
}

void r3d_loader_skeleton_store(const r3d_loader_skeleton_t* builder, R3D_Skeleton* skeleton)
{
    int count = builder->boneCount + (builder->staticBone >= 0);
    if (count == 0) return;

    skeleton->boneCount = count;
    skeleton->bones     = r3d_zalloc(count * sizeof(R3D_BoneInfo));
    skeleton->localBind = r3d_zalloc(count * sizeof(Matrix));
    skeleton->modelBind = r3d_zalloc(count * sizeof(Matrix));
    skeleton->invBind   = r3d_zalloc(count * sizeof(Matrix));
    skeleton->rootBind  = R3D_MATRIX_IDENTITY;

    // All the root bones have the same parent
    int rootParent = (builder->boneCount > 0) ? builder->nodes[builder->bones[0].node].parent : -1;
    if (rootParent >= 0) skeleton->rootBind = builder->nodes[rootParent].world;

    for (int i = 0; i < builder->boneCount; i++)
    {
        const r3d_loader_bone_t* bone = &builder->bones[i];
        const r3d_loader_node_t* node = &builder->nodes[bone->node];
        r3d_loader_copy_name(skeleton->bones[i].name, sizeof(skeleton->bones[i].name), node->name, "bone", bone->node);
        skeleton->bones[i].parent = bone->parent;
        skeleton->localBind[i] = node->local;
        skeleton->modelBind[i] = node->world;
        skeleton->invBind[i]   = bone->invBind;
    }

    if (builder->staticBone >= 0)
    {
        // Cancels the root transform, so that this bone never moves
        int bone = builder->staticBone;
        r3d_string_copy(skeleton->bones[bone].name, sizeof(skeleton->bones[bone].name), "static", strlen("static"));
        skeleton->bones[bone].parent = -1;
        skeleton->localBind[bone] = MatrixInvert(skeleton->rootBind);
        skeleton->modelBind[bone] = R3D_MATRIX_IDENTITY;
        skeleton->invBind[bone]   = R3D_MATRIX_IDENTITY;
    }
}

void r3d_loader_skeleton_free(r3d_loader_skeleton_t* builder)
{
    r3d_free(builder->bones);
    r3d_free(builder->nodeBones);
    *builder = (r3d_loader_skeleton_t) {0};
}
