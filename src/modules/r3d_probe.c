/* r3d_probe.c -- Internal R3D probe module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_probe.h"

#include <r3d/r3d_frustum.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_array.h"
#include "./r3d_cluster.h"
#include "./r3d_ibl.h"

// ========================================
// CONSTANTS
// ========================================

// Steps of a sliced capture, the filtering comes after the faces
#define STEP_FILTER     6
#define STEP_COUNT      7

#define PROBE_TEXELS    5   //< Texels per probe in the cluster data

// ========================================
// MODULE STATE
// ========================================

/* State of a probe kept between frames, at the index 'handle - 1' */
typedef struct {
    R3D_AmbientMap map;
    Vector3 capturePosition;    //< Point seen by the content of the maps
    R3D_Probe source;           //< Settings of the capture in progress
    int capture;                //< Cubemap of the capture in progress, -1 if none
    int step;                   //< Next step of the sliced capture
    int pending;                //< Remaining sliced captures, with the one in progress
    bool used;
    bool captured;              //< The maps can be used
    bool queued;                //< Has a job in this frame
} probe_state_t;

static struct {
    R3D_ARRAY(probe_state_t) states;
    R3D_ARRAY(R3D_Probe) pushed;
    R3D_ARRAY(r3d_probe_job_t) jobs;
    R3D_ARRAY(r3d_probe_entry_t) entries;
    int dataOffset;
} G;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static probe_state_t* get_state(uint32_t handle)
{
    return &G.states.data[handle - 1];
}

static void release_capture(probe_state_t* state)
{
    if (state->capture < 0) return;
    r3d_ibl_capture_release(state->capture);
    state->capture = -1;
}

static Vector3 capture_position(const R3D_Probe* probe)
{
    return Vector3Add(probe->position, Vector3RotateByQuaternion(probe->captureOffset, probe->rotation));
}

/* The box of the probe, with the distance where its light fades */
static R3D_OrientedBox influence_box(const R3D_Probe* probe)
{
    float blend = R3D_MAX(probe->blend, 0.0f);

    return (R3D_OrientedBox) {
        .center = probe->position,
        .axisX = Vector3RotateByQuaternion((Vector3) {1, 0, 0}, probe->rotation),
        .axisY = Vector3RotateByQuaternion((Vector3) {0, 1, 0}, probe->rotation),
        .axisZ = Vector3RotateByQuaternion((Vector3) {0, 0, 1}, probe->rotation),
        .halfExtents = Vector3AddValue(Vector3Scale(probe->size, 0.5f), blend),
    };
}

static r3d_core_view_t face_view(const R3D_Probe* probe, int face)
{
    Vector3 position = capture_position(probe);

    r3d_core_view_t view = {
        .camera = {
            .position = position,
            .rotation = QuaternionIdentity(),
            .fovy = 90.0,
            .nearPlane = probe->nearPlane,
            .farPlane = probe->farPlane,
            .cullMask = probe->cullMask,
            .projection = R3D_PROJECTION_PERSPECTIVE,
        },
        .aspect = 1.0,
    };

    view.view = MatrixMultiply(MatrixTranslate(-position.x, -position.y, -position.z), R3D.matCubeViews[face]);
    view.proj = MatrixPerspective(90.0 * DEG2RAD, 1.0, probe->nearPlane, probe->farPlane);
    view.invView = MatrixInvert(view.view);
    view.invProj = MatrixInvert(view.proj);
    view.viewProj = MatrixMultiply(view.view, view.proj);
    view.frustum = R3D_ComputeFrustum(view.viewProj);

    return view;
}

static void push_job(uint32_t handle, r3d_probe_job_t job)
{
    const R3D_Probe* source = &get_state(handle)->source;

    job.handle = handle;
    job.seesItself = (source->bounces > 1);
    job.interior = source->interior;
    job.shadows = source->shadows;

    for (int face = job.firstFace; face < job.endFace; face++)
    {
        job.views[face] = face_view(source, face);
    }

    R3D_ARRAY_PUSH(G.jobs, job);
}

