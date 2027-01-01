/* r3d_loader.c -- Internal R3D loader module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./loader/r3d_loader_formats.h"
#include "./loader/r3d_loader_process.h"
#include "./loader/r3d_loader_image.h"
#include "./r3d_loader.h"
#include "./r3d_worker.h"

#include <r3d_config.h>
#include <raymath.h>
#include <string.h>

#include "../common/r3d_thread.h"
#include "../common/r3d_helper.h"
#include "../common/r3d_image.h"
#include "../r3d_core_state.h"

// ========================================
// CONSTANTS
// ========================================

/* Image decoding is paused while the images waiting for their upload exceed this size */
#define MAX_DECODED_BYTES ((size_t)256 * 1024 * 1024)

// ========================================
// INTERNAL STRUCTS
// ========================================

typedef struct {
    R3D_ModelLoader function;
    void* userData;
} loader_t;

typedef struct {
    char extension[16];
    loader_t loader;
} loader_entry_t;

typedef struct {
    R3D_ModelSource source;
    loader_t loader;
} request_t;

typedef enum {
    JOB_PARSE,      //< Read the source, then create the other jobs of the task
    JOB_MESH,       //< Process a mesh
    JOB_TEXTURE     //< Decode the image(s) of a texture
} job_type_t;

typedef struct job {
    r3d_worker_job_t worker;    //< Must be the first member
    struct job* next;
    R3D_ModelTask* task;
    job_type_t type;
    int index;
} job_t;

typedef struct {
    job_t* head;
    job_t* tail;
} queue_t;

/* Texture to create, shared by the materials that use the same images in the same way */
typedef struct {
    int images[3];          //< One per channel for an ORM map, otherwise only the first one is used
    R3D_TextureSampler sampler;
    bool isColor;
    bool isOrm;
    Image pixels;
    bool ownsPixels;        //< False if the pixels belong to the model data
    size_t byteCount;       //< Size of the pixels, zero if not owned
    Texture2D texture;
} texture_t;

/* Textures of a material, -1 if none */
typedef struct {
    int albedo;
    int emission;
    int normal;
    int orm;
} material_textures_t;

struct R3D_ModelTask {

    // Constant after creation
    r3d_loader_target_t target;
    request_t request;
    char* fileName;
    unsigned char* fileData;    //< Copy of the source, if requested
    bool ownsData;
    bool urgent;

    // Written by the jobs, each one has its own elements
    R3D_ModelData data;
    BoundingBox* bounds;
    texture_t* textures;
    material_textures_t* materialTextures;
    job_t* jobs;
    job_t parseJob;
    int textureCount;

    // Only used by the main thread
    R3D_Model model;
    bool done;

    // Protected by the mutex
    int pendingJobs;        //< Jobs waiting or running
    int pendingUploads;     //< Jobs waiting for their upload
    int stepCount;          //< Parsing, then processing and upload of each element
    int stepsDone;
    bool failed;
    bool canceled;          //< Released by its last job
    bool hasContent;        //< The source is parsed and the next jobs are created
    R3D_ModelTask* prev;
    R3D_ModelTask* next;

};

// ========================================
// MODULE STATE
// ========================================

static struct r3d_mod_loader {

    // Only used by the main thread
    loader_entry_t* userLoaders;
    int userLoaderCount;
    bool initialized;

    // Protected by the mutex
    mtx_t mutex;
    cnd_t cond;                 //< Signaled when a job is finished
    queue_t images;             //< Images not submitted to the workers yet
    queue_t uploads;
    int submittedImages;        //< Images given to the workers
    size_t decodedBytes;        //< Size of the images waiting for their upload
    R3D_ModelTask* tasks;

} R3D_MOD_LOADER;

#define MOD R3D_MOD_LOADER

// ========================================
// LOADER SELECTION
// ========================================

