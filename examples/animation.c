/* animation.c -- Skeletal animation: a character driven by an animation tree, and a crowd.
 *
 * An animated model has a skeleton: bones moving its vertices. Animations are stored apart
 * (an "animation library") and played by an "animation player", which computes the pose
 * of the skeleton every frame.
 *
 * To mix animations, an "animation tree" combines nodes. Here, blend nodes mix the walk
 * directions by weight, so a diagonal mixes walking forward or backward with a side step:
 *
 *              root (idle <-> move)
 *             /    \
 *          idle     move (longitudinal <-> lateral)
 *                  /    \
 *     (forward <-> backward)  (left <-> right)
 */

#include <r3d/r3d.h>
#include "common.h"

#define CROWD 12

enum { IDLE, FORWARD, BACKWARD, LEFT, RIGHT, ANIM_COUNT };

// The animations of YBot.glb
static const char* ANIMATIONS[ANIM_COUNT] = {"idle", "walk forward", "walk backward", "walk left", "walk right"};

/* A node mixing two nodes, 'blend' goes from the first (0) to the second (1) */
static R3D_AnimationTreeNode* CreateBlend(R3D_AnimationTree* tree, R3D_AnimationTreeNode* a, R3D_AnimationTreeNode* b)
{
    R3D_AnimationTreeNode* node = R3D_CreateBlend2Node(tree, (R3D_Blend2NodeParams) {.blend = 0.0f});
    R3D_AddAnimationNode(node, a, 0);
    R3D_AddAnimationNode(node, b, 1);
    return node;
}

static void SetBlend(R3D_AnimationTreeNode* node, float blend)
{
    R3D_SetBlend2NodeParams(node, (R3D_Blend2NodeParams) {.blend = blend});
}