static void push_full_job(const R3D_Probe* probe)
{
    probe_state_t* state = get_state(probe->handle);

    // Replaces the sliced capture in progress. The old maps are ignored
    // by the other captures of the frame, they show an outdated lighting
    state->source = *probe;
    state->step = 0;
    state->pending = 0;
    state->captured = false;

    push_job(probe->handle, (r3d_probe_job_t) {
        .endFace = 6,
        .passCount = R3D_MAX(probe->bounces, 1),
        .finish = true,
    });
}

static void push_sliced_job(const R3D_Probe* probe)
{
    probe_state_t* state = get_state(probe->handle);

    // All the faces must be captured with the same settings
    if (state->step == 0) state->source = *probe;

    bool filter = (state->step == STEP_FILTER);

    push_job(probe->handle, (r3d_probe_job_t) {
        .firstFace = state->step,
        .endFace = filter ? state->step : state->step + 1,
        .passCount = 1,
        .finish = filter,
    });
}

static int compare_entries(const void* a, const void* b)
{
    const r3d_probe_entry_t* x = a;
    const r3d_probe_entry_t* y = b;

    if (x->volume != y->volume) return (x->volume < y->volume) ? -1 : 1;
    return (x->handle > y->handle) - (x->handle < y->handle);
}

/* Point seen by the maps once the jobs of the frame are done */
static Vector3 final_capture_position(const probe_state_t* state)
{
    bool finishes = state->queued && (!state->captured || state->step == STEP_FILTER);
    return finishes ? capture_position(&state->source) : state->capturePosition;
}

/*
 * Probe texels:
 *   0: rotation from world to box
 *   1: center, blend distance
 *   2: half size, energy
 *   3: capture position, box projection
 *   4: irradiance, prefilter (-1 if none), unused
 */