static const loader_entry_t BUILTIN_LOADERS[] = {
#ifdef R3D_SUPPORT_GLTF
    {".gltf", {r3d_loader_gltf, NULL}},
    {".glb",  {r3d_loader_gltf, NULL}},
#endif
#ifdef R3D_SUPPORT_OBJ
    {".obj",  {r3d_loader_obj,  NULL}},
#endif
#ifdef R3D_SUPPORT_FBX
    {".fbx",  {r3d_loader_fbx,  NULL}},
#endif
    {"",      {NULL, NULL}},    //< All the formats can be disabled
};

/* Returns null if the format is unknown, main thread only */
static const loader_t* find_loader(const char* extension)
{
    for (int i = 0; i < MOD.userLoaderCount; i++)
    {
        if (r3d_string_equals_nocase(MOD.userLoaders[i].extension, extension)) return &MOD.userLoaders[i].loader;
    }

    for (int i = 0; i < (int)R3D_ARRAY_SIZE(BUILTIN_LOADERS) - 1; i++)
    {
        if (r3d_string_equals_nocase(BUILTIN_LOADERS[i].extension, extension)) return &BUILTIN_LOADERS[i].loader;
    }

    return NULL;
}

// ========================================
// FILE LOADING
// ========================================

static bool set_request_loader(request_t* request, const char* extension)
{
    const loader_t* loader = extension ? find_loader(extension) : NULL;
    if (loader == NULL)
    {
        R3D_TRACELOG(LOG_ERROR, "Unknown model format, or disabled in this build: '%s'", extension ? extension : "");
        return false;
    }

    request->loader = *loader;
    request->source.material = R3D.material;
    request->source.sampler = R3D.textureSampler;
    request->source.sampler.wrapU = TEXTURE_WRAP_REPEAT;
    request->source.sampler.wrapV = TEXTURE_WRAP_REPEAT;

    return true;
}

static bool create_file_request(request_t* request, const char* fileName, R3D_ImportFlags flags)
{
    if (fileName == NULL)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to load model: no file name");
        return false;
    }

    *request = (request_t) {.source = {.fileName = fileName, .flags = flags}};

    return set_request_loader(request, GetFileExtension(fileName));
}

static bool create_memory_request(request_t* request, const char* fileType, const void* fileData, int dataSize, R3D_ImportFlags flags)
{
    if (fileData == NULL || dataSize <= 0)
    {
        R3D_TRACELOG(LOG_ERROR, "Failed to load model from memory: no data");
        return false;
    }

    *request = (request_t) {.source = {.fileData = fileData, .dataSize = dataSize, .flags = flags}};

    return set_request_loader(request, fileType);
}

/* Reads a model without processing its meshes, from any thread. 'modelData' must be empty */
static bool run_request(R3D_ModelData* modelData, const request_t* request)
{
    R3D_ModelSource source = request->source;
    const char* name = source.fileName ? source.fileName : "memory data";
    unsigned char* fileData = NULL;

    if (source.fileData == NULL)
    {
        fileData = LoadFileData(source.fileName, &source.dataSize);
        if (fileData == NULL)
        {
            R3D_TRACELOG(LOG_ERROR, "Failed to read model file: '%s'", name);
            return false;
        }
        source.fileData = fileData;
    }

    bool success = request->loader.function(modelData, &source, request->loader.userData);
    if (!success) R3D_TRACELOG(LOG_ERROR, "Failed to parse model: '%s'", name);
    else success = r3d_loader_process_model(modelData, &source.material);

    if (fileData != NULL) UnloadFileData(fileData);

    if (!success)
    {
        R3D_UnloadModelData(*modelData);
        *modelData = (R3D_ModelData) {0};
    }

    return success;
}

// ========================================
// QUEUE FUNCTIONS
// ========================================

static void queue_push(queue_t* queue, job_t* job, bool front)
{
    if (front)
    {
        job->next = queue->head;
        queue->head = job;
        if (queue->tail == NULL) queue->tail = job;
        return;
    }

    job->next = NULL;
    if (queue->tail) queue->tail->next = job;
    else queue->head = job;
    queue->tail = job;
}

