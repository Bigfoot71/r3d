/* r3d_draw.h -- R3D Draw Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_DRAW_H
#define R3D_DRAW_H

#include "./r3d_animation_player.h"
#include "./r3d_environment.h"
#include "./r3d_instance.h"
#include "./r3d_platform.h"
#include "./r3d_lighting.h"
#include "./r3d_viewport.h"
#include "./r3d_camera.h"
#include "./r3d_model.h"
#include "./r3d_decal.h"
#include "./r3d_probe.h"
#include <raylib.h>

/**
 * @defgroup Draw
 * @{
 */

// ========================================
// PUBLIC API
// ========================================

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Begins a rendering session using the given raylib camera.
 *
 * Rendering output is directed to the default framebuffer.
 *
 * The given Camera3D is converted internally to an R3D_Camera. Since raylib
 * cameras do not store near/far clipping planes, the converted camera uses the
 * current rlgl culling distances for those values.
 *
 * @param camera Camera used to render the scene.
 */
R3DAPI void R3D_Begin(Camera3D camera);

/**
 * @brief Begins a rendering session using an R3D camera.
 *
 * Rendering output is directed to the default framebuffer.
 *
 * This entry point provides access to R3D-specific camera features such as
 * layer masks, custom near/far clipping planes and quaternion-based orientation.
 *
 * @param camera Camera used to render the scene.
 */
R3DAPI void R3D_BeginEx(R3D_Camera camera);

/**
 * @brief Begins a rendering session with full control over the output.
 *
 * The camera is used as-is, including its near/far clipping planes and layer mask.
 *
 * The scene is rendered into the given viewport, at a render size derived from
 * the output rectangle and the viewport settings, then presented into
 * `outputRect` of `target` during R3D_End().
 *
 * @param viewport Viewport to render with, NULL for the default one.
 * @param camera Camera used to render the scene.
 * @param target Render target, zero-initialized for the default framebuffer.
 * @param outputRect Area of the target to present into (top-left origin),
 *                   zero width or height for the whole target.
 */
R3DAPI void R3D_BeginPro(R3D_Viewport* viewport, R3D_Camera camera, RenderTexture target, Rectangle outputRect);

/**
 * @brief Ends the current rendering session.
 *
 * This function is the one that actually performs the full
 * rendering of the described scene. It carries out culling,
 * sorting, shadow rendering, scene rendering, and screen /
 * post-processing effects.
 */
R3DAPI void R3D_End(void);

/**
 * @brief Begins the capture of probes outside of a frame, to bake static ones in advance.
 *
 * ```c
 * R3D_BeginProbes(R3D_GetEnvironment(NULL), probes, count);
 *     R3D_PushLightEx(sun, sunShadow, true);
 *     R3D_DrawModel(level, position, 1.0f);
 * R3D_EndProbes();
 * ```
 *
 * Push the probes with R3D_PROBE_UPDATE_NONE afterwards to use them in a frame.
 *
 * @note Directional shadows are rendered around each probe, within the range of the light.
 *
 * @param env Environment to capture (background, ambient and fog), NULL for the default viewport's one.
 * @param probes Probes to capture, they also light each other.
 * @param count Number of probes.
 */
R3DAPI void R3D_BeginProbes(const R3D_Environment* env, const R3D_Probe* probes, int count);

/**
 * @brief Captures the probes given to R3D_BeginProbes().
 */
R3DAPI void R3D_EndProbes(void);

/**
 * @brief Begins a cluster of draw calls.
 *
 * All draw calls submitted until the matching R3D_EndCluster() are first
 * tested against the cluster AABB. If the cluster fails the scene/shadow
 * frustum test, none of the contained objects are tested or drawn.
 *
 * Clusters can be nested: a cluster is only tested when its parent is
 * visible, so a hierarchy culls large parts of a scene in a few tests.
 * Instanced draws have no bounds of their own, a cluster is the way to cull them.
 *
 * @param aabb World space bounds of the cluster, a zero AABB is never culled.
 */
R3DAPI void R3D_BeginCluster(BoundingBox aabb);

/**
 * @brief Ends the current cluster.
 *
 * The following draw calls belong to the parent cluster, if any.
 */
R3DAPI void R3D_EndCluster(void);

