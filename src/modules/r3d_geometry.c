/* r3d_geometry.c -- Internal R3D geometry module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_geometry.h"

#include <r3d/r3d_mesh.h>
#include <r3d_config.h>
#include <stddef.h>

#include "../common/r3d_helper.h"
#include "../common/r3d_array.h"
#include "../r3d_core_state.h"

// ========================================
// MODULE STATE
// ========================================

/* Global buffer with its allocator, free blocks are sorted by offset and never adjacent */
typedef struct {
    GLuint buffer;
    int elemSize;
    int capacity;
    int count;                      //< High-water mark: first never-allocated offset
    R3D_ARRAY(r3d_geometry_range_t) free;
} geometry_pool_t;

static struct {
    GLuint vao;
    geometry_pool_t pools[R3D_GEOMETRY_BUFFER_COUNT];
    r3d_geometry_shape_t shapes[R3D_GEOMETRY_SHAPE_COUNT];
} G;

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* Vertex attribute pointers of the global VAO (bound) on the vertex buffer */
static void setup_vertex_attribs(void)
{
    glBindBuffer(GL_ARRAY_BUFFER, G.pools[R3D_GEOMETRY_VERTICES].buffer);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(R3D_Vertex), (void*)offsetof(R3D_Vertex, position));

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_HALF_FLOAT, GL_FALSE, sizeof(R3D_Vertex), (void*)offsetof(R3D_Vertex, texcoord));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_BYTE, GL_TRUE, sizeof(R3D_Vertex), (void*)offsetof(R3D_Vertex, normal));

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_BYTE, GL_TRUE, sizeof(R3D_Vertex), (void*)offsetof(R3D_Vertex, tangent));

    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(R3D_Vertex), (void*)offsetof(R3D_Vertex, color));

    glEnableVertexAttribArray(5);
    glVertexAttribIPointer(5, 4, GL_UNSIGNED_BYTE, sizeof(R3D_Vertex), (void*)offsetof(R3D_Vertex, boneIndices));

    glEnableVertexAttribArray(6);
    glVertexAttribPointer(6, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(R3D_Vertex), (void*)offsetof(R3D_Vertex, boneWeights));
}

/* Instance attributes (10-14) and previous ones (7-9), their pointers are set per draw by the render module */
static void setup_instance_attribs(void)
{
    for (int i = 7; i <= 9; i++) glVertexAttribDivisor(i, 1);
    for (int i = 10; i <= 14; i++) glVertexAttribDivisor(i, 1);

    glVertexAttrib3f(7, 0.0f, 0.0f, 0.0f);
    glVertexAttrib4f(8, 0.0f, 0.0f, 0.0f, 1.0f);
    glVertexAttrib3f(9, 1.0f, 1.0f, 1.0f);

    glVertexAttrib3f(10, 0.0f, 0.0f, 0.0f);
    glVertexAttrib4f(11, 0.0f, 0.0f, 0.0f, 1.0f);
    glVertexAttrib3f(12, 1.0f, 1.0f, 1.0f);
    glVertexAttrib4f(13, 1.0f, 1.0f, 1.0f, 1.0f);
    glVertexAttrib4f(14, 0.0f, 0.0f, 0.0f, 0.0f);
}

/* Attaches a pool buffer to the global VAO (bound) */
static void attach_pool(r3d_geometry_buffer_t buffer)
{
    if (buffer == R3D_GEOMETRY_VERTICES) setup_vertex_attribs();
    else glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, G.pools[buffer].buffer);
}

static void pool_create(r3d_geometry_buffer_t buffer, int elemSize, int capacity)
{
    geometry_pool_t* pool = &G.pools[buffer];

    pool->elemSize = elemSize;
    pool->capacity = R3D_MAX(capacity, 1);

    glGenBuffers(1, &pool->buffer);
    glBindBuffer(GL_COPY_WRITE_BUFFER, pool->buffer);
    glBufferData(GL_COPY_WRITE_BUFFER, (GLsizeiptr)pool->capacity * elemSize, NULL, GL_DYNAMIC_DRAW);

    R3D_ARRAY_RESERVE(pool->free, R3D_HINT(R3D_HINT_MESH_STREAMING_CAPACITY));
}

