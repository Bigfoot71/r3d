/* character.c -- A small playground: character controller, paint decals and x-ray silhouette.
 *
 * - Kinematics: collision queries to move a capsule through a level, sliding along walls
 *   and climbing slopes. No physics engine: the program decides how things move.
 * - Decals: textures projected onto the level where you click.
 * - Stencil: the character stays visible as a silhouette behind walls.
 */

#include <r3d/r3d.h>
#include "common.h"

#define BOX_COUNT 6
#define MAX_SPLATS 64

#define GRAVITY     -20.0f
#define MOVE_SPEED  5.0f
#define JUMP_SPEED  8.0f

typedef struct {
    BoundingBox bounds;
    Color color;
} Box;

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Character");
    SetTargetFPS(60);

    R3D_Init();
    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_SMAA);
    R3D_TextureSampler sampler = R3D_TEXTURE_SAMPLER_BASE;
    sampler.wrapU = TEXTURE_WRAP_REPEAT;
    sampler.wrapV = TEXTURE_WRAP_REPEAT;
    sampler.anisotropy = 8.0f;
    R3D_SetDefaultTextureSampler(sampler);

    R3D_Cubemap sky = R3D_GenProceduralSky(512, R3D_PROCEDURAL_SKY_BASE);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    env->background.sky = sky;
    env->ambient.map = ambient;
    env->tonemap.mode = R3D_TONEMAP_ACES;
    env->ssao.enabled = true;

    R3D_Light sun = R3D_CreateDirLight((Vector3) {-1, -1.5f, -0.7f}, WHITE, 2.5f);
    R3D_ShadowMap sunShadow = R3D_LoadShadowMap(R3D_LIGHT_DIR, 4096);
    sunShadow.softness = 0.1f;

    // --- Level: a ground, some boxes and a slope ---
    // Each element exists twice, a mesh to draw, and a shape to collide with
    // (a box, or the mesh data kept in CPU memory)

    R3D_AlbedoMap grid = R3D_LoadAlbedoMap(RESOURCES_PATH "images/placeholder.png", WHITE);

    R3D_Mesh ground = R3D_GenMeshPlane(100, 100, 1, 1);
    R3D_Material groundMat = R3D_GetDefaultMaterial();
    groundMat.albedo = grid;
    groundMat.uvScale = (Vector2) {50, 50};
    BoundingBox groundBox = {{-50, -1, -50}, {50, 0, 50}};

    Box boxes[BOX_COUNT] = {
        {{{-6.0f, 0.0f, -7.0f}, {6.0f, 3.0f, -6.4f}}, {230, 120, 90, 255}},     // Back wall
        {{{ 4.0f, 0.0f,  0.0f}, {7.0f, 1.0f,  3.0f}}, {110, 170, 230, 255}},    // Low platform
        {{{ 7.0f, 0.0f,  3.5f}, {9.0f, 2.0f,  5.5f}}, {110, 170, 230, 255}},    // High platform
        {{{-4.5f, 0.0f, -0.5f}, {-3.5f, 4.0f, 0.5f}}, {240, 200, 90, 255}},     // Pillar
        {{{-7.0f, 0.0f,  2.0f}, {-6.4f, 1.6f, 8.0f}}, {230, 120, 90, 255}},     // Side wall
        {{{-1.0f, 0.0f, -4.0f}, {1.0f, 2.5f, -3.4f}}, {150, 210, 120, 255}},    // Wall to hide behind
    };

    // A generated cube of size 1, scaled to each box when drawn
    R3D_Mesh cube = R3D_GenMeshCube(1, 1, 1);
    R3D_Material boxMat = R3D_GetDefaultMaterial();

    R3D_MeshData slopeData = R3D_GenMeshDataSlope(3, 2, 4, (Vector3) {0, 1, 1});
    R3D_Mesh slope = R3D_LoadMesh(R3D_PRIMITIVE_TRIANGLES, slopeData, NULL);
    Matrix slopeTransform = MatrixTranslate(5.5f, 1.0f, 7.0f);

    // --- Character: a capsule, the shape used by most character controllers ---
    // 'start' and 'end' are the centers of its two half spheres

    R3D_Capsule capsule = {.start = {0, 0.4f, 3}, .end = {0, 1.4f, 3}, .radius = 0.4f};
    R3D_Mesh capsuleMesh = R3D_GenMeshCapsule(0.4f, 1.0f, 32, 32);
    Vector3 velocity = {0};

    // Stencil: the solid pass marks the visible pixels of the character, the ghost pass is
    // drawn through walls (depth test always passes) but only where the mark is missing
    R3D_Material solidMat = R3D_GetDefaultMaterial();
    solidMat.albedo.color = (Color) {70, 140, 255, 255};
    solidMat.orm.roughness = 0.3f;
    solidMat.stencil.mode = R3D_COMPARE_ALWAYS;
    solidMat.stencil.ref = 1;
    solidMat.stencil.opPass = R3D_STENCIL_REPLACE;

    R3D_Material ghostMat = R3D_GetDefaultMaterial();
    ghostMat.albedo.color = (Color) {120, 190, 255, 90};
    ghostMat.unlit = true;
    ghostMat.transparencyMode = R3D_TRANSPARENCY_BLEND;
    ghostMat.depth.mode = R3D_COMPARE_ALWAYS;
    ghostMat.stencil.mode = R3D_COMPARE_NOTEQUAL;
    ghostMat.stencil.ref = 1;

    // --- Paint splats ---

    R3D_Decal splat = R3D_DECAL_BASE;
    splat.albedo = R3D_LoadAlbedoMap(RESOURCES_PATH "images/decal.png", WHITE);
    splat.normal = R3D_LoadNormalMap(RESOURCES_PATH "images/decal_normal.png", 1.0f);
    splat.normalThreshold = 60.0f;  // Not drawn on surfaces too tilted from the projection
    splat.fadeWidth = 15.0f;

    Matrix splatTransforms[MAX_SPLATS];
    int splatCount = 0;

    OrbitCamera orbit = {.distance = 8, .yaw = 0, .pitch = 25, .autoSpeed = 0};

    while (!WindowShouldClose())
    {
        float dt = GetFrameTime();

        // --- Movement input, relative to the camera ---

        float yaw = orbit.yaw * DEG2RAD;
        Vector3 forward = {-sinf(yaw), 0, -cosf(yaw)};
        Vector3 right = {cosf(yaw), 0, -sinf(yaw)};

        Vector3 input = Vector3Add(
            Vector3Scale(forward, (float)(IsKeyDown(KEY_W) - IsKeyDown(KEY_S))),
            Vector3Scale(right, (float)(IsKeyDown(KEY_D) - IsKeyDown(KEY_A)))
        );
        input = Vector3Normalize(input);

        // --- Grounded: is there something right below the capsule? ---

        Vector3 down = {0, -1, 0};
        bool grounded = R3D_CheckCapsuleSupportBoundingBox(capsule, down, 0.05f, groundBox, NULL)
                     || R3D_CheckCapsuleSupportMesh(capsule, down, 0.2f, slopeData, slopeTransform, NULL);
        for (int i = 0; i < BOX_COUNT; i++)
        {
            grounded |= R3D_CheckCapsuleSupportBoundingBox(capsule, down, 0.05f, boxes[i].bounds, NULL);
        }

        if (grounded && velocity.y <= 0.0f) velocity.y = IsKeyPressed(KEY_SPACE) ? JUMP_SPEED : 0.0f;
        else velocity.y += GRAVITY * dt;

        // --- Move: the motion is cut where it would hit something, sliding along obstacles ---

        Vector3 motion = Vector3Scale(input, MOVE_SPEED * dt);
        motion.y = velocity.y * dt;

        motion = R3D_SlideCapsuleBoundingBox(capsule, motion, groundBox, NULL);
        motion = R3D_SlideCapsuleMesh(capsule, motion, slopeData, slopeTransform, NULL);
        for (int i = 0; i < BOX_COUNT; i++)
        {
            motion = R3D_SlideCapsuleBoundingBox(capsule, motion, boxes[i].bounds, NULL);
        }

        capsule.start = Vector3Add(capsule.start, motion);
        capsule.end = Vector3Add(capsule.end, motion);

        Vector3 center = Vector3Lerp(capsule.start, capsule.end, 0.5f);
        orbit.target = Vector3Add(center, (Vector3) {0, 0.8f, 0});
        Camera3D camera = OrbitCamera_Update(&orbit);

        // --- Paint: a ray cast from the mouse, the nearest hit receives a splat ---

        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
        {
            Ray ray = GetScreenToWorldRay(GetMousePosition(), camera);

            RayCollision hit = R3D_RaycastBoundingBox(ray, groundBox);
            RayCollision other = R3D_RaycastMesh(ray, slopeData, slopeTransform);
            if (other.hit && (!hit.hit || other.distance < hit.distance)) hit = other;
            for (int i = 0; i < BOX_COUNT; i++)
            {
                other = R3D_RaycastBoundingBox(ray, boxes[i].bounds);
                if (other.hit && (!hit.hit || other.distance < hit.distance)) hit = other;
            }

            if (hit.hit)
            {
                // A decal projects along its Y axis, it is turned to face the surface
                Quaternion spin = QuaternionFromAxisAngle((Vector3) {0, 1, 0}, (float)GetRandomValue(0, 360) * DEG2RAD);
                Quaternion align = QuaternionFromVector3ToVector3((Vector3) {0, 1, 0}, hit.normal);
                Matrix rotation = QuaternionToMatrix(QuaternionMultiply(align, spin));

                int index = splatCount++ % MAX_SPLATS;
                splatTransforms[index] = MatrixMultiply(MatrixMultiply(MatrixScale(1.2f, 0.5f, 1.2f), rotation), MatrixTranslate(hit.point.x, hit.point.y, hit.point.z));
            }
        }

        BeginDrawing();

            R3D_Begin(camera);

                R3D_PushLightEx(sun, sunShadow, true);

                R3D_DrawMesh(ground, groundMat, Vector3Zero(), 1.0f);
                boxMat.albedo.color = (Color) {190, 190, 200, 255};
                R3D_DrawMeshPro(slope, boxMat, slopeTransform);

                for (int i = 0; i < BOX_COUNT; i++)
                {
                    BoundingBox b = boxes[i].bounds;
                    boxMat.albedo.color = boxes[i].color;
                    Vector3 size = Vector3Subtract(b.max, b.min);
                    Vector3 middle = Vector3Lerp(b.min, b.max, 0.5f);
                    R3D_DrawMeshEx(cube, boxMat, middle, QuaternionIdentity(), size);
                }

                for (int i = 0; i < splatCount && i < MAX_SPLATS; i++)
                {
                    R3D_DrawDecalPro(splat, splatTransforms[i]);
                }

                R3D_DrawMesh(capsuleMesh, solidMat, center, 1.0f);
                R3D_DrawMesh(capsuleMesh, ghostMat, center, 1.0f);

            R3D_End();

            UI_Hint("WASD to move, space to jump, right click to paint, drag to turn the camera");

        EndDrawing();
    }

    R3D_UnloadDecalMaps(splat);
    R3D_UnloadMeshData(slopeData);
    R3D_UnloadMesh(slope);
    R3D_UnloadMesh(capsuleMesh);
    R3D_UnloadMesh(cube);
    R3D_UnloadMesh(ground);
    R3D_UnloadAlbedoMap(grid);
    R3D_UnloadShadowMap(sunShadow);
    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_Close();

    CloseWindow();

    return 0;
}
