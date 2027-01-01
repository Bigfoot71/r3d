/* materials.c -- Physically based materials lit by their environment.
 *
 * How roughness, metalness and transparency change the look of a surface, with a scene
 * lit only by its surroundings, without any light source (image based lighting, IBL).
 */

#include <r3d/r3d.h>
#include "common.h"

#define ENV_COUNT 4
#define COLUMNS 5

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Materials");
    SetTargetFPS(60);

    R3D_Init();
    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_SMAA);

    // Textures loaded from now on are sharper when seen at grazing angles
    R3D_TextureSampler sampler = R3D_TEXTURE_SAMPLER_BASE;
    sampler.anisotropy = 8.0f;
    R3D_SetDefaultTextureSampler(sampler);

    // --- Environments ---
    // A panorama is a 360 degree HDR photo, loaded as a cubemap (six images forming a box)
    // to be the background. The ambient map built from it lights the scene: soft light
    // ("illumination") and reflections ("reflection")

    const char* panoramas[] = {
        RESOURCES_PATH "panorama/indoor.hdr",
        RESOURCES_PATH "panorama/outdoor.hdr",
        RESOURCES_PATH "panorama/sky.hdr",
    };

    R3D_Cubemap skies[ENV_COUNT];
    R3D_AmbientMap ambients[ENV_COUNT];

    for (int i = 0; i < ENV_COUNT; i++)
    {
        R3D_ProceduralSky pSky = R3D_PROCEDURAL_SKY_BASE;
        pSky.groundEnergy = 1.5f;
        pSky.skyEnergy    = 3.0f;
        pSky.sunEnergy    = 6.0f;

        // The last environment is generated instead of loaded
        skies[i] = (i < 3)
            ? R3D_LoadCubemap(panoramas[i], R3D_CUBEMAP_LAYOUT_AUTO_DETECT)
            : R3D_GenProceduralSky(1024, pSky);

        ambients[i] = R3D_GenAmbientMap(skies[i], R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    }

    // --- Models ---
    // A model file brings its own materials, made of textures: albedo (color), normal map
    // (fine relief), ORM (occlusion, roughness and metalness in one image), emission (glow)

    R3D_Model helmet = R3D_LoadModel(RESOURCES_PATH "models/DamagedHelmet.glb");
    R3D_Mesh sphere = R3D_GenMeshSphere(0.45f, 64, 64);

    // --- Settings, changed by the panel ---

    int skyIndex = 0;
    float skyBlur = 0.0f;
    float ambientEnergy = 1.0f;
    float exposure = 1.0f;
    int tonemap = R3D_TONEMAP_AGX;
    float hue = 10.0f;
    float specular = 0.5f;
    float glassOpacity = 0.25f;
    bool rotate = true;
    float rotation = 0.0f;

    OrbitCamera orbit = {.target = {-0.5f, 0, 0}, .distance = 7.5f, .yaw = 0, .pitch = 10, .autoSpeed = 0};

    while (!WindowShouldClose())
    {
        Camera3D camera = OrbitCamera_Update(&orbit);
        if (rotate) rotation += 20.0f * GetFrameTime();

        // The environment is global state, changing it applies to the next R3D_End()
        env->background.sky = skies[skyIndex];
        env->background.skyBlur = skyBlur;
        env->ambient.map = ambients[skyIndex];
        env->ambient.energy = ambientEnergy;
        env->tonemap.mode = tonemap;
        env->tonemap.exposure = exposure;

        BeginDrawing();

            R3D_Begin(camera);

                R3D_DrawModelEx(helmet, (Vector3) {-2.6f, 0, 0}, QuaternionFromEuler(0, rotation * DEG2RAD, 0), (Vector3) {1.2f, 1.2f, 1.2f});

                // Three rows of spheres, roughness grows from left (0, mirror-like) to right (1, matte)
                for (int x = 0; x < COLUMNS; x++)
                {
                    float roughness = (float)x / (COLUMNS - 1);
                    Vector3 position = {(float)x * 1.1f, 0, 0};

                    // Metals have no diffuse color, their color tints their reflections
                    R3D_Material metal = R3D_GetDefaultMaterial();
                    metal.albedo.color = ColorFromHSV(hue + 30.0f, 0.45f, 1.0f);
                    metal.orm.metalness = 1.0f;
                    metal.orm.roughness = roughness;
                    position.y = 1.1f;
                    R3D_DrawMesh(sphere, metal, position, 1.0f);

                    // Non-metals (plastic, paint, wood...): colored diffuse light, plus white
                    // reflections whose strength is 'specular'
                    R3D_Material plastic = R3D_GetDefaultMaterial();
                    plastic.albedo.color = ColorFromHSV(hue, 0.8f, 0.9f);
                    plastic.orm.roughness = roughness;
                    plastic.orm.specular = specular;
                    position.y = 0.0f;
                    R3D_DrawMesh(sphere, plastic, position, 1.0f);

                    // Glass is blended with what is behind it, the albedo alpha being its opacity.
                    // Blended objects are drawn after the opaque ones, from far to near
                    R3D_Material glass = R3D_GetDefaultMaterial();
                    glass.transparencyMode = R3D_TRANSPARENCY_BLEND;
                    glass.albedo.color = (Color) {230, 240, 255, (unsigned char)(255 * glassOpacity)};
                    glass.orm.roughness = roughness;
                    position.y = -1.1f;
                    R3D_DrawMesh(sphere, glass, position, 1.0f);
                }

            R3D_End();

            UI_Begin("MATERIALS");
                UI_Section("Environment");
                UI_Combo("Sky", &skyIndex, "Indoor;Outdoor;Sky;Procedural");
                UI_Slider("Sky blur", &skyBlur, 0.0f, 1.0f);
                UI_Slider("Ambient energy", &ambientEnergy, 0.0f, 2.0f);
                UI_Section("Camera");
                UI_Combo("Tonemap", &tonemap, "Linear;Reinhard;Filmic;ACES;AgX");
                UI_Slider("Exposure", &exposure, 0.1f, 3.0f);
                UI_Section("Spheres");
                UI_Slider("Hue", &hue, 0.0f, 360.0f);
                UI_Slider("Specular", &specular, 0.0f, 1.0f);
                UI_Slider("Glass opacity", &glassOpacity, 0.0f, 1.0f);
                UI_Toggle("Rotate helmet", &rotate);
                UI_Text("Rows: metal, dielectric, glass");
                UI_Text("Roughness grows from left to right");
            UI_End();

        EndDrawing();
    }

    // Materials loaded with a model are unloaded with it when 'true' is passed
    R3D_UnloadModel(helmet, true);
    R3D_UnloadMesh(sphere);
    for (int i = 0; i < ENV_COUNT; i++)
    {
        R3D_UnloadAmbientMap(ambients[i]);
        R3D_UnloadCubemap(skies[i]);
    }
    R3D_Close();

    CloseWindow();

    return 0;
}
