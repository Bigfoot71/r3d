#include <r3d/r3d.h>
#include <raymath.h>

#ifndef RESOURCES_PATH
#	define RESOURCES_PATH "./"
#endif

int main(void)
{
    // Initialize window
    InitWindow(1152, 648, "[r3d] - Sponza example");
    SetTargetFPS(60);

    // Initialize R3D
    R3D_Init();

    // Post-processing setup
    R3D_ENVIRONMENT_SET(bloom.mode, R3D_BLOOM_MIX);
    R3D_ENVIRONMENT_SET(ssil.giIntensity, 8.0f);
    R3D_ENVIRONMENT_SET(ssgi.intensity, 8.0f);
    R3D_ENVIRONMENT_SET(ssao.enabled, true);

    // Background and ambient
    R3D_ENVIRONMENT_SET(background.color, SKYBLUE);
    R3D_ENVIRONMENT_SET(ambient.color, GRAY);

    // Load Sponza model
    R3D_SetTextureFilter(TEXTURE_FILTER_ANISOTROPIC_8X);
    R3D_Model sponza = R3D_LoadModel(RESOURCES_PATH "models/Sponza.glb");

    // Setup lights
    R3D_Light lights[2];
    R3D_ShadowMap shadows[2];
    for (int i = 0; i < 2; i++)
    {
        lights[i] = R3D_CreateOmniLight((Vector3) {i ? -5.0f : 5.0f, 5.0f, 0.0f}, 16.0f, WHITE, 4.0f);
        shadows[i] = R3D_LoadShadowMap(R3D_LIGHT_OMNI);
    }

    // Setup camera
    Camera3D camera = {
        .position = {8.0f, 1.0f, 0.5f},
        .target   = {0.0f, 2.0f, -2.0f},
        .up       = {0.0f, 1.0f, 0.0f},
        .fovy     = 60.0f
    };

    // Capture mouse
    DisableCursor();

    // Main loop
    while (!WindowShouldClose())
    {
        UpdateCamera(&camera, CAMERA_FREE);

        // Toggle SSAO
        if (IsKeyPressed(KEY_ONE))
        {
            R3D_ENVIRONMENT_SET(ssao.enabled, !R3D_ENVIRONMENT_GET(ssao.enabled));
        }

        // Toggle SSIL
        if (IsKeyPressed(KEY_TWO))
        {
            R3D_ENVIRONMENT_SET(ssil.enabled, !R3D_ENVIRONMENT_GET(ssil.enabled));
        }

        // Toggle SSGI
        if (IsKeyPressed(KEY_THREE))
        {
            R3D_ENVIRONMENT_SET(ssgi.enabled, !R3D_ENVIRONMENT_GET(ssgi.enabled));
        }

        // Toggle SSR
        if (IsKeyPressed(KEY_FOUR))
        {
            R3D_ENVIRONMENT_SET(ssr.enabled, !R3D_ENVIRONMENT_GET(ssr.enabled));
        }

        // Toggle fog
        if (IsKeyPressed(KEY_FIVE))
        {
            R3D_ENVIRONMENT_SET(fog.mode, R3D_ENVIRONMENT_GET(fog.mode) == R3D_FOG_DISABLED ? R3D_FOG_EXP : R3D_FOG_DISABLED);
        }

        // Swtich anti aliasing mode
        if (IsKeyPressed(KEY_F))
        {
            R3D_AntiAliasingMode aaMode = R3D_GetAntiAliasingMode(NULL);
            R3D_SetAntiAliasingMode(NULL, (aaMode + 1) % 3);
        }

        // Swtich anti aliasing preset
        if (IsKeyPressed(KEY_G))
        {
            R3D_AntiAliasingPreset aaPreset = R3D_GetAntiAliasingPreset(NULL);
            R3D_SetAntiAliasingPreset(NULL, (aaPreset + 1) % R3D_ANTI_ALIASING_PRESET_COUNT);
        }

        // Swtich tonemapping
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            R3D_Tonemap mode = R3D_ENVIRONMENT_GET(tonemap.mode);
            R3D_ENVIRONMENT_SET(tonemap.mode, (mode + R3D_TONEMAP_COUNT - 1) % R3D_TONEMAP_COUNT);
        }
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
        {
            R3D_Tonemap mode = R3D_ENVIRONMENT_GET(tonemap.mode);
            R3D_ENVIRONMENT_SET(tonemap.mode, (mode + 1) % R3D_TONEMAP_COUNT);
        }

        BeginDrawing();
            ClearBackground(RAYWHITE);

            // Draw Sponza model
            R3D_Begin(camera);
                R3D_PushLightEx(lights[0], shadows[0], false);
                R3D_PushLightEx(lights[1], shadows[1], false);
                R3D_DrawModel(sponza, Vector3Zero(), 1.0f);
            R3D_End();

            // Draw lights
            BeginMode3D(camera);
                DrawSphere(lights[0].position, 0.2f, WHITE);
                DrawSphere(lights[1].position, 0.2f, WHITE);
            EndMode3D();

            // Display tonemapping
            R3D_Tonemap tonemap = R3D_ENVIRONMENT_GET(tonemap.mode);
            const char* tonemapText = "";
            switch (tonemap)
            {
            case R3D_TONEMAP_LINEAR:    tonemapText = "< TONEMAP LINEAR >"; break;
            case R3D_TONEMAP_REINHARD:  tonemapText = "< TONEMAP REINHARD >"; break;
            case R3D_TONEMAP_FILMIC:    tonemapText = "< TONEMAP FILMIC >"; break;
            case R3D_TONEMAP_ACES:      tonemapText = "< TONEMAP ACES >"; break;
            case R3D_TONEMAP_AGX:       tonemapText = "< TONEMAP AGX >"; break;
            default: break;
            }
            DrawText(tonemapText, GetScreenWidth() - MeasureText(tonemapText, 20) - 10, 10, 20, LIME);

            // Display anti aliasing mode
            R3D_AntiAliasingMode aaMode = R3D_GetAntiAliasingMode(NULL);
            const char* aaModeText = "";
            switch (aaMode)
            {
            case R3D_ANTI_ALIASING_MODE_NONE: aaModeText = "AA: NONE"; break;
            case R3D_ANTI_ALIASING_MODE_FXAA: aaModeText = "AA: FXAA"; break;
            case R3D_ANTI_ALIASING_MODE_SMAA: aaModeText = "AA: SMAA"; break;
            default: break;
            }
            DrawText(aaModeText, 10, GetScreenHeight() - 30, 20, LIME);

            // Display anti aliasing preset
            R3D_AntiAliasingPreset aaPreset = R3D_GetAntiAliasingPreset(NULL);
            const char* aaPresetText = "";
            switch (aaPreset)
            {
            case R3D_ANTI_ALIASING_PRESET_LOW:    aaPresetText = "- Low"; break;
            case R3D_ANTI_ALIASING_PRESET_MEDIUM: aaPresetText = "- Medium"; break;
            case R3D_ANTI_ALIASING_PRESET_HIGH:   aaPresetText = "- High"; break;
            case R3D_ANTI_ALIASING_PRESET_ULTRA:  aaPresetText = "- Ultra"; break;
            default: break;
            }
            DrawText(aaPresetText, MeasureText(aaModeText, 20) + 20, GetScreenHeight() - 30, 20, LIME);

            DrawFPS(10, 10);
        EndDrawing();
    }

    // Cleanup
    R3D_UnloadModel(sponza, true);
    R3D_Close();

    CloseWindow();

    return 0;
}
