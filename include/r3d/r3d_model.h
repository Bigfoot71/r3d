/* r3d_model.h -- R3D Model Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODEL_H
#define R3D_MODEL_H

#include "./r3d_model_data.h"
#include "./r3d_material.h"
#include "./r3d_skeleton.h"
#include "./r3d_platform.h"
#include "./r3d_mesh.h"

/**
 * @defgroup Model
 * @{
 */

// ========================================
// ALIASES TYPES
// ========================================

/**
 * @brief Fixed-length string type for mesh names.
 *
 * The size can be freely adjusted before compilation.
 */
typedef char R3D_MeshName[32];

// ========================================
// STRUCTS TYPES
// ========================================

/**
 * @brief Represents a complete 3D model with meshes and materials.
 *
 * Contains multiple meshes and their associated materials, along with animation and bounding information.
 */
typedef struct R3D_Model {

    R3D_Mesh* meshes;           ///< Array of meshes composing the model.
    R3D_MeshName* meshNames;    ///< Array of meshes names.

    R3D_Material* materials;    ///< Array of materials used by the model.
    int* meshMaterials;         ///< Array of material indices, one per mesh.

    int meshCount;              ///< Number of meshes.
    int materialCount;          ///< Number of materials.

    BoundingBox aabb;           ///< Axis-Aligned Bounding Box encompassing the whole model.
    R3D_Skeleton skeleton;      ///< Skeleton hierarchy and bind pose used for skinning (NULL if non-skinned).

} R3D_Model;

/**
 * @brief Model being loaded in the background.
 *
 * Its memory is released by R3D_FinishModelTask() or R3D_CancelModelTask().
 */
typedef struct R3D_ModelTask R3D_ModelTask;

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Load a 3D model from a file.
 *
 * Loads the meshes, materials, textures and skeleton of a model.
 * See R3D_LoadModelData() for the supported formats.
 *
 * @param fileName Path to the 3D model file to load.
 *
 * @return Loaded model structure containing meshes and materials.
 */
R3DAPI R3D_Model R3D_LoadModel(const char* fileName);

/**
 * @brief Load a 3D model from a file, with its animations and import flags.
 *
 * The file is only read once, unlike with a separate call to R3D_LoadAnimationLib().
 *
 * @param fileName Path to the 3D model file to load.
 * @param flags Import flags.
 * @param animLib Receives the animations of the model (can be NULL). To be released with R3D_UnloadAnimationLib().
 *
 * @return Loaded model structure containing meshes and materials.
 */
R3DAPI R3D_Model R3D_LoadModelEx(const char* fileName, R3D_ImportFlags flags, R3D_AnimationLib* animLib);

/**
 * @brief Load a 3D model from memory buffer.
 *
 * Loads a 3D model from a memory buffer containing the file data.
 * Useful for loading models from embedded resources or network streams.
 *
 * @param fileType Format of the model, as an extension with its dot (e.g. ".glb").
 * @param fileData Content of the model file.
 * @param dataSize Size of the content in bytes.
 *
 * @return Loaded model structure containing meshes and materials.
 *
 * @note External dependencies (e.g., textures or linked resources) are not supported.
 *       The model data must be fully self-contained. Use embedded formats like .glb to ensure compatibility.
 */
R3DAPI R3D_Model R3D_LoadModelFromMemory(const char* fileType, const void* fileData, int dataSize);

/**
 * @brief Load a 3D model from a memory buffer, with its animations and import flags.
 *
 * Extended version of R3D_LoadModelFromMemory().
 *
 * @param fileType Format of the model, as an extension with its dot (e.g. ".glb").
 * @param fileData Content of the model file.
 * @param dataSize Size of the content in bytes.
 * @param flags Import flags.
 * @param animLib Receives the animations of the model (can be NULL). To be released with R3D_UnloadAnimationLib().
 *
 * @return Loaded model structure containing meshes and materials.
 *
 * @note External dependencies (e.g., textures or linked resources) are not supported.
 *       The model data must be fully self-contained.
 */
R3DAPI R3D_Model R3D_LoadModelFromMemoryEx(const char* fileType, const void* fileData, int dataSize,
                                           R3D_ImportFlags flags, R3D_AnimationLib* animLib);

/**
 * @brief Load a 3D model from model data.
 *
 * Decodes the images that are not decoded yet, then uploads everything to the GPU.
 * The model data is not modified, and can be released or used again afterwards.
 *
 * @param modelData Model data to upload.
 *
 * @return Loaded model structure containing meshes and materials.
 */