int main(void)
{
    InitWindow(1280, 720, "[r3d] - Animation");
    SetTargetFPS(60);

    R3D_Init();
    R3D_Environment* env = R3D_GetEnvironment(NULL);
    R3D_SetAntiAliasingMode(NULL, R3D_ANTI_ALIASING_MODE_SMAA);

    // --- Environment ---

    R3D_Cubemap sky = R3D_LoadCubemap(RESOURCES_PATH "panorama/sky.hdr", R3D_CUBEMAP_LAYOUT_AUTO_DETECT);
    R3D_AmbientMap ambient = R3D_GenAmbientMap(sky, R3D_AMBIENT_ILLUMINATION | R3D_AMBIENT_REFLECTION);
    env->background.sky = sky;
    env->background.energy = 0.6f;
    env->ambient.map = ambient;
    env->ambient.energy = 0.5f;
    env->tonemap.mode = R3D_TONEMAP_AGX;
    env->ssao.enabled = true;

    R3D_Light light = R3D_CreateDirLight((Vector3) {-1, -2, -1}, WHITE, 2.5f);
    R3D_ShadowMap shadow = R3D_LoadShadowMap(R3D_LIGHT_DIR, 4096);
    shadow.softness = 0.05f;

    R3D_Mesh floor = R3D_GenMeshPlane(100, 100, 1, 1);
    R3D_Material floorMat = R3D_GetDefaultMaterial();
    floorMat.albedo.color = (Color) {150, 150, 155, 255};
    floorMat.orm.roughness = 0.6f;

    // --- Loading: both files are read at the same time, in the background ---

    R3D_ModelTask* ybotTask = R3D_LoadModelAsync(RESOURCES_PATH "models/YBot.glb", 0);
    R3D_ModelTask* cesiumTask = R3D_LoadModelAsync(RESOURCES_PATH "models/CesiumMan.glb", 0);

    // --- Player character: model, animations, player and tree ---

    // Waits for the end of the loading, then gives the model and its animations
    R3D_AnimationLib ybotAnims;
    R3D_Model ybot = R3D_FinishModelTask(ybotTask, &ybotAnims);
    R3D_AnimationPlayer ybotPlayer = R3D_LoadAnimationPlayer(ybot.skeleton, ybotAnims);

    // Root bone 0: the hips motion is removed from the animations, so the character
    // walks in place and the program moves it
    R3D_AnimationTree tree = R3D_LoadAnimationTreeEx(ybotPlayer, 12, 0);

    // Mixed walk cycles must last the same time, or one would lift a foot while the other
    // puts it down. Each walk is sped up or slowed down to match the forward one
    float cycle = R3D_GetAnimation(ybotAnims, ANIMATIONS[FORWARD])->duration;

    R3D_AnimationTreeNode* anims[ANIM_COUNT];
    for (int i = 0; i < ANIM_COUNT; i++)
    {
        float duration = R3D_GetAnimation(ybotAnims, ANIMATIONS[i])->duration;
        R3D_AnimationNodeParams params = {
            .state = {.speed = (i == IDLE) ? 1.0f : duration / cycle, .play = true, .loop = true}
        };
        TextCopy(params.name, ANIMATIONS[i]);
        anims[i] = R3D_CreateAnimationNode(&tree, params);
    }

    R3D_AnimationTreeNode* longitudinal = CreateBlend(&tree, anims[FORWARD], anims[BACKWARD]);
    R3D_AnimationTreeNode* lateral = CreateBlend(&tree, anims[LEFT], anims[RIGHT]);
    R3D_AnimationTreeNode* move = CreateBlend(&tree, longitudinal, lateral);
    R3D_AnimationTreeNode* root = CreateBlend(&tree, anims[IDLE], move);
    R3D_AddRootAnimationNode(&tree, root);

    // --- Crowd: one model and one player shared by all the instances ---
    // All instances share the same pose, enough for a background crowd

    R3D_AnimationLib cesiumAnims;
    R3D_Model cesium = R3D_FinishModelTask(cesiumTask, &cesiumAnims);
    R3D_AnimationPlayer cesiumPlayer = R3D_LoadAnimationPlayer(cesium.skeleton, cesiumAnims);
    R3D_SetAnimationLoop(&cesiumPlayer, 0, true);
    R3D_PlayAnimation(&cesiumPlayer, 0);

    R3D_InstanceBuffer crowd = R3D_LoadInstanceBuffer(CROWD, R3D_INSTANCE_POSITION | R3D_INSTANCE_ROTATION);

    // --- Settings ---

    float speed = 1.0f;
    float response = 6.0f;
    Vector3 position = {0};
    Vector2 motion = {0};   // Smoothed input: x = left, y = forward

    OrbitCamera orbit = {.distance = 4.5f, .yaw = 200, .pitch = 15, .autoSpeed = 0};

    while (!WindowShouldClose())
    {
        float dt = GetFrameTime();
        float time = (float)GetTime();

        // --- Player: WASD gives a direction, smoothed so the mix changes progressively ---

        Vector2 input = {(float)(IsKeyDown(KEY_A) - IsKeyDown(KEY_D)), (float)(IsKeyDown(KEY_W) - IsKeyDown(KEY_S))};
        input = Vector2Normalize(input);
        motion = Vector2Lerp(motion, input, Clamp(response * dt, 0.0f, 1.0f));

        position.x += motion.x * 1.2f * speed * dt;
        position.z += motion.y * 1.2f * speed * dt;
        orbit.target = Vector3Add(position, (Vector3) {0, 1.0f, 0});

        // Weights of the tree, from the direction:
        // - root: how much the character moves at all
        // - move: share of the side step, 0.5 for a diagonal
        // - longitudinal / lateral: which way on each axis
        float sideX = fabsf(motion.x), sideZ = fabsf(motion.y);
        SetBlend(root, Clamp(Vector2Length(motion), 0.0f, 1.0f));
        SetBlend(move, (sideX + sideZ > 1e-4f) ? sideX / (sideX + sideZ) : 0.0f);
        SetBlend(longitudinal, (motion.y < 0.0f) ? 1.0f : 0.0f);
        SetBlend(lateral, (motion.x < 0.0f) ? 1.0f : 0.0f);

        // Updating the tree advances the animations, mixes them and sends the pose to the GPU
        R3D_UpdateAnimationTree(&tree, speed * dt);

        // --- Crowd: walking along a circle around the scene ---

        R3D_UpdateAnimationPlayer(&cesiumPlayer, dt);

        Vector3* crowdPositions = R3D_MapInstances(crowd, R3D_INSTANCE_POSITION, true);
        Quaternion* crowdRotations = R3D_MapInstances(crowd, R3D_INSTANCE_ROTATION, true);
        for (int i = 0; i < CROWD; i++)
        {
            float angle = 2.0f * PI * i / CROWD + 0.12f * time;
            crowdPositions[i] = (Vector3) {6.0f * cosf(angle), 0, 6.0f * sinf(angle)};
            crowdRotations[i] = QuaternionFromEuler(0, -angle, 0);   // Facing the direction of the circle
        }
        R3D_UnmapInstances(crowd, R3D_INSTANCE_POSITION | R3D_INSTANCE_ROTATION);

        Camera3D camera = OrbitCamera_Update(&orbit);

        BeginDrawing();

            R3D_Begin(camera);
                R3D_PushLightEx(light, shadow, true);
                R3D_DrawMesh(floor, floorMat, Vector3Zero(), 1.0f);
                R3D_DrawAnimatedModel(ybot, tree.player, position, 1.0f);
                R3D_DrawAnimatedModelInstanced(cesium, cesiumPlayer, crowd, CROWD);
            R3D_End();

            UI_Begin("ANIMATION");
                UI_Text(TextFormat("Direction: %.2f left, %.2f forward", motion.x, motion.y));
                UI_Slider("Speed", &speed, 0.0f, 2.0f);
                UI_Slider("Response", &response, 1.0f, 20.0f);
            UI_End();

            UI_Hint("WASD to walk, drag with the left mouse button to turn around");

        EndDrawing();
    }

    R3D_UnloadInstanceBuffer(crowd);
    R3D_UnloadAnimationPlayer(cesiumPlayer);
    R3D_UnloadAnimationLib(cesiumAnims);
    R3D_UnloadModel(cesium, true);
    R3D_UnloadAnimationTree(tree);
    R3D_UnloadAnimationPlayer(ybotPlayer);
    R3D_UnloadAnimationLib(ybotAnims);
    R3D_UnloadModel(ybot, true);
    R3D_UnloadShadowMap(shadow);
    R3D_UnloadAmbientMap(ambient);
    R3D_UnloadCubemap(sky);
    R3D_UnloadMesh(floor);
    R3D_Close();

    CloseWindow();

    return 0;
}
