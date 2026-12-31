/* r3d_loader.h -- Internal R3D loader module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_LOADER_H
#define R3D_MODULE_LOADER_H

#include <r3d/r3d_model_data.h>
#include <r3d/r3d_model.h>
#include <stdbool.h>

// ========================================
// MODULE ENUMS
// ========================================

typedef enum {
    R3D_LOADER_MODEL,       //< The whole model
    R3D_LOADER_MATERIALS    //< Only the materials and their textures
} r3d_loader_target_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/*
 * Module init (called once during R3D_Init)
 * The workers must be started before.
 */
bool r3d_loader_init(void);

/*
 * Module deinit, destroys the remaining tasks and forgets the user loaders (called once during R3D_Close)
 * The workers must be stopped before.
 */
void r3d_loader_quit(void);

/* Registers a user loader for a file extension with its dot, or removes it if the function is null */
bool r3d_loader_register(const char* fileExt, R3D_ModelLoader function, void* userData);

/*
 * Loads the content of a model into CPU memory, the data is empty on failure.
 * Without processing, the meshes are left as they are in the file.
 */
bool r3d_loader_load(R3D_ModelData* modelData, const char* fileName, R3D_ImportFlags flags, bool processMeshes);
bool r3d_loader_load_from_memory(R3D_ModelData* modelData, const char* fileType, const void* fileData, int dataSize,
                                 R3D_ImportFlags flags, bool processMeshes);

/* Decodes all the images in place, returns false if some of them failed */
bool r3d_loader_decode_images(R3D_ModelData* modelData);

/* Starts loading a file. Urgent tasks are processed before the others */
R3D_ModelTask* r3d_loader_start(const char* fileName, R3D_ImportFlags flags, r3d_loader_target_t target, bool urgent);

/*
 * Starts loading a memory buffer.
 * 'copyData' must be true if the buffer can be released before the end of the task.
 */
R3D_ModelTask* r3d_loader_start_from_memory(const char* fileType, const void* fileData, int dataSize, bool copyData,
                                            R3D_ImportFlags flags, r3d_loader_target_t target, bool urgent);

/* Starts loading from model data, which is not modified and must remain valid during the task */
R3D_ModelTask* r3d_loader_start_from_data(const R3D_ModelData* data, r3d_loader_target_t target);

/* Uploads what is ready until the budget is exceeded, at least one element */
void r3d_loader_update(double budgetSeconds);

/* Checks if the task is finished, successfully or not */
bool r3d_loader_is_done(R3D_ModelTask* task);

/* Progress of the task in the range [0, 1] */
float r3d_loader_progress(R3D_ModelTask* task);

/*
 * Waits for the end of the task, takes its results and destroys it.
 * The outputs can be null, what is not taken is released. Returns false on failure.
 */
bool r3d_loader_finish(R3D_ModelTask* task, R3D_Model* outModel, R3D_ModelData* outData);

/* Destroys the task and everything it has loaded, without waiting for its running jobs */
void r3d_loader_cancel(R3D_ModelTask* task);

#endif // R3D_MODULE_LOADER_H
