/* forest.c -- A quiet forest at night, with fireflies.
 *
 * A scene to watch, which also shows how to draw many objects efficiently:
 *   - Instancing: thousands of trees in a few draw calls
 *   - Clusters: trees grouped by area, an area out of view (or out of a shadow map) is skipped at once
 *   - Many small lights: the fireflies light their surroundings
 */

#include <r3d/r3d.h>
#include "common.h"

#define TERRAIN_SIZE    120.0f
#define TERRAIN_HEIGHT  6.0f

#define CHUNKS          8                           // Chunks per side
#define CHUNK_SIZE      (TERRAIN_SIZE / CHUNKS)
#define TREES_PER_CHUNK 50
#define TREE_COUNT      (CHUNKS * CHUNKS * TREES_PER_CHUNK)

#define FIREFLIES       400
#define FIREFLY_LIGHTS  64

/* Height of the terrain at a world position, read from the same image as the terrain mesh */
static float TerrainHeight(Image map, float x, float z)
{
    float u = Clamp((x / TERRAIN_SIZE + 0.5f) * (map.width - 1), 0, map.width - 1.001f);
    float v = Clamp((z / TERRAIN_SIZE + 0.5f) * (map.height - 1), 0, map.height - 1.001f);
    int x0 = (int)u, z0 = (int)v;
    float fx = u - x0, fz = v - z0;

    float h00 = GetImageColor(map, x0, z0).r, h10 = GetImageColor(map, x0 + 1, z0).r;
    float h01 = GetImageColor(map, x0, z0 + 1).r, h11 = GetImageColor(map, x0 + 1, z0 + 1).r;
    float h = Lerp(Lerp(h00, h10, fx), Lerp(h01, h11, fx), fz);

    return h / 255.0f * TERRAIN_HEIGHT;
}