/* Replaces the buffer with a larger copy */
static void pool_grow(r3d_geometry_buffer_t buffer, int minCapacity)
{
    geometry_pool_t* pool = &G.pools[buffer];

    int newCapacity = pool->capacity * 2;
    while (newCapacity < minCapacity) newCapacity *= 2;

    GLuint newBuffer;
    glGenBuffers(1, &newBuffer);
    glBindBuffer(GL_COPY_WRITE_BUFFER, newBuffer);
    glBufferData(GL_COPY_WRITE_BUFFER, (GLsizeiptr)newCapacity * pool->elemSize, NULL, GL_DYNAMIC_DRAW);

    glBindBuffer(GL_COPY_READ_BUFFER, pool->buffer);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, (GLsizeiptr)pool->count * pool->elemSize);

    glDeleteBuffers(1, &pool->buffer);
    pool->buffer = newBuffer;
    pool->capacity = newCapacity;

    // The VAO references the old buffer, may happen during a render
    GLint previousVao = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
    glBindVertexArray(G.vao);
    attach_pool(buffer);
    glBindVertexArray((GLuint)previousVao);
}

/* Takes 'count' slots at the end of the buffer */
static int pool_take_end(r3d_geometry_buffer_t buffer, int count)
{
    geometry_pool_t* pool = &G.pools[buffer];

    if (pool->count + count > pool->capacity)
    {
        pool_grow(buffer, pool->count + count);
    }

    int offset = pool->count;
    pool->count += count;
    return offset;
}

/* Consumes 'count' slots at the start of a free block */
static void free_consume(geometry_pool_t* pool, size_t index, int count)
{
    r3d_geometry_range_t* block = &pool->free.data[index];

    if (block->count > count)
    {
        block->offset += count;
        block->count -= count;
        return;
    }

    memmove(block, block + 1, (pool->free.count - index - 1) * sizeof(*block));
    pool->free.count--;
}

/* First fit, returns -1 if no block is large enough */
static int free_pop(geometry_pool_t* pool, int count)
{
    for (size_t i = 0; i < pool->free.count; i++)
    {
        if (pool->free.data[i].count >= count)
        {
            int offset = pool->free.data[i].offset;
            free_consume(pool, i, count);
            return offset;
        }
    }
    return -1;
}

/* Consumes 'count' slots of the free block starting at 'offset', if large enough */
static bool free_take_at(geometry_pool_t* pool, int offset, int count)
{
    for (size_t i = 0; i < pool->free.count; i++)
    {
        const r3d_geometry_range_t* block = &pool->free.data[i];
        if (block->offset < offset) continue;
        if (block->offset > offset || block->count < count) return false;
        free_consume(pool, i, count);
        return true;
    }
    return false;
}

/* Inserts a block in order, merged with its neighbors */
static void free_insert(geometry_pool_t* pool, int offset, int count)
{
    size_t i = 0;
    while (i < pool->free.count && pool->free.data[i].offset < offset) i++;

    r3d_geometry_range_t* data = pool->free.data;
    bool mergePrev = (i > 0) && (data[i - 1].offset + data[i - 1].count == offset);
    bool mergeNext = (i < pool->free.count) && (offset + count == data[i].offset);

    if (mergePrev && mergeNext)
    {
        data[i - 1].count += count + data[i].count;
        memmove(&data[i], &data[i + 1], (pool->free.count - i - 1) * sizeof(*data));
        pool->free.count--;
    }
    else if (mergePrev)
    {
        data[i - 1].count += count;
    }
    else if (mergeNext)
    {
        data[i].offset = offset;
        data[i].count += count;
    }
    else
    {
        R3D_ARRAY_RESERVE(pool->free, 1);
        data = pool->free.data;
        memmove(&data[i + 1], &data[i], (pool->free.count - i) * sizeof(*data));
        data[i] = (r3d_geometry_range_t) {offset, count};
        pool->free.count++;
    }
}

