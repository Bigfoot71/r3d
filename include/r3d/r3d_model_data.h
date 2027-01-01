/* r3d_model_data.h -- R3D Model Data Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODEL_DATA_H
#define R3D_MODEL_DATA_H

#include "./r3d_animation.h"
#include "./r3d_mesh_data.h"
#include "./r3d_platform.h"
#include "./r3d_material.h"
#include "./r3d_skeleton.h"
#include "./r3d_texture.h"
#include <raylib.h>
#include <stdint.h>

/**
 * @defgroup ModelData
 * @{
 */

// ========================================
// ENUMS TYPES
// ========================================

/**
 * @typedef R3D_ImportFlags
 * @brief Flags controlling how model files are imported.
 */
typedef uint32_t R3D_ImportFlags;

/**
 * @brief Generate smooth normals for the meshes without normals, instead of flat ones.
 */
#define R3D_IMPORT_SMOOTH_NORMALS (1 << 0)

// ========================================
// STRUCTS TYPES
// ========================================

/**
 * @brief Mesh of a model stored in CPU memory.
 */
typedef struct R3D_ModelDataMesh {
    R3D_MeshData data;          ///< Vertices and indices.
    R3D_PrimitiveType type;     ///< Type of primitive that constitutes the vertices.
    BoundingBox aabb;           ///< Bounding box in bind pose.
    int material;               ///< Index of the material used by the mesh.
    char name[32];              ///< Mesh name (null-terminated string, can be empty).
} R3D_ModelDataMesh;

/**
 * @brief Image of a model, either decoded or still in its original format.
 *
 * If 'image' is empty, it is decoded from 'fileData' or 'fileName' when the model is uploaded.
 *
 * @see R3D_DecodeModelDataImages
 */
typedef struct R3D_ModelDataImage {
    Image image;                ///< Decoded image (empty if not decoded yet), possibly compressed (see R3D_PixelFormat).
    char* fileName;             ///< Path of the image file (can be NULL).
    unsigned char* fileData;    ///< Content of the image file, still encoded (can be NULL).
    int dataSize;               ///< Size of the encoded data in bytes.
    char fileType[8];           ///< Format of the encoded data (e.g. ".png"), used when it cannot be detected.
} R3D_ModelDataImage;

/**
 * @brief Reference to an image used as a texture by a material.
 */
typedef struct R3D_ModelDataTexture {
    int image;                  ///< Index of the image in the model data, or -1 if none.
    R3D_TextureSampler sampler; ///< Sampling parameters of the texture.
} R3D_ModelDataTexture;

/**
 * @brief Material of a model stored in CPU memory.
 *
 * Occlusion, roughness and metalness can use the same image, or different ones.
 */
typedef struct R3D_ModelDataMaterial {
    R3D_Material params;                ///< Material parameters, whose textures are replaced by the images.
    R3D_ModelDataTexture albedo;        ///< Albedo image.
    R3D_ModelDataTexture emission;      ///< Emission image.
    R3D_ModelDataTexture normal;        ///< Normal map image.
    R3D_ModelDataTexture occlusion;     ///< Occlusion image (red channel).
    R3D_ModelDataTexture roughness;     ///< Roughness image (green channel).
    R3D_ModelDataTexture metalness;     ///< Metalness image (blue channel).
    char name[32];                      ///< Material name (null-terminated string, can be empty).
} R3D_ModelDataMaterial;

/**
 * @brief Complete content of a model file, stored in CPU memory.
 *
 * It can be modified or filled by hand, then uploaded with R3D_LoadModelFromData().
 * All its memory must be allocated with MemAlloc().
 */
typedef struct R3D_ModelData {
    R3D_ModelDataMesh* meshes;          ///< Array of meshes.
    R3D_ModelDataMaterial* materials;   ///< Array of materials.
    R3D_ModelDataImage* images;         ///< Array of images, shared between materials.
    int meshCount;                      ///< Number of meshes.
    int materialCount;                  ///< Number of materials.
    int imageCount;                     ///< Number of images.
    R3D_Skeleton skeleton;              ///< Skeleton, without its GPU texture (zeroed if non-skinned).
    R3D_AnimationLib animLib;           ///< Animations of the skeleton (zeroed if there are none).
} R3D_ModelData;

/**
 * @brief Source given to a model loader.
 */
typedef struct R3D_ModelSource {
    const unsigned char* fileData;      ///< Content of the file.
    int dataSize;                       ///< Size of the content in bytes.
    const char* fileName;               ///< Path of the file, to find external resources (NULL if loaded from memory).
    R3D_ImportFlags flags;              ///< Flags requested by the user.
    R3D_Material material;              ///< Default material, to be used as a base for the materials.
    R3D_TextureSampler sampler;         ///< Default sampler, to be used as a base for the textures. Its wrap modes are REPEAT.
} R3D_ModelSource;