static void write_texels(float* t, const R3D_Probe* probe)
{
    const probe_state_t* state = get_state(probe->handle);

    Quaternion inv = QuaternionInvert(probe->rotation);
    Vector3 capture = final_capture_position(state);

    const float texels[PROBE_TEXELS * 4] = {
        inv.x, inv.y, inv.z, inv.w,
        probe->position.x, probe->position.y, probe->position.z, R3D_MAX(probe->blend, 1e-4f),
        probe->size.x * 0.5f, probe->size.y * 0.5f, probe->size.z * 0.5f, probe->energy,
        capture.x, capture.y, capture.z, probe->boxProjection ? 1.0f : 0.0f,
        (float)state->map.irradiance - 1.0f, (float)state->map.prefilter - 1.0f, 0.0f, 0.0f,
    };
    memcpy(t, texels, sizeof(texels));
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_probe_init(void)
{
    memset(&G, 0, sizeof(G));
    return true;
}

void r3d_probe_quit(void)
{
    R3D_ARRAY_FREE(G.states);
    R3D_ARRAY_FREE(G.pushed);
    R3D_ARRAY_FREE(G.jobs);
    R3D_ARRAY_FREE(G.entries);
}

uint32_t r3d_probe_create(R3D_AmbientFlags flags)
{
    R3D_AmbientMap map = r3d_ibl_acquire(flags);
    if (map.flags == 0) return 0;

    size_t index = 0;
    while (index < G.states.count && G.states.data[index].used) index++;

    if (index == G.states.count) R3D_ARRAY_RESIZE(G.states, index + 1);

    G.states.data[index] = (probe_state_t) {
        .map = map,
        .capture = -1,
        .used = true,
    };

    return (uint32_t)index + 1;
}

void r3d_probe_destroy(uint32_t handle)
{
    probe_state_t* state = get_state(handle);

    r3d_ibl_release(state->map);
    release_capture(state);
    state->used = false;

    // It may have been pushed during this frame
    size_t count = 0;
    R3D_ARRAY_FOR_EACH(G.pushed, R3D_Probe, probe)
    {
        if (probe->handle != handle) G.pushed.data[count++] = *probe;
    }
    G.pushed.count = count;

    count = 0;
    R3D_ARRAY_FOR_EACH(G.jobs, r3d_probe_job_t, job)
    {
        if (job->handle != handle) G.jobs.data[count++] = *job;
    }
    G.jobs.count = count;
}

bool r3d_probe_is_valid(uint32_t handle)
{
    return handle > 0 && handle <= G.states.count && get_state(handle)->used;
}

void r3d_probe_clear(void)
{
    for (size_t i = 0; i < G.jobs.count; i++)
    {
        get_state(G.jobs.data[i].handle)->queued = false;
    }

    G.pushed.count = 0;
    G.jobs.count = 0;
}

void r3d_probe_push(const R3D_Probe* probe, R3D_ProbeUpdate update)
{
    R3D_ARRAY_PUSH(G.pushed, *probe);

    probe_state_t* state = get_state(probe->handle);
    if (state->queued) return;

    if (!state->captured || update == R3D_PROBE_UPDATE_FULL)
    {
        push_full_job(probe);
        state->queued = true;
        return;
    }

    if (update == R3D_PROBE_UPDATE_SLICED)
    {
        // The capture in progress may have missed what changed, so it doesn't count
        state->pending = R3D_MAX(probe->bounces, 1) + (state->step > 0);
    }

    if (state->pending > 0)
    {
        push_sliced_job(probe);
        state->queued = true;
    }
}

bool r3d_probe_any(void)
{
    return G.pushed.count > 0;
}

void r3d_probe_prepare(void)
{
    G.entries.count = 0;

    R3D_ARRAY_FOR_EACH(G.pushed, R3D_Probe, probe)
    {
        r3d_probe_entry_t entry = {
            .handle = probe->handle,
            .influence = influence_box(probe),
            .probe = probe,
            .volume = probe->size.x * probe->size.y * probe->size.z,
        };
        R3D_ARRAY_PUSH(G.entries, entry);
    }

    qsort(G.entries.data, G.entries.count, sizeof(r3d_probe_entry_t), compare_entries);

    G.dataOffset = r3d_cluster_data_size();

    // Unlikely, the clusters also use 16 bits indices
    size_t maxCount = (size_t)(r3d_cluster_data_max_size() - G.dataOffset) / PROBE_TEXELS;
    maxCount = R3D_MIN(maxCount, UINT16_MAX + 1);
    G.entries.count = R3D_MIN(G.entries.count, maxCount);
    if (G.entries.count == 0) return;

    float* t = r3d_cluster_data(G.dataOffset, (int)G.entries.count * PROBE_TEXELS);
    for (size_t i = 0; i < G.entries.count; i++)
    {
        write_texels(&t[i * PROBE_TEXELS * 4], G.entries.data[i].probe);
    }
}

const r3d_probe_entry_t* r3d_probe_entries(int* count)
{
    *count = (int)G.entries.count;
    return G.entries.data;
}

int r3d_probe_data_offset(void)
{
    return G.dataOffset;
}

bool r3d_probe_is_captured(uint32_t handle)
{
    return get_state(handle)->captured;
}

bool r3d_probe_has_jobs(void)
{
    return G.jobs.count > 0;
}

const r3d_probe_job_t* r3d_probe_jobs(int* count)
{
    *count = (int)G.jobs.count;
    return G.jobs.data;
}

int r3d_probe_job_capture(const r3d_probe_job_t* job)
{
    probe_state_t* state = get_state(job->handle);
    if (state->capture < 0) state->capture = r3d_ibl_capture_acquire();
    return state->capture;
}

R3D_AmbientMap r3d_probe_job_maps(const r3d_probe_job_t* job)
{
    return get_state(job->handle)->map;
}

void r3d_probe_job_end(const r3d_probe_job_t* job)
{
    probe_state_t* state = get_state(job->handle);

    if (job->finish)
    {
        state->capturePosition = capture_position(&state->source);
        state->captured = true;
        release_capture(state);
    }

    if (state->pending > 0)
    {
        state->step = (state->step + 1) % STEP_COUNT;
        if (state->step == 0) state->pending--;
    }
}