/**
 * @brief Queues a light to be rendered for the current frame, without shadows.
 *
 * The light is submitted for rendering during R3D_End(), and must be pushed
 * again on every frame between R3D_Begin() and R3D_End() to remain visible.
 *
 * @param light The light data to submit (see R3D_Light).
 */
R3DAPI void R3D_PushLight(R3D_Light light);

/**
 * @brief Queues a light to be rendered for the current frame, with an associated shadow map.
 *
 * The light is submitted for rendering during R3D_End(), and must be pushed
 * again on every frame between R3D_Begin() and R3D_End() to remain visible.
 *
 * The shadow map is re-rendered whenever updateShadow is true, or when it has never
 * been rendered before (so static lights can safely pass false from the start and
 * still get valid shadows). This happens even if the light is currently off-screen,
 * so you can safely ignore visibility when driving updateShadow, or factor it in
 * yourself if you want to defer updates for off-screen lights.
 *
 * @param light The light data to submit (see R3D_Light).
 * @param map The shadow map to associate with this light for this frame.
 * @param updateShadow Whether the shadow map should be re-rendered this frame.
 *                     If false, the previously rendered content is reused instead.
 */
R3DAPI void R3D_PushLightEx(R3D_Light light, R3D_ShadowMap map, bool updateShadow);

/**
 * @brief Queues a probe to light the current frame.
 *
 * Must be pushed again on every frame between R3D_Begin() and R3D_End() to remain active.
 *
 * The requested update is done even if the probe is off-screen. The other probes pushed in
 * the frame light the capture, as long as they have already been captured themselves.
 *
 * Static probes can also be captured in advance, see R3D_BeginProbes().
 *
 * @param probe The probe data to submit (see R3D_Probe).
 * @param update How its capture is updated. With R3D_PROBE_UPDATE_NONE a static probe is
 *               captured once, when it is pushed for the first time.
 */
R3DAPI void R3D_PushProbe(R3D_Probe probe, R3D_ProbeUpdate update);

/**
 * @brief Identifies the object of the next draw command, for its motion.
 *
 * When the velocity is rendered (TAA or @ref R3D_SetVelocityEnabled()), the motion of an object is found by comparing its transform
 * with the one drawn with the same key on the previous frame. Without a key, the transform is
 * assumed unchanged, which suits static objects. Skinning and instance buffers move by themselves.
 *
 * The key applies to the next R3D_Draw* call only, 0 means no key.
 * A key must be unique among the draws of a frame, the address of the object is a natural choice.
 * Ignored when the velocity is not rendered.
 *
 * @param key Identifier of the object, stable from frame to frame.
 */
R3DAPI void R3D_SetMotionKey(uint64_t key);

