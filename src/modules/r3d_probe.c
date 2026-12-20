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
#include "./r3d_ibl.h"

// ========================================
// CONSTANTS
// ========================================

// Steps of a sliced capture, the filtering comes after the faces
#define STEP_FILTER     6
#define STEP_COUNT      7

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

    if (x->sortKey != y->sortKey) return (x->sortKey < y->sortKey) ? -1 : 1;
    return (x->probe.handle > y->probe.handle) - (x->probe.handle < y->probe.handle);
}

static void sort_entries(void)
{
    qsort(G.entries.data, G.entries.count, sizeof(r3d_probe_entry_t), compare_entries);
}

/* Squared distance from a point to the box of the probe */
static float box_distance(const R3D_Probe* probe, Vector3 point)
{
    Vector3 local = Vector3RotateByQuaternion(Vector3Subtract(point, probe->position), QuaternionInvert(probe->rotation));

    Vector3 outside = {
        fmaxf(fabsf(local.x) - probe->size.x * 0.5f, 0.0f),
        fmaxf(fabsf(local.y) - probe->size.y * 0.5f, 0.0f),
        fmaxf(fabsf(local.z) - probe->size.z * 0.5f, 0.0f),
    };

    return Vector3LengthSqr(outside);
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

r3d_probe_job_t* r3d_probe_jobs(int* count)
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

const r3d_probe_entry_t* r3d_probe_select(const R3D_Frustum* frustum, Vector3 viewPosition, uint32_t excluded, int* count)
{
    G.entries.count = 0;

    for (size_t i = 0; i < G.pushed.count; i++)
    {
        const R3D_Probe* probe = &G.pushed.data[i];
        const probe_state_t* state = get_state(probe->handle);

        if (!state->captured || probe->handle == excluded) continue;
        if (frustum != NULL && !R3D_FrustumIntersectsOrientedBox(frustum, influence_box(probe))) continue;

        r3d_probe_entry_t entry = {
            .probe = *probe,
            .map = state->map,
            .capturePosition = state->capturePosition,
        };

        R3D_ARRAY_PUSH(G.entries, entry);
    }

    size_t maxCount = (size_t)R3D_HINT(R3D_HINT_PROBE_MAX_ACTIVE);

    if (G.entries.count > maxCount)
    {
        R3D_ARRAY_FOR_EACH(G.entries, r3d_probe_entry_t, entry)
        {
            entry->sortKey = box_distance(&entry->probe, viewPosition);
        }
        sort_entries();
        G.entries.count = maxCount;
    }

    R3D_ARRAY_FOR_EACH(G.entries, r3d_probe_entry_t, entry)
    {
        Vector3 size = entry->probe.size;
        entry->sortKey = size.x * size.y * size.z;
    }
    sort_entries();

    *count = (int)G.entries.count;
    return G.entries.data;
}
