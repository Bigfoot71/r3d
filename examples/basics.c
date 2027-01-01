/* basics.c -- The minimal r3d program: a model lit by its environment.
 *
 * Start here. A program loads its resources once, then draws them every frame
 * between R3D_Begin() and R3D_End(). Two resources are enough for a realistic image:
 *   - A model: its shape (meshes) and materials (textures telling how its surface reacts to light)
 *   - An HDR panorama: a 360 degree photo of a real place, recording the light from every direction
 */

#include <r3d/r3d.h>
#include "common.h"

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Basics");
    SetTargetFPS(60);

    // r3d needs the OpenGL context created by raylib, so it is initialized after the window
    R3D_Init();

    // The environment holds the background, the ambient light and the effects of a viewport,
    // NULL being the default viewport
    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_SMAA);
    R3D_TextureSampler sampler = R3D_TEXTURE_SAMPLER_BASE;
    sampler.anisotropy = 8.0f;
    R3D_SetDefaultTextureSampler(sampler);

    // The model comes with its meshes, materials and textures
    R3D_Model helmet = R3D_LoadModel(RESOURCES_PATH "models/DamagedHelmet.glb");

    // The panorama is drawn behind the model, and turned into the light reaching it from every
    // direction (the "ambient map"): its reflections and shading come from the place itself
    R3D_Cubemap sky = R3D_LoadCubemap(RESOURCES_PATH "panorama/outdoor.hdr", R3D_CUBEMAP_LAYOUT_AUTO_DETECT);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    env->background.sky = sky;
    env->ambient.map = ambient;

    // Light values are turned into screen colors like a camera would (tonemapping),
    // and the brightest parts glow a little (bloom)
    env->tonemap.mode = R3D_TONEMAP_AGX;
    env->bloom.mode = R3D_BLOOM_MIX;
    env->bloom.intensity = 0.15f;

    OrbitCamera orbit = {.distance = 3.2f, .yaw = 30, .pitch = 10, .autoSpeed = 8};

    while (!WindowShouldClose())
    {
        Camera3D camera = OrbitCamera_Update(&orbit);

        BeginDrawing();

            // Draws between R3D_Begin() and R3D_End() are recorded, R3D_End() renders them all at once
            R3D_Begin(camera);
                R3D_DrawModel(helmet, Vector3Zero(), 1.0f);
            R3D_End();

            UI_Hint("Drag with the left mouse button to turn around, scroll to zoom");

        EndDrawing();
    }

    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_UnloadModel(helmet, true);
    R3D_Close();

    CloseWindow();

    return 0;
}