/* Removes the first job of a task, or of any task if it is null */
static job_t* queue_pop(queue_t* queue, const R3D_ModelTask* task)
{
    job_t* previous = NULL;
    job_t* job = queue->head;

    while (job != NULL && task != NULL && job->task != task)
    {
        previous = job;
        job = job->next;
    }
    if (job == NULL) return NULL;

    if (previous) previous->next = job->next;
    else queue->head = job->next;
    if (queue->tail == job) queue->tail = previous;

    return job;
}

// ========================================
// TEXTURE FUNCTIONS
// ========================================

static void decode_texture(const R3D_ModelData* data, texture_t* texture)
{
    texture->pixels = texture->isOrm
        ? r3d_loader_decode_orm(data->images, texture->images, &texture->ownsPixels)
        : r3d_loader_decode_image(&data->images[texture->images[0]], &texture->ownsPixels);

    if (texture->ownsPixels)
    {
        const Image* pixels = &texture->pixels;
        texture->byteCount = r3d_image_get_size(pixels->width, pixels->height, pixels->mipmaps, pixels->format);
    }
}

static void release_pixels(texture_t* texture)
{
    if (texture->ownsPixels) UnloadImage(texture->pixels);
    texture->pixels = (Image) {0};
    texture->ownsPixels = false;
}

static int add_texture(R3D_ModelTask* task, texture_t texture)
{
    for (int i = 0; i < task->textureCount; i++)
    {
        const texture_t* other = &task->textures[i];
        if (memcmp(other->images, texture.images, sizeof(texture.images)) == 0 &&
            memcmp(&other->sampler, &texture.sampler, sizeof(texture.sampler)) == 0 &&
            other->isColor == texture.isColor && other->isOrm == texture.isOrm)
        {
            return i;
        }
    }

    task->textures[task->textureCount] = texture;

    return task->textureCount++;
}

static int add_single_texture(R3D_ModelTask* task, const R3D_ModelDataTexture* ref, bool isColor)
{
    if (ref->image < 0 || ref->image >= task->data.imageCount) return -1;

    return add_texture(task, (texture_t) {
        .images = {ref->image, -1, -1}, .sampler = ref->sampler, .isColor = isColor,
    });
}

static int add_orm_texture(R3D_ModelTask* task, const R3D_ModelDataMaterial* material)
{
    const R3D_ModelDataTexture* refs[3] = {&material->occlusion, &material->roughness, &material->metalness};

    texture_t texture = {.images = {-1, -1, -1}, .isOrm = true};
    bool found = false;

    // The channels share the same sampler, that of the last image is used
    for (int i = 0; i < 3; i++)
    {
        if (refs[i]->image < 0 || refs[i]->image >= task->data.imageCount) continue;
        texture.images[i] = refs[i]->image;
        texture.sampler = refs[i]->sampler;
        found = true;
    }

    return found ? add_texture(task, texture) : -1;
}

static void build_texture_list(R3D_ModelTask* task)
{
    int count = task->data.materialCount;
    if (count == 0) return;

    task->textures = r3d_zalloc(4 * count * sizeof(texture_t));
    task->materialTextures = r3d_zalloc(count * sizeof(material_textures_t));

    for (int i = 0; i < count; i++)
    {
        const R3D_ModelDataMaterial* material = &task->data.materials[i];
        material_textures_t* textures = &task->materialTextures[i];

        textures->albedo   = add_single_texture(task, &material->albedo, true);
        textures->emission = add_single_texture(task, &material->emission, true);
        textures->normal   = add_single_texture(task, &material->normal, false);
        textures->orm      = add_orm_texture(task, material);
    }
}

// ========================================
// TASK FUNCTIONS
// ========================================

/* Releases the CPU memory of a task, from any thread */
static void free_task(R3D_ModelTask* task)
{
    for (int i = 0; i < task->textureCount; i++)
    {
        release_pixels(&task->textures[i]);
    }

    if (task->ownsData) R3D_UnloadModelData(task->data);

    r3d_free(task->materialTextures);
    r3d_free(task->textures);
    r3d_free(task->bounds);
    r3d_free(task->jobs);
    r3d_free(task->fileData);
    r3d_free(task->fileName);
    r3d_free(task);
}

