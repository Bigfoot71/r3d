/* viewports.c -- Several views of one scene: split screen and a minimap rendered to a texture.
 *
 * A viewport holds what a view needs to render, like its intermediate images, the history
 * of its temporal effects... R3D_Begin() uses the default viewport and draws to the
 * screen, R3D_BeginPro() chooses the viewport, the target and the area to draw into.
 *
 * Each view is a full render, the scene is pushed again between each Begin/End,
 * with the environment (background, ambient light, effects) of its viewport.
 */

#include <r3d/r3d.h>
#include "common.h"

#define BUILDINGS 144

/* Pushes the scene, called by every view */
static void DrawScene(R3D_Mesh cube, R3D_Material buildingMat, R3D_InstanceBuffer buildings,
                      R3D_Mesh ground, R3D_Material groundMat, R3D_Mesh drone, R3D_Material droneMat,
                      R3D_Light sun, R3D_ShadowMap sunShadow, R3D_Light droneLight)
{
    R3D_PushLightEx(sun, sunShadow, true);
    R3D_PushLight(droneLight);
    R3D_DrawMesh(ground, groundMat, Vector3Zero(), 1.0f);
    R3D_DrawMeshInstanced(cube, buildingMat, buildings, BUILDINGS);
    R3D_DrawMesh(drone, droneMat, droneLight.position, 1.0f);
}

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Viewports");
    SetTargetFPS(60);

    R3D_Init();
    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_FXAA);

    // --- Extra viewports ---
    // Their capacity is the largest size they can render (the default viewport covers the whole monitor)
    // Settings like anti-aliasing are per viewport

    R3D_Viewport* rightView = R3D_LoadViewport(GetMonitorWidth(GetCurrentMonitor()), GetMonitorHeight(GetCurrentMonitor()));
    R3D_SetAntiAliasingMode(rightView, R3D_ANTI_ALIASING_MODE_FXAA);

    R3D_Viewport* minimapView = R3D_LoadViewport(256, 256);
    RenderTexture minimap = LoadRenderTexture(256, 256);

    // --- Scene: a small city and a drone carrying a light ---

    R3D_ProceduralSky skyParams = R3D_PROCEDURAL_SKY_BASE;
    skyParams.skyTopColor = (Color) {50, 100, 185, 255};
    skyParams.skyHorizonColor = (Color) {185, 205, 225, 255};
    skyParams.groundHorizonColor = skyParams.skyHorizonColor;
    skyParams.groundBottomColor = (Color) {90, 95, 100, 255};

    R3D_Cubemap sky = R3D_GenProceduralSky(512, skyParams);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    env->background.sky = sky;
    env->ambient.map = ambient;
    env->tonemap.mode = R3D_TONEMAP_AGX;
    env->bloom.mode = R3D_BLOOM_MIX;

    // Each viewport has its own environment
    // The right view copies the main one, the minimap gets a plain background and no bloom
    R3D_SetEnvironment(rightView, env);
    R3D_SetEnvironment(minimapView, env);

    R3D_EnvBackground mapBackground = R3D_ENV_BACKGROUND_BASE;
    mapBackground.color = (Color) {40, 45, 50, 255};
    R3D_SetBackground(minimapView, mapBackground);
    R3D_SetBloom(minimapView, R3D_ENV_BLOOM_BASE);

    R3D_Light sun = R3D_CreateDirLight((Vector3) {-1, -2, -0.5f}, WHITE, 2.5f);
    R3D_ShadowMap sunShadow = R3D_LoadShadowMap(R3D_LIGHT_DIR, 4096);

    R3D_Mesh ground = R3D_GenMeshPlane(1000, 1000, 1, 1);
    R3D_Material groundMat = R3D_GetDefaultMaterial();
    groundMat.albedo.color = (Color) {90, 95, 100, 255};

    R3D_Mesh cube = R3D_GenMeshCube(1, 1, 1);
    R3D_Material buildingMat = R3D_GetDefaultMaterial();
    buildingMat.orm.roughness = 0.6f;

    R3D_InstanceBuffer buildings = R3D_LoadInstanceBuffer(BUILDINGS, R3D_INSTANCE_POSITION | R3D_INSTANCE_SCALE | R3D_INSTANCE_COLOR);
    Vector3* positions = R3D_MapInstances(buildings, R3D_INSTANCE_POSITION, false);
    Vector3* scales = R3D_MapInstances(buildings, R3D_INSTANCE_SCALE, false);
    Color* colors = R3D_MapInstances(buildings, R3D_INSTANCE_COLOR, false);
    for (int i = 0; i < BUILDINGS; i++)
    {
        float height = (float)GetRandomValue(2, 12);
        positions[i] = (Vector3) {(i % 12 - 5.5f) * 6.0f, height / 2, (i / 12 - 5.5f) * 6.0f};
        scales[i] = (Vector3) {4.0f, height, 4.0f};
        colors[i] = ColorFromHSV((float)GetRandomValue(180, 240), 0.15f, (float)GetRandomValue(55, 90) / 100.0f);
    }
    R3D_UnmapInstances(buildings, R3D_INSTANCE_POSITION | R3D_INSTANCE_SCALE | R3D_INSTANCE_COLOR);

    R3D_Mesh drone = R3D_GenMeshSphere(0.4f, 16, 32);
    R3D_Material droneMat = R3D_GetDefaultMaterial();
    droneMat.emission.color = ORANGE;
    droneMat.emission.energy = 3.0f;
    R3D_Light droneLight = R3D_CreateOmniLight(Vector3Zero(), 20.0f, ORANGE, 6.0f);

    // --- Cameras ---

    R3D_Camera chaseCam = R3D_CAMERA_BASE;
    OrbitCamera orbit = {.distance = 55, .yaw = 30, .pitch = 35, .autoSpeed = 5};

    // Orthographic: no perspective, 'fovy' is the height of the view in world units
    R3D_Camera mapCam = R3D_CAMERA_BASE;
    mapCam.projection = R3D_PROJECTION_ORTHOGRAPHIC;
    mapCam.fovy = 80.0;
    mapCam.position = (Vector3) {0, 60, 0};
    R3D_CameraLookAt(&mapCam, Vector3Zero(), (Vector3) {0, 0, -1});

    bool split = true;
    bool showMap = true;

    while (!WindowShouldClose())
    {
        float time = (float)GetTime();

        // The drone flies above the roofs
        droneLight.position = (Vector3) {30.0f * sinf(0.21f * time), 14.0f + sinf(time), 24.0f * sinf(0.34f * time)};

        // Chase camera: behind and above the drone, looking at it
        Vector3 ahead = {30.0f * sinf(0.21f * (time + 1.0f)), 14.0f, 24.0f * sinf(0.34f * (time + 1.0f))};
        Vector3 back = Vector3Normalize(Vector3Subtract(droneLight.position, ahead));
        chaseCam.position = Vector3Add(droneLight.position, Vector3Add(Vector3Scale(back, 8.0f), (Vector3) {0, 4.0f, 0}));
        R3D_CameraLookAt(&chaseCam, droneLight.position, (Vector3) {0, 1, 0});

        Camera3D orbitCam = OrbitCamera_Update(&orbit);

        float w = (float)GetScreenWidth(), h = (float)GetScreenHeight();

        // The minimap is rendered first, into its texture
        if (showMap)
        {
            R3D_BeginPro(minimapView, mapCam, minimap, (Rectangle) {0});
                DrawScene(cube, buildingMat, buildings, ground, groundMat, drone, droneMat, sun, sunShadow, droneLight);
            R3D_End();
        }

        BeginDrawing();
            ClearBackground(BLACK);

            // Left (or full screen): the chase camera, in the default viewport
            R3D_BeginPro(NULL, chaseCam, (RenderTexture) {0}, (Rectangle) {0, 0, split ? w / 2 : w, h});
                DrawScene(cube, buildingMat, buildings, ground, groundMat, drone, droneMat, sun, sunShadow, droneLight);
            R3D_End();

            // Right: the orbit camera, in its own viewport
            if (split)
            {
                R3D_BeginPro(rightView, R3D_CameraFromRL(orbitCam), (RenderTexture) {0}, (Rectangle) {w / 2, 0, w / 2, h});
                    DrawScene(cube, buildingMat, buildings, ground, groundMat, drone, droneMat, sun, sunShadow, droneLight);
                R3D_End();
                DrawLine((int)(w / 2), 0, (int)(w / 2), (int)h, BLACK);
            }

            // Render textures are stored upside down in OpenGL, hence the negative height
            if (showMap)
            {
                Rectangle source = {0, 0, (float)minimap.texture.width, -(float)minimap.texture.height};
                Rectangle dest = {w - 266, h - 266, 256, 256};
                DrawTexturePro(minimap.texture, source, dest, Vector2Zero(), 0, WHITE);
                DrawRectangleLinesEx(dest, 2, RAYWHITE);
            }

            UI_Begin("VIEWPORTS");
                UI_Toggle("Split screen", &split);
                UI_Toggle("Minimap", &showMap);
            UI_End();

        EndDrawing();
    }

    UnloadRenderTexture(minimap);
    R3D_UnloadViewport(minimapView);
    R3D_UnloadViewport(rightView);
    R3D_UnloadShadowMap(sunShadow);
    R3D_UnloadInstanceBuffer(buildings);
    R3D_UnloadMesh(drone);
    R3D_UnloadMesh(cube);
    R3D_UnloadMesh(ground);
    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_Close();

    CloseWindow();

    return 0;
}