static float RandomFloat(float min, float max)
{
    return min + (max - min) * (float)GetRandomValue(0, 10000) / 10000.0f;
}

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Forest");
    SetTargetFPS(60);

    R3D_Init();
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_SMAA);

    // --- Night atmosphere ---

    R3D_ProceduralSky skyParams = R3D_PROCEDURAL_SKY_BASE;
    skyParams.skyTopColor = (Color) {4, 8, 22, 255};
    skyParams.skyHorizonColor = (Color) {22, 34, 60, 255};
    skyParams.groundHorizonColor = skyParams.skyHorizonColor;
    skyParams.groundBottomColor = (Color) {5, 6, 10, 255};
    skyParams.sunDirection = (Vector3) {-0.3f, -0.45f, -0.5f};
    skyParams.sunColor = (Color) {200, 215, 255, 255};
    skyParams.sunSize = 1.0f * DEG2RAD;
    skyParams.sunEnergy = 4.0f;

    R3D_Cubemap sky = R3D_GenProceduralSky(512, skyParams);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    R3D_ENVIRONMENT_SET(background.sky, sky);
    R3D_ENVIRONMENT_SET(ambient.map, ambient);
    R3D_ENVIRONMENT_SET(ambient.energy, 0.25f);

    R3D_ENVIRONMENT_SET(tonemap.mode, R3D_TONEMAP_ACES);
    R3D_ENVIRONMENT_SET(bloom.mode, R3D_BLOOM_MIX);
    R3D_ENVIRONMENT_SET(bloom.intensity, 0.04f);
    R3D_ENVIRONMENT_SET(ssao.enabled, true);

    R3D_ENVIRONMENT_SET(volumetricFog.enabled, true);
    R3D_ENVIRONMENT_SET(volumetricFog.scatteringDensity, 0.006f);
    R3D_ENVIRONMENT_SET(volumetricFog.absortionDensity, 0.0015f);
    R3D_ENVIRONMENT_SET(volumetricFog.scatteringColor, (Color) {150, 170, 220, 255});
    R3D_ENVIRONMENT_SET(volumetricFog.stepSize, 0.35f); // Finer than the default, the firefly halos are small

    // The moon, the only light with shadows
    // A strong light over a dark ambient gives the contrast of a moonlit night
    R3D_Light moon = R3D_CreateDirLight(skyParams.sunDirection, (Color) {170, 190, 255, 255}, 2.5f);
    moon.fogEnergy = 3.0f;
    R3D_ShadowMap moonShadow = R3D_LoadShadowMap(R3D_LIGHT_DIR);
    moonShadow.softness = 0.6f;

    // --- Terrain built from a noise image used as a height map ---

    Image heightmap = GenImagePerlinNoise(128, 128, 0, 0, 3.0f);
    R3D_Mesh terrain = R3D_GenMeshHeightmap(heightmap, (Vector3) {TERRAIN_SIZE, TERRAIN_HEIGHT, TERRAIN_SIZE});
    R3D_Material terrainMat = R3D_GetDefaultMaterial();
    terrainMat.albedo.color = (Color) {55, 70, 40, 255};
    terrainMat.orm.roughness = 0.85f;

    // --- Trees: a trunk and a low-poly cone, drawn with instancing ---
    // Generated meshes are centered, the cones get their own instance positions, above the trunks

    R3D_Mesh trunk = R3D_GenMeshCylinder(0.15f, 2.0f, 6);
    R3D_Mesh leaves = R3D_GenMeshCylinderEx(1.3f, 0.0f, 4.0f, 7, 1, true, false);

    R3D_Material trunkMat = R3D_GetDefaultMaterial();
    trunkMat.albedo.color = (Color) {70, 50, 35, 255};

    R3D_Material leavesMat = R3D_GetDefaultMaterial();
    leavesMat.orm.roughness = 0.9f;

    R3D_InstanceFlags treeFlags = R3D_INSTANCE_POSITION | R3D_INSTANCE_ROTATION | R3D_INSTANCE_SCALE | R3D_INSTANCE_COLOR;
    R3D_InstanceBuffer trunks = R3D_LoadInstanceBuffer(TREE_COUNT, treeFlags);
    R3D_InstanceBuffer leafs = R3D_LoadInstanceBuffer(TREE_COUNT, treeFlags);

    Vector3* trunkPos = R3D_MapInstances(trunks, R3D_INSTANCE_POSITION, false);
    Quaternion* trunkRot = R3D_MapInstances(trunks, R3D_INSTANCE_ROTATION, false);
    Vector3* trunkScale = R3D_MapInstances(trunks, R3D_INSTANCE_SCALE, false);
    Color* trunkColor = R3D_MapInstances(trunks, R3D_INSTANCE_COLOR, false);
    Vector3* leafPos = R3D_MapInstances(leafs, R3D_INSTANCE_POSITION, false);
    Quaternion* leafRot = R3D_MapInstances(leafs, R3D_INSTANCE_ROTATION, false);
    Vector3* leafScale = R3D_MapInstances(leafs, R3D_INSTANCE_SCALE, false);
    Color* leafColor = R3D_MapInstances(leafs, R3D_INSTANCE_COLOR, false);

    // Trees are stored chunk by chunk, each chunk is a contiguous range of the buffers
    for (int c = 0; c < CHUNKS * CHUNKS; c++)
    {
        float x0 = -TERRAIN_SIZE / 2 + (c % CHUNKS) * CHUNK_SIZE;
        float z0 = -TERRAIN_SIZE / 2 + (c / CHUNKS) * CHUNK_SIZE;

        for (int t = 0; t < TREES_PER_CHUNK; t++)
        {
            int i = c * TREES_PER_CHUNK + t;
            float x = x0 + RandomFloat(0, CHUNK_SIZE);
            float z = z0 + RandomFloat(0, CHUNK_SIZE);
            float y = TerrainHeight(heightmap, x, z);
            float s = RandomFloat(0.7f, 1.4f);

            // Keep a clearing in the middle
            if (x * x + z * z < 144.0f) s = 0.0f;

            trunkPos[i] = (Vector3) {x, y + 1.0f * s, z};
            leafPos[i] = (Vector3) {x, y + 3.5f * s, z};
            trunkRot[i] = leafRot[i] = QuaternionFromEuler(0, RandomFloat(0, 2 * PI), 0);
            trunkScale[i] = leafScale[i] = (Vector3) {s, s, s};
            trunkColor[i] = WHITE;
            leafColor[i] = ColorFromHSV(RandomFloat(95, 140), RandomFloat(0.4f, 0.7f), RandomFloat(0.25f, 0.45f));
        }
    }

    R3D_UnmapInstances(trunks, treeFlags);
    R3D_UnmapInstances(leafs, treeFlags);

    // --- Fireflies: glowing billboards, some of them carrying a real light ---
    // Billboards always face the camera. Additive blending adds their color to
    // what is behind them, good for glowing things

    Image glow = GenImageGradientRadial(32, 32, 0.0f, WHITE, BLANK);
    Texture glowTexture = LoadTextureFromImage(glow);
    UnloadImage(glow);

    R3D_Mesh fireflyQuad = R3D_GenMeshQuad(0.06f, 0.06f, 1, 1, (Vector3) {0, 0, 1});
    R3D_Material fireflyMat = R3D_GetDefaultMaterial();
    fireflyMat.unlit = true;
    fireflyMat.billboardMode = R3D_BILLBOARD_FRONT;
    fireflyMat.transparencyMode = R3D_TRANSPARENCY_BLEND;
    fireflyMat.blendMode = R3D_BLEND_ADDITIVE;
    fireflyMat.albedo.texture = glowTexture;
    fireflyMat.albedo.color = (Color) {220, 255, 120, 255};

    R3D_InstanceBuffer fireflies = R3D_LoadInstanceBuffer(FIREFLIES, R3D_INSTANCE_POSITION);
    Vector3 fireflyHome[FIREFLIES];
    for (int i = 0; i < FIREFLIES; i++)
    {
        float angle = RandomFloat(0, 2 * PI), radius = RandomFloat(1, 22);
        float x = radius * cosf(angle), z = radius * sinf(angle);
        fireflyHome[i] = (Vector3) {x, TerrainHeight(heightmap, x, z) + RandomFloat(0.4f, 2.5f), z};
    }

    R3D_Light fireflyLights[FIREFLY_LIGHTS];
    for (int i = 0; i < FIREFLY_LIGHTS; i++)
    {
        fireflyLights[i] = R3D_CreateOmniLight(Vector3Zero(), 4.0f, (Color) {200, 255, 110, 255}, 0.7f);
    }

    float groundHeight = TerrainHeight(heightmap, 0, 0);
    OrbitCamera orbit = {.target = {0, groundHeight + 2.0f, 0}, .distance = 9, .yaw = 30, .pitch = 6, .autoSpeed = 2};

    while (!WindowShouldClose())
    {
        Camera3D camera = OrbitCamera_Update(&orbit);
        float time = (float)GetTime();

        // Fireflies wander around their home
        Vector3* positions = R3D_MapInstances(fireflies, R3D_INSTANCE_POSITION, true);
        for (int i = 0; i < FIREFLIES; i++)
        {
            float t = time * 0.4f + i * 1.7f;
            positions[i] = Vector3Add(fireflyHome[i], (Vector3) {sinf(t * 1.1f) * 1.5f, sinf(t * 1.7f) * 0.4f, cosf(t * 0.9f) * 1.5f});
            if (i < FIREFLY_LIGHTS) fireflyLights[i].position = positions[i];
        }
        R3D_UnmapInstances(fireflies, R3D_INSTANCE_POSITION);

        BeginDrawing();

            R3D_Begin(camera);

                R3D_PushLightEx(moon, moonShadow, true);
                for (int i = 0; i < FIREFLY_LIGHTS; i++) R3D_PushLight(fireflyLights[i]);

                R3D_DrawMesh(terrain, terrainMat, Vector3Zero(), 1.0f);

                // Clusters can be nested, so 2x2 chunks form a group, a group out of view
                // skips its four chunks with a single test
                for (int gz = 0; gz < CHUNKS; gz += 2)
                {
                    for (int gx = 0; gx < CHUNKS; gx += 2)
                    {
                        Vector3 groupMin = {-TERRAIN_SIZE / 2 + gx * CHUNK_SIZE, 0, -TERRAIN_SIZE / 2 + gz * CHUNK_SIZE};
                        R3D_BeginCluster((BoundingBox) {groupMin, Vector3Add(groupMin, (Vector3) {2 * CHUNK_SIZE, TERRAIN_HEIGHT + 8, 2 * CHUNK_SIZE})});

                        for (int c = 0; c < 4; c++)
                        {
                            int cx = gx + c % 2, cz = gz + c / 2;
                            Vector3 chunkMin = {-TERRAIN_SIZE / 2 + cx * CHUNK_SIZE, 0, -TERRAIN_SIZE / 2 + cz * CHUNK_SIZE};
                            R3D_BeginCluster((BoundingBox) {chunkMin, Vector3Add(chunkMin, (Vector3) {CHUNK_SIZE, TERRAIN_HEIGHT + 8, CHUNK_SIZE})});

                                int first = (cz * CHUNKS + cx) * TREES_PER_CHUNK;
                                R3D_DrawMeshInstancedEx(trunk, trunkMat, trunks, first, TREES_PER_CHUNK);
                                R3D_DrawMeshInstancedEx(leaves, leavesMat, leafs, first, TREES_PER_CHUNK);

                            R3D_EndCluster();
                        }

                        R3D_EndCluster();
                    }
                }

                R3D_DrawMeshInstanced(fireflyQuad, fireflyMat, fireflies, FIREFLIES);

            R3D_End();

            UI_Hint("Drag with the left mouse button to look around, scroll to zoom");

        EndDrawing();
    }

    R3D_UnloadInstanceBuffer(fireflies);
    R3D_UnloadInstanceBuffer(leafs);
    R3D_UnloadInstanceBuffer(trunks);
    UnloadTexture(glowTexture);
    UnloadImage(heightmap);
    R3D_UnloadMesh(fireflyQuad);
    R3D_UnloadMesh(leaves);
    R3D_UnloadMesh(trunk);
    R3D_UnloadMesh(terrain);
    R3D_UnloadShadowMap(moonShadow);
    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_Close();

    CloseWindow();

    return 0;
}