/**
 * @brief Function that loads a model format.
 *
 * It has to fill 'modelData', initially empty, for example with the R3D_AddModelData*() functions.
 * Bones must be stored after their parent, up to 256 of them.
 *
 * What is missing is completed by R3D:
 * - Normals and tangents, if they are zero in all the vertices of a mesh.
 * - Material of the meshes, if their index is invalid.
 * - 'modelBind' and 'invBind' of the skeleton, if they are NULL.
 * - Empty animation tracks, from the bind pose.
 *
 * @warning It can be called from any thread, several times in parallel. It must not use OpenGL, nor the
 *          raylib functions that return a static string, such as TextFormat() or GetDirectoryPath().
 *
 * @param modelData Model data to fill, released by R3D on failure.
 * @param source File to load.
 * @param userData Pointer given to R3D_RegisterModelLoader().
 *
 * @return true on success, false on failure.
 */
typedef bool (*R3D_ModelLoader)(R3D_ModelData* modelData, const R3D_ModelSource* source, void* userData);

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Load the content of a model file into CPU memory.
 *
 * Supports .gltf, .glb, .obj and .fbx, unless disabled when building R3D.
 * Other formats can be added with R3D_RegisterModelLoader().
 *
 * FBX files are converted to meters, with the Y axis up.
 *
 * @param fileName Path to the model file.
 * @param flags Import flags.
 *
 * @return Loaded model data, empty on failure. To be released with R3D_UnloadModelData().
 */
R3DAPI R3D_ModelData R3D_LoadModelData(const char* fileName, R3D_ImportFlags flags);

/**
 * @brief Load the content of a model from a memory buffer.
 *
 * @param fileType Format of the model, as an extension with its dot (e.g. ".glb").
 * @param fileData Content of the model file.
 * @param dataSize Size of the content in bytes.
 * @param flags Import flags.
 *
 * @return Loaded model data, empty on failure. To be released with R3D_UnloadModelData().
 *
 * @note External files (textures, .bin, .mtl) are not supported, the data must be self-contained.
 */
R3DAPI R3D_ModelData R3D_LoadModelDataFromMemory(const char* fileType, const void* fileData, int dataSize, R3D_ImportFlags flags);

/**
 * @brief Release model data. Models created from it remain valid.
 * @param modelData Model data to release.
 */
R3DAPI void R3D_UnloadModelData(R3D_ModelData modelData);

/**
 * @brief Check if model data contains something.
 * @param modelData Model data to check.
 * @return true if it contains at least one mesh, material, bone or animation.
 */
R3DAPI bool R3D_IsModelDataValid(R3D_ModelData modelData);

/**
 * @brief Decode all the images that are not decoded yet, in parallel.
 *
 * Only needed to access their pixels.
 *
 * @param modelData Model data containing the images.
 * @return true if all the images are decoded, false if some of them failed.
 */
R3DAPI bool R3D_DecodeModelDataImages(R3D_ModelData* modelData);

/**
 * @brief Get a mesh by name.
 * @param modelData Model data to search in.
 * @param meshName Name of the mesh.
 * @return Pointer to the mesh, or NULL if not found.
 */
R3DAPI R3D_ModelDataMesh* R3D_GetModelDataMesh(R3D_ModelData modelData, const char* meshName);

/**
 * @brief Add a mesh to model data.
 * @param modelData Model data to modify.
 * @param type Primitive type of the mesh.
 * @param mesh Mesh data, now owned by the model data.
 * @param material Index of the material.
 * @param name Name of the mesh (can be NULL).
 * @return Index of the mesh.
 */
R3DAPI int R3D_AddModelDataMesh(R3D_ModelData* modelData, R3D_PrimitiveType type, R3D_MeshData mesh, int material, const char* name);

/**
 * @brief Add a material without images to model data.
 * @param modelData Model data to modify.
 * @param params Parameters of the material.
 * @param name Name of the material (can be NULL).
 * @return Index of the material.
 */
R3DAPI int R3D_AddModelDataMaterial(R3D_ModelData* modelData, R3D_Material params, const char* name);

/**
 * @brief Add a decoded image to model data.
 * @param modelData Model data to modify.
 * @param image Image, now owned by the model data.
 * @return Index of the image.
 */
R3DAPI int R3D_AddModelDataImage(R3D_ModelData* modelData, Image image);

/**
 * @brief Add an image file to model data. The file is only read when the image is decoded.
 * @param modelData Model data to modify.
 * @param fileName Path to the image file.
 * @return Index of the image.
 */
R3DAPI int R3D_AddModelDataImageFile(R3D_ModelData* modelData, const char* fileName);

/**
 * @brief Add an encoded image to model data.
 * @param modelData Model data to modify.
 * @param fileType Format of the image (e.g. ".png"), used when it cannot be detected. Can be NULL.
 * @param fileData Content of the image file, which is copied.
 * @param dataSize Size of the content in bytes.
 * @return Index of the image.
 */
R3DAPI int R3D_AddModelDataImageFromMemory(R3D_ModelData* modelData, const char* fileType, const void* fileData, int dataSize);

/**
 * @brief Register a loader for a model format.
 *
 * It has priority over the built-in ones. To be called after R3D_Init(), and forgotten by R3D_Close().
 *
 * @param fileExt File extension with its dot (e.g. ".glb", case-insensitive).
 * @param loader Loader function, or NULL to remove the registered one.
 * @param userData Pointer passed to the loader (can be NULL).
 *
 * @return true on success, false if the extension is invalid.
 */
R3DAPI bool R3D_RegisterModelLoader(const char* fileExt, R3D_ModelLoader loader, void* userData);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of ModelData

#endif // R3D_MODEL_DATA_H