/**
 * @brief Queues a mesh draw command with position and uniform scale.
 * 
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawMesh(R3D_Mesh mesh, R3D_Material material, Vector3 position, float scale);

/**
 * @brief Queues a mesh draw command with position, rotation and non-uniform scale.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawMeshEx(R3D_Mesh mesh, R3D_Material material, Vector3 position, Quaternion rotation, Vector3 scale);

/**
 * @brief Queues a mesh draw command using a full transform matrix.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawMeshPro(R3D_Mesh mesh, R3D_Material material, Matrix transform);

/**
 * @brief Queues an instanced mesh draw command.
 *
 * Draws multiple instances using the provided instance buffer.
 * Does nothing if the number of instances is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawMeshInstanced(R3D_Mesh mesh, R3D_Material material, R3D_InstanceBuffer instances, int count);

/**
 * @brief Queues an instanced mesh draw command with an instance range.
 *
 * Draws 'count' instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawMeshInstancedEx(R3D_Mesh mesh, R3D_Material material, R3D_InstanceBuffer instances, int offset, int count);

/**
 * @brief Queues an instanced mesh draw command with an instance range and an additional transform.
 *
 * Draws 'count' instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 * The transform is applied to all instances.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawMeshInstancedPro(R3D_Mesh mesh, R3D_Material material, R3D_InstanceBuffer instances, int offset, int count, Matrix transform);

/**
 * @brief Queues a model draw command with position and uniform scale.
 * 
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawModel(R3D_Model model, Vector3 position, float scale);

/**
 * @brief Queues a model draw command with position, rotation and non-uniform scale.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawModelEx(R3D_Model model, Vector3 position, Quaternion rotation, Vector3 scale);

/**
 * @brief Queues a model draw command using a full transform matrix.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawModelPro(R3D_Model model, Matrix transform);

/**
 * @brief Queues an instanced model draw command.
 *
 * Draws multiple instances using the provided instance buffer.
 * Does nothing if the number of instances is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawModelInstanced(R3D_Model model, R3D_InstanceBuffer instances, int count);

/**
 * @brief Queues an instanced model draw command with an instance range.
 *
 * Draws 'count' instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawModelInstancedEx(R3D_Model model, R3D_InstanceBuffer instances, int offset, int count);

/**
 * @brief Queues an instanced model draw command with an instance range and an additional transform.
 *
 * Draws 'count' instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 * The transform is applied to all instances.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawModelInstancedPro(R3D_Model model, R3D_InstanceBuffer instances, int offset, int count, Matrix transform);

/**
 * @brief Queues an animated model draw command.
 *
 * Uses the provided animation player to compute the pose.
 * 
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawAnimatedModel(R3D_Model model, R3D_AnimationPlayer player, Vector3 position, float scale);

/**
 * @brief Queues an animated model draw command with position, rotation and non-uniform scale.
 *
 * Uses the provided animation player to compute the pose.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawAnimatedModelEx(R3D_Model model, R3D_AnimationPlayer player, Vector3 position, Quaternion rotation, Vector3 scale);

/**
 * @brief Queues an animated model draw command using a full transform matrix.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawAnimatedModelPro(R3D_Model model, R3D_AnimationPlayer player, Matrix transform);

/**
 * @brief Queues an instanced animated model draw command.
 *
 * Draws multiple animated instances using the provided instance buffer.
 * Does nothing if the number of instances is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawAnimatedModelInstanced(R3D_Model model, R3D_AnimationPlayer player, R3D_InstanceBuffer instances, int count);

/**
 * @brief Queues an instanced animated model draw command with an instance range.
 *
 * Draws 'count' animated instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawAnimatedModelInstancedEx(R3D_Model model, R3D_AnimationPlayer player, R3D_InstanceBuffer instances, int offset, int count);

/**
 * @brief Queues an instanced animated model draw command with an instance range and an additional transform.
 *
 * Draws 'count' animated instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 * The transform is applied to all instances.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawAnimatedModelInstancedPro(R3D_Model model, R3D_AnimationPlayer player, R3D_InstanceBuffer instances, int offset, int count, Matrix transform);

/**
 * @brief Queues a decal draw command with position and uniform scale.
 * 
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawDecal(R3D_Decal decal, Vector3 position, float scale);

/**
 * @brief Queues a decal draw command with position, rotation and non-uniform scale.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawDecalEx(R3D_Decal decal, Vector3 position, Quaternion rotation, Vector3 scale);

/**
 * @brief Queues a decal draw command using a full transform matrix.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawDecalPro(R3D_Decal decal, Matrix transform);

/**
 * @brief Queues an instanced decal draw command.
 *
 * Draws multiple instances using the provided instance buffer.
 * Does nothing if the number of instances is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawDecalInstanced(R3D_Decal decal, R3D_InstanceBuffer instances, int count);

/**
 * @brief Queues an instanced decal draw command with an instance range.
 *
 * Draws 'count' instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawDecalInstancedEx(R3D_Decal decal, R3D_InstanceBuffer instances, int offset, int count);

/**
 * @brief Queues an instanced decal draw command with an instance range and an additional transform.
 *
 * Draws 'count' instances starting at 'offset' in the instance buffer.
 * Both 'offset' and 'count' are clamped to stay within [0, instances.capacity]:
 *   - offset is clamped to [0, capacity]
 *   - count is clamped to [0, capacity - offset]
 * Does nothing if the resulting count is <= 0.
 * The transform is applied to all instances.
 *
 * The command is executed during R3D_End().
 */
R3DAPI void R3D_DrawDecalInstancedPro(R3D_Decal decal, R3D_InstanceBuffer instances, int offset, int count, Matrix transform);

#ifdef __cplusplus
} // extern "C"
#endif

/** @} */ // end of Draw

#endif // R3D_DRAW_H
