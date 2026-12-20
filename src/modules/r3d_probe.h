/* r3d_probe.h -- Internal R3D probe module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_PROBE_H
#define R3D_MODULE_PROBE_H

#include <r3d/r3d_probe.h>
#include <stdbool.h>
#include <stdint.h>

#include "../r3d_core_state.h"

/*
 * Pushed probes give two things during a frame:
 *   - Jobs: what must be captured, a whole capture or a single step of a sliced one.
 *   - Entries: all the pushed probes by priority, the clusters tell which ones light a view.
 *
 * A capture is rendered in a cubemap, then filtered into the maps of the probe.
 */

// ========================================
// MODULE STRUCTS
// ========================================

/* Faces to render in [firstFace, endFace), then filtered if 'finish' is set */
typedef struct {
    uint32_t handle;
    r3d_core_view_t views[6];
    int firstFace, endFace;
    int passCount;              //< The job is repeated for each bounce
    bool finish;
    bool seesItself;            //< The last capture of the probe lights the new one
    bool interior;
    bool shadows;
} r3d_probe_job_t;

/* Pushed probe, its index is the one used by the shaders */
typedef struct {
    uint32_t handle;
    R3D_OrientedBox influence;  //< Box with the distance where the light fades
    const R3D_Probe* probe;
    float volume;
} r3d_probe_entry_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/* Initialize module (called once during R3D_Init) */
bool r3d_probe_init(void);

/* Deinitialize module (called once during R3D_Close) */
void r3d_probe_quit(void);

/* Creates a probe with the maps of the flags, returns its handle or 0 if there is no room */
uint32_t r3d_probe_create(R3D_AmbientFlags flags);

/* Destroys a probe and releases its maps */
void r3d_probe_destroy(uint32_t handle);

/* Returns true if the handle refers to an existing probe */
bool r3d_probe_is_valid(uint32_t handle);

/* Clears the pushed probes and the jobs for the next frame */
void r3d_probe_clear(void);

/* Pushes a valid probe for this frame, adds a job if it has something to capture */
void r3d_probe_push(const R3D_Probe* probe, R3D_ProbeUpdate update);

/* Returns true if at least one probe was pushed */
bool r3d_probe_any(void);

/* Sorts the pushed probes, smallest box first, and adds them to the cluster data */
void r3d_probe_prepare(void);

/* Returns the sorted probes */
const r3d_probe_entry_t* r3d_probe_entries(int* count);

/* Returns the first texel of the probes in the cluster data */
int r3d_probe_data_offset(void);

/* Returns true if the maps of the probe can be used */
bool r3d_probe_is_captured(uint32_t handle);

/* Returns true if at least one job must be done in this frame */
bool r3d_probe_has_jobs(void);

/* Returns the jobs of the frame */
const r3d_probe_job_t* r3d_probe_jobs(int* count);

/* Returns the cubemap to render the job into */
int r3d_probe_job_capture(const r3d_probe_job_t* job);

/* Returns the maps to filter the finished capture into */
R3D_AmbientMap r3d_probe_job_maps(const r3d_probe_job_t* job);

/* Ends the pass of a job, once finished its capture starts lighting the scene */
void r3d_probe_job_end(const r3d_probe_job_t* job);

#endif // R3D_MODULE_PROBE_H
