#include <r3d/r3d.h>
#include <raymath.h>
#include <stdint.h>
#include <stddef.h>

#define INSTANCE_COUNT 1000

typedef struct PackedRotation {
    int16_t x, y, z, w;
} PackedRotation;

typedef struct PackedScale {
    uint16_t x, y, z;
} PackedScale;

int main(void)
{
    // Initialize window
    InitWindow(1152, 648, "[r3d] - Instanced rendering example");
    SetTargetFPS(60);

    // Initialize R3D
    R3D_Init();

    // Set ambient light
    R3D_ENVIRONMENT_SET(ambient.color, GRAY);

    // Create cube mesh and default material
    R3D_Mesh mesh = R3D_GenMeshCube(1, 1, 1);
    R3D_Material material = R3D_GetDefaultMaterial();

    R3D_InstanceLayout layout = {
        .formats = {
            R3D_INSTANCE_FORMAT_FLOAT32,    // position
            R3D_INSTANCE_FORMAT_SNORM16,    // rotation quaternion
            R3D_INSTANCE_FORMAT_FLOAT16,    // scale
            R3D_INSTANCE_FORMAT_UNORM8,     // color
        },
        .flags = R3D_INSTANCE_POSITION |
                 R3D_INSTANCE_ROTATION |
                 R3D_INSTANCE_SCALE |
                 R3D_INSTANCE_COLOR,
    };

    R3D_InstanceBuffer instances = R3D_LoadInstanceBufferEx(INSTANCE_COUNT, layout);

    Vector3* positions = R3D_MapInstances(instances, R3D_INSTANCE_POSITION, false);
    PackedRotation* rotations = R3D_MapInstances(instances, R3D_INSTANCE_ROTATION, false);
    PackedScale* scales = R3D_MapInstances(instances, R3D_INSTANCE_SCALE, false);
    Color* colors = R3D_MapInstances(instances, R3D_INSTANCE_COLOR, false);

    for (int i = 0; i < INSTANCE_COUNT; i++)
    {
        positions[i] = (Vector3) {
            (float)GetRandomValue(-50000, 50000) / 1000.0f,
            (float)GetRandomValue(-50000, 50000) / 1000.0f,
            (float)GetRandomValue(-50000, 50000) / 1000.0f
        };

        Quaternion rotation = QuaternionFromEuler(
            (float)GetRandomValue(-314000, 314000) / 100000.0f,
            (float)GetRandomValue(-314000, 314000) / 100000.0f,
            (float)GetRandomValue(-314000, 314000) / 100000.0f
        );

        rotations[i] = (PackedRotation) {
            R3D_PackSnorm16(rotation.x),
            R3D_PackSnorm16(rotation.y),
            R3D_PackSnorm16(rotation.z),
            R3D_PackSnorm16(rotation.w)
        };

        Vector3 scale = {
            (float)GetRandomValue(100, 2000) / 1000.0f,
            (float)GetRandomValue(100, 2000) / 1000.0f,
            (float)GetRandomValue(100, 2000) / 1000.0f
        };

        scales[i] = (PackedScale) {
            R3D_PackFloat16(scale.x),
            R3D_PackFloat16(scale.y),
            R3D_PackFloat16(scale.z)
        };

        colors[i] = ColorFromHSV(
            (float)GetRandomValue(0, 360000) / 1000.0f,
            1.0f,
            1.0f
        );
    }

    R3D_UnmapInstances(
        instances,
        R3D_INSTANCE_POSITION |
        R3D_INSTANCE_ROTATION |
        R3D_INSTANCE_SCALE |
        R3D_INSTANCE_COLOR
    );

    // Create directional light
    R3D_Light light = R3D_CreateDirLight((Vector3) {0, -1, 0}, WHITE, 1.0f);

    // Setup camera
    Camera3D camera = {
        .position = {0, 2, 2},
        .target   = {0, 0, 0},
        .up       = {0, 1, 0},
        .fovy     = 60
    };

    // Capture mouse
    DisableCursor();

    // Main loop
    while (!WindowShouldClose())
    {
        UpdateCamera(&camera, CAMERA_FREE);

        BeginDrawing();
            ClearBackground(RAYWHITE);

            R3D_Begin(camera);
                R3D_PushLight(light);
                R3D_DrawMeshInstanced(mesh, material, instances, INSTANCE_COUNT);
            R3D_End();

            DrawFPS(10, 10);
        EndDrawing();
    }

    // Cleanup
    R3D_UnloadInstanceBuffer(instances);
    R3D_UnloadMaterial(material);
    R3D_UnloadMesh(mesh);
    R3D_Close();

    CloseWindow();

    return 0;
}