R3DAPI R3D_Model R3D_LoadModelFromData(R3D_ModelData modelData);

/**
 * @brief Start loading a model in the background.
 *
 * Several models can be loaded at once. R3D_UpdateModelTasks() must be called until they are done.
 *
 * @code
 * R3D_ModelTask* task = R3D_LoadModelAsync("model.glb", 0);
 *
 * // Every frame
 * R3D_UpdateModelTasks(2.0f);
 * if (task != NULL && R3D_IsModelTaskDone(task))
 * {
 *     model = R3D_FinishModelTask(task, NULL);
 *     task = NULL;
 * }
 * @endcode
 *
 * @param fileName Path to the 3D model file to load.
 * @param flags Import flags.
 *
 * @return Task to be given to R3D_FinishModelTask() or R3D_CancelModelTask(), or NULL on failure.
 */
R3DAPI R3D_ModelTask* R3D_LoadModelAsync(const char* fileName, R3D_ImportFlags flags);

/**
 * @brief Start loading a model in the background from a memory buffer.
 *
 * Same as R3D_LoadModelAsync(). The buffer is copied and can be released immediately.
 *
 * @param fileType Format of the model, as an extension with its dot (e.g. ".glb").
 * @param fileData Content of the model file.
 * @param dataSize Size of the content in bytes.
 * @param flags Import flags.
 *
 * @return Task to be given to R3D_FinishModelTask() or R3D_CancelModelTask(), or NULL on failure.
 */
R3DAPI R3D_ModelTask* R3D_LoadModelFromMemoryAsync(const char* fileType, const void* fileData, int dataSize, R3D_ImportFlags flags);

/**
 * @brief Upload to the GPU what the model tasks have loaded in the background.
 *
 * To be called once per frame while models are being loaded, outside of R3D_Begin() and R3D_End().
 *
 * @param budgetMs Maximum duration in milliseconds. It can be exceeded, since at least one
 *                 mesh or texture is uploaded per call.
 */
R3DAPI void R3D_UpdateModelTasks(float budgetMs);

/**
 * @brief Check if a task is done, either successfully or not.
 * @param task Task to check.
 * @return true if R3D_FinishModelTask() can be called without waiting.
 */
R3DAPI bool R3D_IsModelTaskDone(R3D_ModelTask* task);

/**
 * @brief Get the progress of a task.
 * @param task Task to check.
 * @return Progress between 0 and 1. It stays at 0 while the file is being read.
 */
R3DAPI float R3D_GetModelTaskProgress(R3D_ModelTask* task);

/**
 * @brief Get the model of a task, and release the task.
 *
 * Waits for its end if it is not done yet.
 *
 * @param task Task to finish, no longer valid afterwards.
 * @param animLib Receives the animations of the model (can be NULL). To be released with R3D_UnloadAnimationLib().
 *
 * @return Loaded model, empty on failure.
 */
R3DAPI R3D_Model R3D_FinishModelTask(R3D_ModelTask* task, R3D_AnimationLib* animLib);

/**
 * @brief Abandon a task and release everything it has loaded.
 * @param task Task to cancel, no longer valid afterwards.
 */
R3DAPI void R3D_CancelModelTask(R3D_ModelTask* task);

/**
 * @brief Unload a model and optionally its materials.
 *
 * Frees all memory associated with a model, including its meshes.
 * Materials can be optionally unloaded as well.
 *
 * @param model The model to be unloaded.
 * @param unloadMaterials If true, also unloads all materials associated with the model.
 * Set to false if textures are still being used elsewhere to avoid freeing shared resources.
 */
R3DAPI void R3D_UnloadModel(R3D_Model model, bool unloadMaterials);

/**
 * @brief Returns the index of the mesh with the given name.
 *
 * @param model The model to search in.
 * @param meshName The name of the mesh to look up.
 * @return The mesh index, or -1 if not found.
 */
R3DAPI int R3D_GetModelMeshIndex(R3D_Model model, const char* meshName);

/**
 * @brief Returns a pointer to the mesh with the given name.
 *
 * @param model The model to search in.
 * @param meshName The name of the mesh to look up.
 * @return A pointer to the mesh, or NULL if not found.
 */
R3DAPI R3D_Mesh* R3D_GetModelMesh(R3D_Model model, const char* meshName);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Model

#endif // R3D_MODEL_H
