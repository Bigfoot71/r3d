#include <r3d/r3d.h>
#include <raymath.h>
#include <stddef.h>

static const char* GetAspectModeName(R3D_AspectMode mode);
static const char* GetUpscaleModeName(R3D_UpscaleMode mode);

int main(void)
{
    // Initialize window
    InitWindow(1152, 648, "[r3d] - Resize example");
    SetWindowState(FLAG_WINDOW_RESIZABLE);
    SetTargetFPS(60);

    // Initialize R3D
    R3D_Init();

    // Create sphere mesh and materials
    R3D_Mesh sphere = R3D_GenMeshSphere(0.5f, 64, 64);
    R3D_Material materials[5];
    for (int i = 0; i < 5; i++)
    {
        materials[i] = R3D_GetDefaultMaterial();
        materials[i].albedo.color = ColorFromHSV((float)i / 5 * 330, 1.0f, 1.0f);
    }

    // Setup directional light
    R3D_Light light = R3D_CreateDirLight((Vector3) {0, 0, -1}, WHITE, 1.0f);

    // Setup camera
    Camera3D camera = {
        .position = {0, 2, 2},
        .target   = {0, 0, 0},
        .up       = {0, 1, 0},
        .fovy     = 60
    };

    // Current presentation state
    const float scales[] = {1.0f, 0.5f, 0.25f};
    int scaleIndex = 0;
    bool fixedSize = false;
    R3D_AspectMode aspect = R3D_ASPECT_EXPAND;
    R3D_UpscaleMode upscale = R3D_UPSCALE_NEAREST;

    // Main loop
    while (!WindowShouldClose())
    {
        UpdateCamera(&camera, CAMERA_ORBITAL);

        // Cycle render scale
        if (IsKeyPressed(KEY_S))
        {
            scaleIndex = (scaleIndex + 1) % 3;
            R3D_SetRenderScale(NULL, scales[scaleIndex]);
        }

        // Toggle fixed render size
        if (IsKeyPressed(KEY_T))
        {
            fixedSize = !fixedSize;
            R3D_SetRenderSize(NULL, fixedSize ? 320 : 0, fixedSize ? 180 : 0);
        }

        // Toggle aspect keep (fixed render size only)
        if (IsKeyPressed(KEY_R))
        {
            aspect = (aspect + 1) % 2;
            R3D_SetAspectMode(NULL, aspect);
        }

        // Cycle upscale filter
        if (IsKeyPressed(KEY_F))
        {
            upscale = (upscale + 1) % 4;
            R3D_SetUpscaleMode(NULL, upscale);
        }

        BeginDrawing();
            ClearBackground(BLACK);

            // Draw spheres
            R3D_Begin(camera);
                R3D_PushLight(light);
                for (int i = 0; i < 5; i++)
                {
                    R3D_DrawMesh(sphere, materials[i], (Vector3) {(float)i - 2, 0, 0}, 1.0f);
                }
            R3D_End();

            // Draw info
            if (fixedSize)
            {
                DrawText("[T] Render size: fixed 320x180", 10, 10, 20, RAYWHITE);
                DrawText(TextFormat("[R] Aspect mode: %s", GetAspectModeName(aspect)), 10, 40, 20, RAYWHITE);
            }
            else
            {
                DrawText(TextFormat("[T][S] Render scale: %.2f", scales[scaleIndex]), 10, 10, 20, RAYWHITE);
            }
            DrawText(TextFormat("[F] Upscale filter: %s", GetUpscaleModeName(upscale)), 10, 70, 20, RAYWHITE);

        EndDrawing();
    }

    // Cleanup
    R3D_UnloadMesh(sphere);
    R3D_Close();

    CloseWindow();

    return 0;
}

const char* GetAspectModeName(R3D_AspectMode mode)
{
    switch (mode)
    {
    case R3D_ASPECT_EXPAND: return "EXPAND";
    case R3D_ASPECT_KEEP: return "KEEP";
    }
    return "UNKNOWN";
}

const char* GetUpscaleModeName(R3D_UpscaleMode mode)
{
    switch (mode)
    {
    case R3D_UPSCALE_NEAREST: return "NEAREST";
    case R3D_UPSCALE_LINEAR: return "LINEAR";
    case R3D_UPSCALE_BICUBIC: return "BICUBIC";
    case R3D_UPSCALE_LANCZOS: return "LANCZOS";
    }
    return "UNKNOWN";
}