/* Releases the GPU resources that were not taken by the user */
static void unload_task_resources(R3D_ModelTask* task)
{
    for (int i = 0; i < task->textureCount; i++)
    {
        if (task->textures[i].texture.id != 0) UnloadTexture(task->textures[i].texture);
        task->textures[i].texture = (Texture2D) {0};
    }

    R3D_UnloadModel(task->model, false);
    task->model = (R3D_Model) {0};
}

/* The mutex must be locked */
static void link_task(R3D_ModelTask* task)
{
    task->next = MOD.tasks;
    if (task->next) task->next->prev = task;
    MOD.tasks = task;
}

/* The mutex must be locked */
static void unlink_task(R3D_ModelTask* task)
{
    if (task->prev) task->prev->next = task->next;
    else MOD.tasks = task->next;
    if (task->next) task->next->prev = task->prev;
    task->prev = task->next = NULL;
}

// ========================================
// JOB SUBMISSION
// ========================================

static void run_job(r3d_worker_job_t* workerJob);

static void submit_job(job_t* job)
{
    job->worker.run = run_job;
    r3d_worker_submit(&job->worker, job->task->urgent);
}

/*
 * Submits images within the memory limit, the mutex must be locked.
 * No more than one per worker, so that they do not delay the other jobs.
 */
static void submit_images(void)
{
    while (MOD.decodedBytes < MAX_DECODED_BYTES && MOD.submittedImages < r3d_worker_count())
    {
        job_t* job = queue_pop(&MOD.images, NULL);
        if (job == NULL) break;
        MOD.submittedImages++;
        submit_job(job);
    }
}

/* Creates the jobs of the meshes and textures, the mutex must not be locked */
static void push_content_jobs(R3D_ModelTask* task)
{
    int meshCount = (task->target == R3D_LOADER_MODEL) ? task->data.meshCount : 0;
    if (meshCount > 0) task->bounds = r3d_zalloc(meshCount * sizeof(BoundingBox));

    build_texture_list(task);

    int count = meshCount + task->textureCount;
    if (count > 0) task->jobs = r3d_zalloc(count * sizeof(job_t));

    mtx_lock(&MOD.mutex);

    if (!task->canceled)
    {
        for (int i = 0; i < count; i++)
        {
            bool isMesh = (i < meshCount);
            job_t* job = &task->jobs[i];
            job->task  = task;
            job->type  = isMesh ? JOB_MESH : JOB_TEXTURE;
            job->index = isMesh ? i : i - meshCount;
            if (isMesh) submit_job(job);
            else queue_push(&MOD.images, job, task->urgent);
        }

        task->pendingJobs += count;
        task->stepCount += 2 * count;
        task->hasContent = true;
        submit_images();
    }

    mtx_unlock(&MOD.mutex);
}

// ========================================
// JOB EXECUTION
// ========================================

static void process_mesh(R3D_ModelData* data, int index, R3D_ImportFlags flags)
{
    R3D_ModelDataMesh* mesh = &data->meshes[index];
    r3d_loader_process_mesh(&mesh->data, mesh->type, flags);
    mesh->aabb = r3d_loader_compute_bounds(&mesh->data, &data->skeleton);
}

static bool run_parse_job(R3D_ModelTask* task)
{
    bool success = run_request(&task->data, &task->request);

    r3d_free(task->fileData);
    task->fileData = NULL;

    if (success) push_content_jobs(task);

    return success;
}

static bool execute_job(job_t* job)
{
    R3D_ModelTask* task = job->task;

    switch (job->type)
    {
    case JOB_PARSE:
        return run_parse_job(task);

    case JOB_MESH:
    {
        // The data given by the user must not be modified
        const R3D_ModelDataMesh* mesh = &task->data.meshes[job->index];
        if (task->ownsData)
        {
            process_mesh(&task->data, job->index, task->request.source.flags);
            task->bounds[job->index] = mesh->aabb;
        }
        else task->bounds[job->index] = r3d_loader_compute_bounds(&mesh->data, &task->data.skeleton);
        return true;
    }

    case JOB_TEXTURE:
        decode_texture(&task->data, &task->textures[job->index]);
        return true;
    }

    return false;
}

