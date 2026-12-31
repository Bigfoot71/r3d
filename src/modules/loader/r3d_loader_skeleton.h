/* r3d_loader_skeleton.h -- Internal R3D skeleton builder
 *
 * For the formats whose bones are ordinary nodes of the scene.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_LOADER_SKELETON_H
#define R3D_LOADER_SKELETON_H

#include <r3d/r3d_skeleton.h>
#include <stdbool.h>
#include <raylib.h>

// ========================================
// STRUCTS
// ========================================

typedef struct {
    const char* name;           //< Can be null or empty
    Matrix local;
    Matrix world;
    int parent;                 //< -1 if none
    bool isAnimated;
} r3d_loader_node_t;

typedef struct {
    int* joints;                //< Node of each joint
    Matrix* invBinds;           //< Inverse bind matrix of each joint, zero if it has none
    int* bones;                 //< Bone of each joint, set by r3d_loader_skeleton_build()
    int count;
} r3d_loader_skin_t;

/* A node has several bones if the skins use it with different bind matrices */
typedef struct {
    Matrix invBind;
    int node;
    int parent;
} r3d_loader_bone_t;

typedef struct {
    const r3d_loader_node_t* nodes;
    r3d_loader_bone_t* bones;
    int* nodeBones;             //< First bone of each node, -1 if none
    int nodeCount;
    int boneCount;
    int staticBone;             //< Bone of the meshes that do not follow the skeleton, -1 if none
} r3d_loader_skeleton_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Allocates a skin for up to 'capacity' joints, its count is zero */
r3d_loader_skin_t r3d_loader_skin_alloc(int capacity);

/* Releases an array of skins and their content */
void r3d_loader_skin_free(r3d_loader_skin_t* skins, int count);

/* Creates the bones required by the skins, 'nodes' must remain valid as long as the builder is used */
r3d_loader_skeleton_t r3d_loader_skeleton_build(const r3d_loader_node_t* nodes, int nodeCount, r3d_loader_skin_t* skins, int skinCount);

/*
 * Returns the bone followed by a mesh without weights (e.g. a weapon in a hand).
 * 'transform' is the one of the mesh in the model, it becomes relative to the bind pose of this bone.
 */
int r3d_loader_skeleton_attach(r3d_loader_skeleton_t* builder, int node, Matrix* transform);

/* Writes the final skeleton. To be called after the meshes, which can require an additional bone */
void r3d_loader_skeleton_store(const r3d_loader_skeleton_t* builder, R3D_Skeleton* skeleton);

void r3d_loader_skeleton_free(r3d_loader_skeleton_t* builder);

#endif // R3D_LOADER_SKELETON_H