static void shape_load(r3d_geometry_shape_enum_t shape, const R3D_Vertex* vertices, int vertexCount, const GLuint* indices, int indexCount)
{
    r3d_geometry_shape_t* s = &G.shapes[shape];

    s->vertices.count = vertexCount;
    s->indices.count = indexCount;

    r3d_geometry_alloc(R3D_GEOMETRY_VERTICES, vertexCount, &s->vertices.offset);
    r3d_geometry_alloc(R3D_GEOMETRY_INDICES, indexCount, &s->indices.offset);

    r3d_geometry_upload(R3D_GEOMETRY_VERTICES, s->vertices.offset, vertices, vertexCount);
    r3d_geometry_upload(R3D_GEOMETRY_INDICES, s->indices.offset, indices, indexCount);
}

static void load_shapes(void)
{
    // Fullscreen triangle: generated in the vertex shader, reads 3 arbitrary vertices
    G.shapes[R3D_GEOMETRY_SHAPE_SCREEN].vertices.count = 3;

    const R3D_Vertex quad[] = {
        R3D_MakeVertex((Vector3){-0.5f,  0.5f, 0}, (Vector2){0, 1}, (Vector3){0, 0, 1}, (Vector4){1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f, -0.5f, 0}, (Vector2){0, 0}, (Vector3){0, 0, 1}, (Vector4){1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f,  0.5f, 0}, (Vector2){1, 1}, (Vector3){0, 0, 1}, (Vector4){1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f, -0.5f, 0}, (Vector2){1, 0}, (Vector3){0, 0, 1}, (Vector4){1, 0, 0, 1}, WHITE),
    };

    static const GLuint QUAD_INDICES[] = {
        0, 1, 2,
        1, 3, 2
    };

    shape_load(R3D_GEOMETRY_SHAPE_QUAD, quad, R3D_ARRAY_SIZE(quad), QUAD_INDICES, R3D_ARRAY_SIZE(QUAD_INDICES));

    const R3D_Vertex cube[] = {
        // Front (Z+)
        R3D_MakeVertex((Vector3){-0.5f,  0.5f,  0.5f}, (Vector2){0, 1}, (Vector3){ 0, 0, 1}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f, -0.5f,  0.5f}, (Vector2){0, 0}, (Vector3){ 0, 0, 1}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f,  0.5f,  0.5f}, (Vector2){1, 1}, (Vector3){ 0, 0, 1}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f, -0.5f,  0.5f}, (Vector2){1, 0}, (Vector3){ 0, 0, 1}, (Vector4){ 1, 0, 0, 1}, WHITE),
        // Back (Z-)
        R3D_MakeVertex((Vector3){-0.5f,  0.5f, -0.5f}, (Vector2){1, 1}, (Vector3){ 0, 0,-1}, (Vector4){-1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f, -0.5f, -0.5f}, (Vector2){1, 0}, (Vector3){ 0, 0,-1}, (Vector4){-1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f,  0.5f, -0.5f}, (Vector2){0, 1}, (Vector3){ 0, 0,-1}, (Vector4){-1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f, -0.5f, -0.5f}, (Vector2){0, 0}, (Vector3){ 0, 0,-1}, (Vector4){-1, 0, 0, 1}, WHITE),
        // Left (X-)
        R3D_MakeVertex((Vector3){-0.5f,  0.5f, -0.5f}, (Vector2){0, 1}, (Vector3){-1, 0, 0}, (Vector4){ 0, 0,-1, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f, -0.5f, -0.5f}, (Vector2){0, 0}, (Vector3){-1, 0, 0}, (Vector4){ 0, 0,-1, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f,  0.5f,  0.5f}, (Vector2){1, 1}, (Vector3){-1, 0, 0}, (Vector4){ 0, 0,-1, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f, -0.5f,  0.5f}, (Vector2){1, 0}, (Vector3){-1, 0, 0}, (Vector4){ 0, 0,-1, 1}, WHITE),
        // Right (X+)
        R3D_MakeVertex((Vector3){ 0.5f,  0.5f,  0.5f}, (Vector2){0, 1}, (Vector3){ 1, 0, 0}, (Vector4){ 0, 0, 1, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f, -0.5f,  0.5f}, (Vector2){0, 0}, (Vector3){ 1, 0, 0}, (Vector4){ 0, 0, 1, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f,  0.5f, -0.5f}, (Vector2){1, 1}, (Vector3){ 1, 0, 0}, (Vector4){ 0, 0, 1, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f, -0.5f, -0.5f}, (Vector2){1, 0}, (Vector3){ 1, 0, 0}, (Vector4){ 0, 0, 1, 1}, WHITE),
        // Top (Y+)
        R3D_MakeVertex((Vector3){-0.5f,  0.5f, -0.5f}, (Vector2){0, 0}, (Vector3){ 0, 1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f,  0.5f,  0.5f}, (Vector2){0, 1}, (Vector3){ 0, 1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f,  0.5f, -0.5f}, (Vector2){1, 0}, (Vector3){ 0, 1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f,  0.5f,  0.5f}, (Vector2){1, 1}, (Vector3){ 0, 1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
        // Bottom (Y-)
        R3D_MakeVertex((Vector3){-0.5f, -0.5f,  0.5f}, (Vector2){0, 0}, (Vector3){ 0,-1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){-0.5f, -0.5f, -0.5f}, (Vector2){0, 1}, (Vector3){ 0,-1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f, -0.5f,  0.5f}, (Vector2){1, 0}, (Vector3){ 0,-1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
        R3D_MakeVertex((Vector3){ 0.5f, -0.5f, -0.5f}, (Vector2){1, 1}, (Vector3){ 0,-1, 0}, (Vector4){ 1, 0, 0, 1}, WHITE),
    };

    static const GLuint CUBE_INDICES[] = {
        0,1,2, 2,1,3,
        6,5,4, 7,5,6,
        8,9,10, 10,9,11,
        12,13,14, 14,13,15,
        16,17,18, 18,17,19,
        20,21,22, 22,21,23
    };

    shape_load(R3D_GEOMETRY_SHAPE_CUBE, cube, R3D_ARRAY_SIZE(cube), CUBE_INDICES, R3D_ARRAY_SIZE(CUBE_INDICES));
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_geometry_init(void)
{
    memset(&G, 0, sizeof(G));

    pool_create(R3D_GEOMETRY_VERTICES, sizeof(R3D_Vertex), R3D_HINT(R3D_HINT_MESH_VERTEX_BUFFER_CAPACITY));
    pool_create(R3D_GEOMETRY_INDICES, sizeof(GLuint), R3D_HINT(R3D_HINT_MESH_INDEX_BUFFER_CAPACITY));

    glGenVertexArrays(1, &G.vao);
    glBindVertexArray(G.vao);
    attach_pool(R3D_GEOMETRY_VERTICES);
    attach_pool(R3D_GEOMETRY_INDICES);
    setup_instance_attribs();
    glBindVertexArray(0);

    load_shapes();

    return true;
}

void r3d_geometry_quit(void)
{
    if (G.vao) glDeleteVertexArrays(1, &G.vao);

    for (int i = 0; i < R3D_GEOMETRY_BUFFER_COUNT; i++)
    {
        if (G.pools[i].buffer) glDeleteBuffers(1, &G.pools[i].buffer);
        R3D_ARRAY_FREE(G.pools[i].free);
    }
}

bool r3d_geometry_alloc(r3d_geometry_buffer_t buffer, int count, int* outOffset)
{
    R3D_ASSERT(outOffset != NULL && count > 0);

    int offset = free_pop(&G.pools[buffer], count);
    *outOffset = (offset >= 0) ? offset : pool_take_end(buffer, count);

    return true;
}

bool r3d_geometry_realloc(r3d_geometry_buffer_t buffer, int* offset, int* count, int newCount, bool keepData)
{
    R3D_ASSERT(offset != NULL && count != NULL);
    R3D_ASSERT(*offset >= 0 && *count >= 0 && newCount > 0);

    geometry_pool_t* pool = &G.pools[buffer];

    if (newCount == *count)
    {
        return true;
    }

    // Shrink: the tail goes back to the free list
    if (newCount < *count)
    {
        r3d_geometry_free(buffer, *offset + newCount, *count - newCount);
        *count = newCount;
        return true;
    }

    int end = *offset + *count;
    int extra = newCount - *count;

    // Grow in place, into the following free block or at the end of the buffer
    if (free_take_at(pool, end, extra))
    {
        *count = newCount;
        return true;
    }

    if (end == pool->count)
    {
        pool_take_end(buffer, extra);
        *count = newCount;
        return true;
    }

    // Relocate
    int newOffset;
    r3d_geometry_alloc(buffer, newCount, &newOffset);

    if (keepData)
    {
        glBindBuffer(GL_COPY_READ_BUFFER, pool->buffer);
        glBindBuffer(GL_COPY_WRITE_BUFFER, pool->buffer);
        glCopyBufferSubData(
            GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER,
            (GLintptr)*offset * pool->elemSize,
            (GLintptr)newOffset * pool->elemSize,
            (GLsizeiptr)*count * pool->elemSize
        );
    }

    r3d_geometry_free(buffer, *offset, *count);

    *offset = newOffset;
    *count = newCount;
    return true;
}

void r3d_geometry_free(r3d_geometry_buffer_t buffer, int offset, int count)
{
    R3D_ASSERT(offset >= 0 && count > 0);
    free_insert(&G.pools[buffer], offset, count);
}

void r3d_geometry_upload(r3d_geometry_buffer_t buffer, int offset, const void* data, int count)
{
    const geometry_pool_t* pool = &G.pools[buffer];

    R3D_ASSERT(offset >= 0 && data != NULL && count > 0);
    R3D_ASSERT(offset + count <= pool->capacity);

    // Copy target, leaves the VAO bindings untouched
    glBindBuffer(GL_COPY_WRITE_BUFFER, pool->buffer);
    glBufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)offset * pool->elemSize, (GLsizeiptr)count * pool->elemSize, data);
}

void r3d_geometry_bind(void)
{
    glBindVertexArray(G.vao);
}

r3d_geometry_shape_t r3d_geometry_get_shape(r3d_geometry_shape_enum_t shape)
{
    return G.shapes[shape];
}

void r3d_geometry_draw(GLenum primitive, r3d_geometry_shape_t ranges, int instanceCount)
{
    const r3d_geometry_range_t* v = &ranges.vertices;
    const r3d_geometry_range_t* i = &ranges.indices;

    if (i->count == 0)
    {
        if (instanceCount > 0) glDrawArraysInstanced(primitive, v->offset, v->count, instanceCount);
        else glDrawArrays(primitive, v->offset, v->count);
        return;
    }

    void* indices = (void*)((size_t)i->offset * sizeof(GLuint));

    if (instanceCount > 0) glDrawElementsInstancedBaseVertex(primitive, i->count, GL_UNSIGNED_INT, indices, instanceCount, v->offset);
    else glDrawElementsBaseVertex(primitive, i->count, GL_UNSIGNED_INT, indices, v->offset);
}

void r3d_geometry_draw_shape(r3d_geometry_shape_enum_t shape)
{
    r3d_geometry_draw(GL_TRIANGLES, G.shapes[shape], 0);
}