/* Returns true if the caller has to release the task, the mutex must be locked */
static bool complete_job(job_t* job, bool success)
{
    R3D_ModelTask* task = job->task;

    task->pendingJobs--;
    task->stepsDone++;
    if (!success) task->failed = true;

    if (task->canceled)
    {
        if (task->pendingJobs > 0) return false;
        unlink_task(task);
        return true;
    }

    if (job->type != JOB_PARSE)
    {
        if (job->type == JOB_TEXTURE) MOD.decodedBytes += task->textures[job->index].byteCount;
        task->pendingUploads++;
        queue_push(&MOD.uploads, job, task->urgent);
    }

    cnd_signal(&MOD.cond);

    return false;
}

static void run_job(r3d_worker_job_t* workerJob)
{
    job_t* job = (job_t*)workerJob;
    R3D_ModelTask* task = job->task;
    bool isImage = (job->type == JOB_TEXTURE);

    mtx_lock(&MOD.mutex);
    bool canceled = task->canceled;
    mtx_unlock(&MOD.mutex);

    bool success = !canceled && execute_job(job);

    // NOTE: Once the mutex is unlocked, the main thread can destroy the task
    mtx_lock(&MOD.mutex);
    bool release = complete_job(job, success);
    if (isImage)
    {
        MOD.submittedImages--;
        submit_images();
    }
    mtx_unlock(&MOD.mutex);

    if (release) free_task(task);
}

static R3D_ModelTask* create_task(r3d_loader_target_t target, bool urgent)
{
    R3D_ModelTask* task = r3d_zalloc(sizeof(*task));
    task->target = target;
    task->urgent = urgent;

    return task;
}

static void start_request(R3D_ModelTask* task, const request_t* request)
{
    task->request = *request;
    task->ownsData = true;
    task->pendingJobs = 1;
    task->stepCount = 1;
    task->parseJob = (job_t) {.task = task, .type = JOB_PARSE};

    mtx_lock(&MOD.mutex);
    link_task(task);
    submit_job(&task->parseJob);
    mtx_unlock(&MOD.mutex);
}

// ========================================
// UPLOAD FUNCTIONS
// ========================================

static void upload_mesh(R3D_ModelTask* task, int index)
{
    const R3D_ModelDataMesh* mesh = &task->data.meshes[index];
    R3D_Model* model = &task->model;

    if (model->meshes == NULL)
    {
        model->meshCount     = task->data.meshCount;
        model->meshes        = r3d_zalloc(model->meshCount * sizeof(*model->meshes));
        model->meshNames     = r3d_zalloc(model->meshCount * sizeof(*model->meshNames));
        model->meshMaterials = r3d_zalloc(model->meshCount * sizeof(*model->meshMaterials));
    }

    model->meshes[index] = R3D_LoadMesh(mesh->type, mesh->data, &task->bounds[index]);
    model->meshMaterials[index] = mesh->material;
    memcpy(model->meshNames[index], mesh->name, sizeof(R3D_MeshName));
}

static void upload_texture(R3D_ModelTask* task, int index)
{
    texture_t* texture = &task->textures[index];
    if (texture->pixels.data == NULL) return;

    texture->texture = r3d_image_upload(&texture->pixels, &texture->sampler, texture->isColor);

    for (int i = 0; i < 3 && texture->isOrm && texture->texture.id != 0; i++)
    {
        if (texture->images[i] < 0) r3d_image_set_white_channel(&texture->texture, i);
    }

    release_pixels(texture);
}

/*
 * Uploads the next element of a task, or of any task if it is null. Returns false if nothing is ready.
 * The mutex must be locked, it is released during the upload.
 */
