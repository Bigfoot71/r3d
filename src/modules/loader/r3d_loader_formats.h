/* r3d_loader_formats.h -- Internal R3D built-in model formats
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_LOADER_FORMATS_H
#define R3D_LOADER_FORMATS_H

#include <r3d/r3d_model_data.h>
#include <stdbool.h>

// ========================================
// MODULE FUNCTIONS
// ========================================

// Each one only exists if its R3D_SUPPORT_* option is enabled

bool r3d_loader_gltf(R3D_ModelData* modelData, const R3D_ModelSource* source, void* userData);
bool r3d_loader_obj(R3D_ModelData* modelData, const R3D_ModelSource* source, void* userData);
bool r3d_loader_fbx(R3D_ModelData* modelData, const R3D_ModelSource* source, void* userData);

#endif // R3D_LOADER_FORMATS_H
