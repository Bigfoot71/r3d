/* basics.cpp -- A minimal r3d program in C++, mainly to check that the headers build as C++.
 *
 * See basics.c to get started.
 */

#include <r3d/r3d.h>
#include <raymath.h>

int main()
{
    // Initialize window
    InitWindow(1152, 648, "[r3d] - Basics (C++)");
    SetTargetFPS(60);

    // Initialize R3D
    R3D_Init();

    // Create meshes
    R3D_Mesh plane = R3D_GenMeshPlane(1000, 1000, 1, 1);
    R3D_Mesh sphere = R3D_GenMeshSphere(0.5f, 64, 64);
    R3D_Material material = R3D_GetDefaultMaterial();

    // Setup environment
    R3D_GetEnvironment(NULL)->ambient.color = Color{40, 40, 40, 255};

    // Create light
    R3D_Light light = R3D_CreateSpotLight({0, 10, 5}, {0, -1, -0.5f}, 50.0f, WHITE, 1.0f);
    R3D_ShadowMap shadow = R3D_LoadShadowMap(R3D_LIGHT_SPOT, 2048);
    shadow.softness = 0.04f;

    // Setup camera
    Camera3D camera = {};
    camera.position = {0, 2, 2};
    camera.target   = {0, 0, 0};
    camera.up       = {0, 1, 0};
    camera.fovy     = 60;

    // Main loop
    while (!WindowShouldClose())
    {
        UpdateCamera(&camera, CAMERA_ORBITAL);

        BeginDrawing();
            ClearBackground(RAYWHITE);

            R3D_Begin(camera);
                R3D_PushLightEx(light, shadow, false);
                R3D_DrawMesh(plane, material, {0, -0.5f, 0}, 1.0f);
                R3D_DrawMesh(sphere, material, {}, 1.0f);
            R3D_End();

        EndDrawing();
    }

    // Cleanup
    R3D_UnloadMesh(sphere);
    R3D_UnloadMesh(plane);
    R3D_Close();

    CloseWindow();

    return 0;
}