static bool upload_next(R3D_ModelTask* task)
{
    job_t* job = queue_pop(&MOD.uploads, task);
    if (job == NULL) return false;

    task = job->task;
    bool failed = task->failed;

    mtx_unlock(&MOD.mutex);

    size_t byteCount = 0;
    if (job->type == JOB_TEXTURE)
    {
        byteCount = task->textures[job->index].byteCount;
        if (failed) release_pixels(&task->textures[job->index]);
        else upload_texture(task, job->index);
    }
    else if (!failed) upload_mesh(task, job->index);

    mtx_lock(&MOD.mutex);

    task->pendingUploads--;
    task->stepsDone++;

    if (byteCount > 0)
    {
        MOD.decodedBytes -= byteCount;
        submit_images();
    }

    return true;
}

static void build_materials(R3D_ModelTask* task)
{
    R3D_Model* model = &task->model;

    model->materialCount = task->data.materialCount;
    if (model->materialCount == 0) return;

    model->materials = r3d_zalloc(model->materialCount * sizeof(*model->materials));

    for (int i = 0; i < model->materialCount; i++)
    {
        const material_textures_t* textures = &task->materialTextures[i];
        R3D_Material* material = &model->materials[i];
        *material = task->data.materials[i].params;

        const struct { int index; Texture2D* target; } slots[] = {
            {textures->albedo,   &material->albedo.texture},
            {textures->emission, &material->emission.texture},
            {textures->normal,   &material->normal.texture},
            {textures->orm,      &material->orm.texture},
        };

        for (int j = 0; j < (int)R3D_ARRAY_SIZE(slots); j++)
        {
            if (slots[j].index < 0) continue;
            Texture2D texture = task->textures[slots[j].index].texture;
            if (texture.id != 0) *slots[j].target = texture;
        }
    }
}

static void build_bounds(R3D_ModelTask* task)
{
    R3D_Model* model = &task->model;
    if (model->meshCount == 0) return;

    BoundingBox aabb = model->meshes[0].aabb;
    for (int i = 1; i < model->meshCount; i++)
    {
        aabb.min = Vector3Min(aabb.min, model->meshes[i].aabb.min);
        aabb.max = Vector3Max(aabb.max, model->meshes[i].aabb.max);
    }

    // Margin for the animations
    if (task->data.skeleton.boneCount > 0)
    {
        Vector3 center = Vector3Scale(Vector3Add(aabb.min, aabb.max), 0.5f);
        Vector3 halfSz = Vector3Scale(Vector3Subtract(aabb.max, aabb.min), 0.5f);
        halfSz = Vector3Multiply(halfSz, (Vector3) {1.4f, 1.2f, 1.4f});
        aabb.min = Vector3Subtract(center, halfSz);
        aabb.max = Vector3Add(center, halfSz);
    }

    model->aabb = aabb;
}

// ========================================
// MODEL DATA FUNCTIONS
// ========================================

typedef struct {
    R3D_ModelData* data;
    R3D_ImportFlags flags;
} process_context_t;

/* Called by a parallel loop */
static void process_mesh_at(void* userData, int index)
{
    const process_context_t* ctx = userData;
    process_mesh(ctx->data, index, ctx->flags);
}

static bool load_model_data(R3D_ModelData* modelData, const request_t* request, bool processMeshes)
{
    if (!run_request(modelData, request)) return false;

    if (processMeshes)
    {
        process_context_t ctx = {.data = modelData, .flags = request->source.flags};
        r3d_worker_parallel_for(process_mesh_at, &ctx, modelData->meshCount);
    }

    return true;
}

/* Called by a parallel loop */
static void decode_image_at(void* userData, int index)
{
    R3D_ModelDataImage* image = &((R3D_ModelData*)userData)->images[index];
    if (image->image.data != NULL) return;

    bool owned = false;
    image->image = r3d_loader_decode_image(image, &owned);
    if (image->image.data == NULL) return;

    r3d_free(image->fileData);
    image->fileData = NULL;
    image->dataSize = 0;
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_loader_init(void)
{
    memset(&MOD, 0, sizeof(MOD));

    if (mtx_init(&MOD.mutex, mtx_plain) != thrd_success) return false;
    if (cnd_init(&MOD.cond) != thrd_success)
    {
        mtx_destroy(&MOD.mutex);
        return false;
    }

    MOD.initialized = true;

    return true;
}

void r3d_loader_quit(void)
{
    if (!MOD.initialized) return;

    // Tasks not finished by the user, or canceled with jobs that were not executed
    while (MOD.tasks)
    {
        R3D_ModelTask* task = MOD.tasks;
        if (!task->canceled) unload_task_resources(task);
        unlink_task(task);
        free_task(task);
    }

    r3d_free(MOD.userLoaders);

    cnd_destroy(&MOD.cond);
    mtx_destroy(&MOD.mutex);

    memset(&MOD, 0, sizeof(MOD));
}

bool r3d_loader_register(const char* fileExt, R3D_ModelLoader function, void* userData)
{
    size_t length = fileExt ? strlen(fileExt) : 0;
    if (length < 2 || length >= sizeof(MOD.userLoaders->extension) || fileExt[0] != '.') return false;

    loader_entry_t entry = {.loader = {.function = function, .userData = userData}};
    memcpy(entry.extension, fileExt, length);

    int index = 0;
    while (index < MOD.userLoaderCount && !r3d_string_equals_nocase(MOD.userLoaders[index].extension, fileExt)) index++;

    if (function == NULL)
    {
        if (index < MOD.userLoaderCount) MOD.userLoaders[index] = MOD.userLoaders[--MOD.userLoaderCount];
        return true;
    }

    if (index == MOD.userLoaderCount)
    {
        MOD.userLoaders = r3d_realloc(MOD.userLoaders, (MOD.userLoaderCount + 1) * sizeof(*MOD.userLoaders));
        MOD.userLoaderCount++;
    }
    MOD.userLoaders[index] = entry;

    return true;
}

bool r3d_loader_load(R3D_ModelData* modelData, const char* fileName, R3D_ImportFlags flags, bool processMeshes)
{
    request_t request;
    *modelData = (R3D_ModelData) {0};
    return create_file_request(&request, fileName, flags) && load_model_data(modelData, &request, processMeshes);
}

bool r3d_loader_load_from_memory(R3D_ModelData* modelData, const char* fileType, const void* fileData, int dataSize,
                                 R3D_ImportFlags flags, bool processMeshes)
{
    request_t request;
    *modelData = (R3D_ModelData) {0};
    return create_memory_request(&request, fileType, fileData, dataSize, flags) &&
           load_model_data(modelData, &request, processMeshes);
}

bool r3d_loader_decode_images(R3D_ModelData* modelData)
{
    r3d_worker_parallel_for(decode_image_at, modelData, modelData->imageCount);

    for (int i = 0; i < modelData->imageCount; i++)
    {
        if (modelData->images[i].image.data == NULL) return false;
    }

    return true;
}

R3D_ModelTask* r3d_loader_start(const char* fileName, R3D_ImportFlags flags, r3d_loader_target_t target, bool urgent)
{
    request_t request;
    if (!create_file_request(&request, fileName, flags)) return NULL;

    R3D_ModelTask* task = create_task(target, urgent);

    task->fileName = r3d_zalloc(strlen(fileName) + 1);
    memcpy(task->fileName, fileName, strlen(fileName));
    request.source.fileName = task->fileName;

    start_request(task, &request);

    return task;
}

R3D_ModelTask* r3d_loader_start_from_memory(const char* fileType, const void* fileData, int dataSize, bool copyData,
                                            R3D_ImportFlags flags, r3d_loader_target_t target, bool urgent)
{
    request_t request;
    if (!create_memory_request(&request, fileType, fileData, dataSize, flags)) return NULL;

    R3D_ModelTask* task = create_task(target, urgent);

    if (copyData)
    {
        task->fileData = r3d_zalloc(dataSize);
        memcpy(task->fileData, fileData, dataSize);
        request.source.fileData = task->fileData;
    }

    start_request(task, &request);

    return task;
}

R3D_ModelTask* r3d_loader_start_from_data(const R3D_ModelData* data, r3d_loader_target_t target)
{
    if (!r3d_loader_validate_model(data)) return NULL;

    R3D_ModelTask* task = create_task(target, true);

    task->data = *data;

    mtx_lock(&MOD.mutex);
    link_task(task);
    mtx_unlock(&MOD.mutex);

    push_content_jobs(task);

    return task;
}

void r3d_loader_update(double budgetSeconds)
{
    double start = GetTime();

    mtx_lock(&MOD.mutex);
    while (upload_next(NULL))
    {
        if (GetTime() - start >= budgetSeconds) break;
    }
    mtx_unlock(&MOD.mutex);
}

bool r3d_loader_is_done(R3D_ModelTask* task)
{
    if (task->done) return true;

    mtx_lock(&MOD.mutex);
    bool finished = (task->pendingJobs == 0 && task->pendingUploads == 0);
    bool failed = task->failed;
    mtx_unlock(&MOD.mutex);

    if (!finished) return false;

    if (!failed)
    {
        build_materials(task);
        if (task->target == R3D_LOADER_MODEL)
        {
            build_bounds(task);
            task->model.skeleton = R3D_LoadSkeletonFromData(task->data);
        }
    }

    task->done = true;

    return true;
}

float r3d_loader_progress(R3D_ModelTask* task)
{
    if (r3d_loader_is_done(task)) return 1.0f;

    mtx_lock(&MOD.mutex);
    // The number of elements is unknown until the source is parsed
    float progress = (task->stepCount > 1) ? (float)task->stepsDone / (float)task->stepCount : 0.0f;
    mtx_unlock(&MOD.mutex);

    return progress;
}

bool r3d_loader_finish(R3D_ModelTask* task, R3D_Model* outModel, R3D_ModelData* outData)
{
    while (!r3d_loader_is_done(task))
    {
        mtx_lock(&MOD.mutex);
        if (!upload_next(task) && task->pendingJobs > 0)
        {
            // The images of the other tasks may have to be uploaded to make room for those of this one
            bool isFull = (MOD.decodedBytes >= MAX_DECODED_BYTES);
            if (!isFull || !upload_next(NULL)) cnd_wait(&MOD.cond, &MOD.mutex);
        }
        mtx_unlock(&MOD.mutex);
    }

    bool success = !task->failed;

    if (success && outModel)
    {
        *outModel = task->model;
        task->model = (R3D_Model) {0};
        for (int i = 0; i < task->textureCount; i++) task->textures[i].texture.id = 0;
    }

    if (success && outData)
    {
        *outData = task->data;
        task->data = (R3D_ModelData) {0};
    }

    unload_task_resources(task);

    mtx_lock(&MOD.mutex);
    unlink_task(task);
    mtx_unlock(&MOD.mutex);

    free_task(task);

    return success;
}

void r3d_loader_cancel(R3D_ModelTask* task)
{
    mtx_lock(&MOD.mutex);

    // The jobs already submitted are executed, but do nothing
    task->canceled = true;
    while (queue_pop(&MOD.images, task) != NULL) task->pendingJobs--;

    for (job_t* job = queue_pop(&MOD.uploads, task); job != NULL; job = queue_pop(&MOD.uploads, task))
    {
        if (job->type == JOB_TEXTURE) MOD.decodedBytes -= task->textures[job->index].byteCount;
    }
    submit_images();

    // Counted as a job, so that the workers do not release the task in the meantime.
    // Without content nothing was uploaded, and the textures may still be written by a worker
    task->pendingJobs++;
    bool hasContent = task->hasContent;
    mtx_unlock(&MOD.mutex);

    if (hasContent) unload_task_resources(task);

    // Otherwise the task is released by its last job
    mtx_lock(&MOD.mutex);
    bool release = (--task->pendingJobs == 0);
    if (release) unlink_task(task);
    mtx_unlock(&MOD.mutex);

    if (release) free_task(task);
}
