/* r3d_draw.h -- R3D Draw Module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include <r3d/r3d_draw.h>
#include <r3d_config.h>
#include <raymath.h>
#include <stddef.h>
#include <float.h>
#include <rlgl.h>
#include <glad.h>

#include "./r3d_core_state.h"

#include "./common/r3d_helper.h"
#include "./common/r3d_stack.h"
#include "./common/r3d_pass.h"
#include "./common/r3d_math.h"

#include "./modules/r3d_texture.h"
#include "./modules/r3d_driver.h"
#include "./modules/r3d_target.h"
#include "./modules/r3d_shader.h"
#include "./modules/r3d_render.h"
#include "./modules/r3d_light.h"
#include "./modules/r3d_env.h"

// ========================================
// HELPER MACROS
// ========================================

#define IS_MESH_VALID(mesh) \
    (((mesh).vertexCount > 0) && ((mesh).layerMask != 0))

#define IS_MESH_VISIBLE(mesh, cullMask) \
    (R3D_BIT_ANY((cullMask), (mesh).layerMask))

#define IS_MESH_VISIBLE_CAMERA(mesh) \
    (IS_MESH_VISIBLE((mesh), R3D.viewState.camera.cullMask))

#define SHADOW_CAST_ONLY_MASK (                 \
    (1 << R3D_SHADOW_CAST_ONLY_AUTO) |          \
    (1 << R3D_SHADOW_CAST_ONLY_DOUBLE_SIDED) |  \
    (1 << R3D_SHADOW_CAST_ONLY_FRONT_SIDE) |    \
    (1 << R3D_SHADOW_CAST_ONLY_BACK_SIDE)       \
)

#define IS_SHADOW_CAST_ONLY(mode)               \
    ((R3D_SHADOW_CAST_ONLY_MASK & (1 << (mode))) != 0)

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static void update_view_state(R3D_Camera camera, Rectangle outputRect);
static void upload_light_array_block_for_mesh(const r3d_render_call_t* call, bool shadow);
static void upload_frame_block(void);
static void upload_view_block(void);
static void upload_env_block(void);
static void upload_fx_block(void);

static void raster_depth(const r3d_render_call_t* call, const Matrix* viewProj, const r3d_light_shadow_job_t* shadowJob);
static void raster_depth_cube(const r3d_render_call_t* call, const Matrix* viewProj, const r3d_light_shadow_job_t* shadowJob);
static void raster_probe_forward(const r3d_render_call_t* call, const r3d_env_probe_job_t* job, int face, bool opaque);
static void raster_probe_unlit(const r3d_render_call_t* call, const r3d_env_probe_job_t* job, int face, bool opaque);
static void raster_geometry(const r3d_render_call_t* call);
static void raster_decal(const r3d_render_call_t* call);
static void raster_forward(const r3d_render_call_t* call);
static void raster_unlit(const r3d_render_call_t* call, bool opaque);

static void pass_scene_shadows(void);
static void pass_scene_probes(void);
static void pass_scene_geometry(void);
static void pass_scene_decals(void);

static void pass_prepare_pyramid(void);
static void pass_prepare_downsample(r3d_target_t target, int level);
static r3d_target_t pass_prepare_ssao(void);
static r3d_target_t pass_prepare_ssil(void);
static r3d_target_t pass_prepare_ssgi(void);
static r3d_target_t pass_prepare_ssr(void);

static void pass_deferred_lights(void);
static void pass_deferred_ambient(r3d_target_t ssaoSource, r3d_target_t ssilSource, r3d_target_t ssgiSource);
static void pass_deferred_compose(r3d_target_t sceneTarget, r3d_target_t ssrSource);
static void pass_deferred_fog(r3d_target_t sceneTarget);
static void pass_deferred_volumetric_fog(r3d_target_t sceneTarget);

static void pass_scene_forward(r3d_target_t sceneTarget);
static void pass_scene_background(r3d_target_t sceneTarget);

static r3d_target_t pass_post_setup(r3d_target_t sceneTarget);
static r3d_target_t pass_post_dof(r3d_target_t sceneTarget);
static r3d_target_t pass_post_bloom(r3d_target_t sceneTarget);
static r3d_target_t pass_post_auto_exposure(r3d_target_t sceneTarget);
static r3d_target_t pass_post_screen(R3D_ScreenShaderStage stage, r3d_target_t sceneTarget);
static r3d_target_t pass_post_output(r3d_target_t sceneTarget);
static r3d_target_t pass_post_fxaa(r3d_target_t sceneTarget);
static r3d_target_t pass_post_smaa(r3d_target_t sceneTarget);

static void blit_to_screen(r3d_target_t source);
static void visualize_to_screen(r3d_target_t source);

static void cleanup_after_render(void);

// ========================================
// PUBLIC API
// ========================================

void R3D_Begin(Camera3D camera)
{
    R3D_BeginEx(R3D_CameraFromRL(camera));
}

void R3D_BeginEx(R3D_Camera camera)
{
    R3D_BeginPro(NULL, camera, (RenderTexture) {0}, (Rectangle) {0});
}

void R3D_BeginPro(R3D_Viewport* viewport, R3D_Camera camera, RenderTexture target, Rectangle outputRect)
{
    if (R3D.viewport != NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "R3D_Begin*() called while already rendering, call R3D_End() first");
        return;
    }

    rlDrawRenderBatchActive();

    R3D.viewport = R3D_VIEWPORT(viewport);
    R3D.screen = target;

    update_view_state(camera, outputRect);

    r3d_env_probe_clear();
    r3d_render_clear();
    r3d_light_clear();
}

void R3D_End(void)
{
    if (R3D.viewport == NULL)
    {
        R3D_TRACELOG(LOG_WARNING, "R3D_End() called without R3D_Begin*()");
        return;
    }

    const R3D_ViewportSettings* settings = &R3D.viewport->settings;
    r3d_target_use_set(R3D.viewport->targets, R3D.renderWidth, R3D.renderHeight);

    r3d_render_prepare_drawing(); // bind global VAO

    /* --- Invalidates OpenGL cache and save some infos --- */

    r3d_driver_invalidate_cache();
    r3d_driver_store_viewport();

    /* --- Upload and bind uniform buffers --- */

    upload_frame_block();
    upload_view_block();
    upload_env_block();
    upload_fx_block();

    /* --- Render all shadow maps and bind them --- */

    if (r3d_light_has_shadow_job())
    {
        pass_scene_shadows();
    }

    r3d_shader_bind_sampler(R3D_SHADER_SAMPLER_SHADOW_DIR, r3d_light_shadow_map(R3D_LIGHT_DIR));
    r3d_shader_bind_sampler(R3D_SHADER_SAMPLER_SHADOW_SPOT, r3d_light_shadow_map(R3D_LIGHT_SPOT));
    r3d_shader_bind_sampler(R3D_SHADER_SAMPLER_SHADOW_OMNI, r3d_light_shadow_map(R3D_LIGHT_OMNI));

    /* --- Update all visible environment probes and render their cubemaps --- */

    if (r3d_env_has_any_probes() || R3D.environment.ambient.map.flags != 0)
    {
        r3d_shader_bind_sampler(R3D_SHADER_SAMPLER_IBL_IRRADIANCE, r3d_env_irradiance_get());
        r3d_shader_bind_sampler(R3D_SHADER_SAMPLER_IBL_PREFILTER, r3d_env_prefilter_get());
        r3d_shader_bind_sampler(R3D_SHADER_SAMPLER_IBL_BRDF_LUT, r3d_texture_get(R3D_TEXTURE_BRDF_LUT));

        if (r3d_env_has_any_probe_jobs())
        {
            pass_scene_probes();
        }
    }

    /* --- Cull groups and sort all draw calls before rendering --- */

    r3d_render_cull_groups(&R3D.viewState.frustum);

    r3d_render_sort_list(R3D_RENDER_LIST_OPAQUE, R3D.viewState.camera.position, R3D_RENDER_SORT_FRONT_TO_BACK);
    r3d_render_sort_list(R3D_RENDER_LIST_BLEND, R3D.viewState.camera.position, R3D_RENDER_SORT_BACK_TO_FRONT);
    r3d_render_sort_list(R3D_RENDER_LIST_DECAL, R3D.viewState.camera.position, R3D_RENDER_SORT_MATERIAL_ONLY);

    r3d_render_sort_list(R3D_RENDER_LIST_OPAQUE_INST, R3D.viewState.camera.position, R3D_RENDER_SORT_MATERIAL_ONLY);
    r3d_render_sort_list(R3D_RENDER_LIST_BLEND_INST, R3D.viewState.camera.position, R3D_RENDER_SORT_MATERIAL_ONLY);
    r3d_render_sort_list(R3D_RENDER_LIST_DECAL_INST, R3D.viewState.camera.position, R3D_RENDER_SORT_MATERIAL_ONLY);

    /* --- Clear all G-Buffer before writing in it --- */

    r3d_driver_set_depth_mask(GL_TRUE);
    r3d_driver_set_stencil_mask(0xFF);

    R3D_TARGET_BIND_CLEAR(0, true, R3D_TARGET_GBUFFER, R3D_TARGET_SPECULAR, R3D_TARGET_SCENE_0);

    /* --- Deferred path for opaques and decals --- */

    r3d_target_t sceneTarget = R3D_TARGET_SCENE_0;
    r3d_target_t ssaoSource  = R3D_TARGET_INVALID;
    r3d_target_t ssilSource  = R3D_TARGET_INVALID;
    r3d_target_t ssgiSource  = R3D_TARGET_INVALID;
    r3d_target_t ssrSource   = R3D_TARGET_INVALID;

    if (r3d_render_has_opaque())
    {
        pass_scene_geometry();

        if (r3d_render_has_decals()) pass_scene_decals();
        if (r3d_light_has_visible()) pass_deferred_lights();

        bool ssao = R3D.environment.ssao.enabled;
        bool ssil = R3D.environment.ssil.enabled;
        bool ssgi = R3D.environment.ssgi.enabled;
        bool ssr  = R3D.environment.ssr.enabled;
        bool vfog = R3D.environment.volumetricFog.enabled;
        bool dof  = R3D.environment.dof.mode;

        if (ssao || ssil || ssgi || ssr || vfog || dof)
        {
            pass_prepare_pyramid();

            if (ssao || ssil || ssgi || ssr) pass_prepare_downsample(R3D_TARGET_NORMAL, 1);
            // skip ssr check for radiance, we re-downsample during ssr for the full ambient reflection
            if (ssil || ssgi) pass_prepare_downsample(R3D_TARGET_RADIANCE, 1);
        }

        if (ssao) ssaoSource = pass_prepare_ssao();
        if (ssil) ssilSource = pass_prepare_ssil();
        if (ssgi) ssgiSource = pass_prepare_ssgi();
        pass_deferred_ambient(ssaoSource, ssilSource, ssgiSource);

        if (ssr) ssrSource = pass_prepare_ssr();
        pass_deferred_compose(sceneTarget, ssrSource);
    }
    else
    {
        // And clear all depth levels, needed for next passes like DoF
        int numLevels = r3d_target_get_num_levels(R3D_TARGET_DEPTH);
        for (int i = 1; i < numLevels; i++)
        {
            R3D_TARGET_BIND_CLEAR(i, true, R3D_TARGET_DEPTH);
        }
    }

    /* --- Then background/fog and forward rendering --- */

    pass_scene_background(sceneTarget);

    if (R3D.environment.fog.mode != R3D_FOG_DISABLED)
    {
        pass_deferred_fog(sceneTarget);
    }

    if (R3D.environment.volumetricFog.enabled)
    {
        pass_deferred_volumetric_fog(sceneTarget);
    }

    pass_scene_forward(sceneTarget);

    /* --- Applying effects over the scene and final blit --- */

    sceneTarget = pass_post_setup(sceneTarget);
    sceneTarget = pass_post_screen(R3D_SCREEN_SHADER_STAGE_SCENE, sceneTarget);

    if (R3D.environment.dof.mode != R3D_DOF_DISABLED)
    {
        sceneTarget = pass_post_dof(sceneTarget);
    }

    if (R3D.environment.bloom.mode != R3D_BLOOM_DISABLED)
    {
        sceneTarget = pass_post_bloom(sceneTarget);
    }

    if (R3D.environment.autoExposure.enabled)
    {
        sceneTarget = pass_post_auto_exposure(sceneTarget);
    }

    sceneTarget = pass_post_screen(R3D_SCREEN_SHADER_STAGE_POST, sceneTarget);
    sceneTarget = pass_post_output(sceneTarget);

    sceneTarget = pass_post_screen(R3D_SCREEN_SHADER_STAGE_OUTPUT, sceneTarget);

    switch (settings->antiAliasingMode)
    {
    case R3D_ANTI_ALIASING_MODE_FXAA:
        sceneTarget = pass_post_fxaa(sceneTarget);
        break;
    case R3D_ANTI_ALIASING_MODE_SMAA:
        sceneTarget = pass_post_smaa(sceneTarget);
        break;
    default:
        break;
    }

    sceneTarget = pass_post_screen(R3D_SCREEN_SHADER_STAGE_FINAL, sceneTarget);

    switch (settings->outputMode)
    {
    case R3D_OUTPUT_SCENE:    blit_to_screen(r3d_target_swap_scene(sceneTarget)); break;
    case R3D_OUTPUT_ALBEDO:   visualize_to_screen(R3D_TARGET_ALBEDO); break;
    case R3D_OUTPUT_NORMAL:   visualize_to_screen(R3D_TARGET_NORMAL); break;
    case R3D_OUTPUT_ORM:      visualize_to_screen(R3D_TARGET_ORM); break;
    case R3D_OUTPUT_RADIANCE: visualize_to_screen(R3D_TARGET_RADIANCE); break;
    case R3D_OUTPUT_SPECULAR: visualize_to_screen(R3D_TARGET_SPECULAR); break;
    case R3D_OUTPUT_SSAO:     visualize_to_screen(ssaoSource); break;
    case R3D_OUTPUT_SSIL:     visualize_to_screen(ssilSource); break;
    case R3D_OUTPUT_SSGI:     visualize_to_screen(ssgiSource); break;
    case R3D_OUTPUT_SSR:      visualize_to_screen(ssrSource); break;
    case R3D_OUTPUT_BLOOM:    visualize_to_screen(R3D_TARGET_BLOOM); break;
    case R3D_OUTPUT_DOF:      visualize_to_screen(R3D_TARGET_DOF_COC); break;
    }

    /* --- Reset internal stuff and states changed by R3D --- */

    r3d_stack_reset(R3D.stack);
    cleanup_after_render();

    R3D.viewport->lastRenderTime = GetTime();
    R3D.viewport->frameIndex++;
    R3D.viewport = NULL;
}

void R3D_BeginCluster(BoundingBox aabb)
{
    if (!r3d_render_cluster_begin(aabb))
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to begin cluster");
    }
}

void R3D_EndCluster(void)
{
    if (!r3d_render_cluster_end())
    {
        R3D_TRACELOG(LOG_WARNING, "Failed to end cluster");
    }
}

void R3D_PushLight(R3D_Light light)
{
    r3d_light_push(&light, NULL, false);
}

void R3D_PushLightEx(R3D_Light light, R3D_ShadowMap map, bool updateShadow)
{
    r3d_light_push(&light, &map, updateShadow);
}

void R3D_PushProbe(R3D_Probe probe, bool updateProbe)
{
    r3d_env_push_probe(&probe, updateProbe);
}

void R3D_DrawMesh(R3D_Mesh mesh, R3D_Material material, Vector3 position, float scale)
{
    Matrix transform = r3d_matrix_st((Vector3) {scale, scale, scale}, position);
    R3D_DrawMeshPro(mesh, material, transform);
}

void R3D_DrawMeshEx(R3D_Mesh mesh, R3D_Material material, Vector3 position, Quaternion rotation, Vector3 scale)
{
    Matrix transform = r3d_matrix_srt_quat(scale, rotation, position);
    R3D_DrawMeshPro(mesh, material, transform);
}

void R3D_DrawMeshPro(R3D_Mesh mesh, R3D_Material material, Matrix transform)
{
    if (!IS_MESH_VALID(mesh)) return;

    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.obb = R3D_GetOrientedBox(mesh.aabb, transform);

    r3d_render_group_push(&drawGroup);

    r3d_render_call_t drawCall = {0};
    drawCall.type = R3D_RENDER_CALL_MESH;
    drawCall.mesh.material = material;
    drawCall.mesh.instance = mesh;

    r3d_render_call_push(&drawCall);
}

void R3D_DrawMeshInstanced(R3D_Mesh mesh, R3D_Material material, R3D_InstanceBuffer instances, int count)
{
    R3D_DrawMeshInstancedPro(mesh, material, instances, 0, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawMeshInstancedEx(R3D_Mesh mesh, R3D_Material material, R3D_InstanceBuffer instances, int offset, int count)
{
    R3D_DrawMeshInstancedPro(mesh, material, instances, offset, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawMeshInstancedPro(R3D_Mesh mesh, R3D_Material material, R3D_InstanceBuffer instances, int offset, int count, Matrix transform)
{
    if (count <= 0) return;
    if (!IS_MESH_VALID(mesh)) return;

    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.instances = instances;
    drawGroup.instanceOffset = R3D_CLAMP(offset, 0, instances.capacity);
    drawGroup.instanceCount = R3D_CLAMP(count, 0, instances.capacity - offset);

    r3d_render_group_push(&drawGroup);

    r3d_render_call_t drawCall = {0};
    drawCall.type = R3D_RENDER_CALL_MESH;
    drawCall.mesh.material = material;
    drawCall.mesh.instance = mesh;

    r3d_render_call_push(&drawCall);
}

void R3D_DrawModel(R3D_Model model, Vector3 position, float scale)
{
    Matrix transform = r3d_matrix_st((Vector3) {scale, scale, scale}, position);
    R3D_DrawModelPro(model, transform);
}

void R3D_DrawModelEx(R3D_Model model, Vector3 position, Quaternion rotation, Vector3 scale)
{
    Matrix transform = r3d_matrix_srt_quat(scale, rotation, position);
    R3D_DrawModelPro(model, transform);
}

void R3D_DrawModelPro(R3D_Model model, Matrix transform)
{
    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.obb = R3D_GetOrientedBox(model.aabb, transform);
    drawGroup.skinTexture = model.skeleton.skinTexture;

    r3d_render_group_push(&drawGroup);

    for (int i = 0; i < model.meshCount; i++)
    {
        const R3D_Mesh* mesh = &model.meshes[i];
        if (!IS_MESH_VALID(*mesh)) continue;

        r3d_render_call_t drawCall = {0};
        drawCall.type = R3D_RENDER_CALL_MESH;
        drawCall.mesh.material = model.materials[model.meshMaterials[i]];
        drawCall.mesh.instance = *mesh;

        r3d_render_call_push(&drawCall);
    }
}

void R3D_DrawModelInstanced(R3D_Model model, R3D_InstanceBuffer instances, int count)
{
    R3D_DrawModelInstancedPro(model, instances, 0, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawModelInstancedEx(R3D_Model model, R3D_InstanceBuffer instances, int offset, int count)
{
    R3D_DrawModelInstancedPro(model, instances, offset, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawModelInstancedPro(R3D_Model model, R3D_InstanceBuffer instances, int offset, int count, Matrix transform)
{
    if (count <= 0) return;

    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.skinTexture = model.skeleton.skinTexture;
    drawGroup.instances = instances;
    drawGroup.instanceOffset = R3D_CLAMP(offset, 0, instances.capacity);
    drawGroup.instanceCount = R3D_CLAMP(count, 0, instances.capacity - offset);

    r3d_render_group_push(&drawGroup);

    for (int i = 0; i < model.meshCount; i++)
    {
        const R3D_Mesh* mesh = &model.meshes[i];
        if (!IS_MESH_VALID(*mesh)) continue;

        r3d_render_call_t drawCall = {0};
        drawCall.type = R3D_RENDER_CALL_MESH;
        drawCall.mesh.material = model.materials[model.meshMaterials[i]];
        drawCall.mesh.instance = *mesh;

        r3d_render_call_push(&drawCall);
    }
}

void R3D_DrawAnimatedModel(R3D_Model model, R3D_AnimationPlayer player, Vector3 position, float scale)
{
    Matrix transform = r3d_matrix_st((Vector3) {scale, scale, scale}, position);
    R3D_DrawAnimatedModelPro(model, player, transform);
}

void R3D_DrawAnimatedModelEx(R3D_Model model, R3D_AnimationPlayer player, Vector3 position, Quaternion rotation, Vector3 scale)
{
    Matrix transform = r3d_matrix_srt_quat(scale, rotation, position);
    R3D_DrawAnimatedModelPro(model, player, transform);
}

void R3D_DrawAnimatedModelPro(R3D_Model model, R3D_AnimationPlayer player, Matrix transform)
{
    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.obb = R3D_GetOrientedBox(model.aabb, transform);

    drawGroup.skinTexture = (player.skinTexture > 0)
        ? player.skinTexture : model.skeleton.skinTexture;

    r3d_render_group_push(&drawGroup);

    for (int i = 0; i < model.meshCount; i++)
    {
        const R3D_Mesh* mesh = &model.meshes[i];
        if (!IS_MESH_VALID(*mesh)) continue;

        r3d_render_call_t drawCall = {0};
        drawCall.type = R3D_RENDER_CALL_MESH;
        drawCall.mesh.material = model.materials[model.meshMaterials[i]];
        drawCall.mesh.instance = *mesh;

        r3d_render_call_push(&drawCall);
    }
}

void R3D_DrawAnimatedModelInstanced(R3D_Model model, R3D_AnimationPlayer player, R3D_InstanceBuffer instances, int count)
{
    R3D_DrawAnimatedModelInstancedPro(model, player, instances, 0, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawAnimatedModelInstancedEx(R3D_Model model, R3D_AnimationPlayer player, R3D_InstanceBuffer instances, int offset, int count)
{
    R3D_DrawAnimatedModelInstancedPro(model, player, instances, offset, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawAnimatedModelInstancedPro(R3D_Model model, R3D_AnimationPlayer player, R3D_InstanceBuffer instances, int offset, int count, Matrix transform)
{
    if (count <= 0) return;

    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.instances = instances;
    drawGroup.instanceOffset = R3D_CLAMP(offset, 0, instances.capacity);
    drawGroup.instanceCount = R3D_CLAMP(count, 0, instances.capacity - offset);

    drawGroup.skinTexture = (player.skinTexture > 0)
        ? player.skinTexture : model.skeleton.skinTexture;

    r3d_render_group_push(&drawGroup);

    for (int i = 0; i < model.meshCount; i++)
    {
        const R3D_Mesh* mesh = &model.meshes[i];
        if (!IS_MESH_VALID(*mesh)) continue;

        r3d_render_call_t drawCall = {0};
        drawCall.type = R3D_RENDER_CALL_MESH;
        drawCall.mesh.material = model.materials[model.meshMaterials[i]];
        drawCall.mesh.instance = *mesh;

        r3d_render_call_push(&drawCall);
    }
}

void R3D_DrawDecal(R3D_Decal decal, Vector3 position, float scale)
{
    Matrix transform = r3d_matrix_st((Vector3) {scale, scale, scale}, position);
    R3D_DrawDecalPro(decal, transform);
}

void R3D_DrawDecalEx(R3D_Decal decal, Vector3 position, Quaternion rotation, Vector3 scale)
{
    Matrix transform = r3d_matrix_srt_quat(scale, rotation, position);
    R3D_DrawDecalPro(decal, transform);
}

void R3D_DrawDecalPro(R3D_Decal decal, Matrix transform)
{
    decal.normalThreshold = (decal.normalThreshold == 0.0) ? PI * 2 : decal.normalThreshold * DEG2RAD;
    decal.fadeWidth = decal.fadeWidth * DEG2RAD;

    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.obb = R3D_GetOrientedBox(R3D_AABB_UNIT, transform);

    r3d_render_group_push(&drawGroup);

    r3d_render_call_t drawCall = {0};
    drawCall.type = R3D_RENDER_CALL_DECAL;
    drawCall.decal.instance = decal;

    r3d_render_call_push(&drawCall);
}

void R3D_DrawDecalInstanced(R3D_Decal decal, R3D_InstanceBuffer instances, int count)
{
    R3D_DrawDecalInstancedPro(decal, instances, 0, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawDecalInstancedEx(R3D_Decal decal, R3D_InstanceBuffer instances, int offset, int count)
{
    R3D_DrawDecalInstancedPro(decal, instances, offset, count, R3D_MATRIX_IDENTITY);
}

void R3D_DrawDecalInstancedPro(R3D_Decal decal, R3D_InstanceBuffer instances, int offset, int count, Matrix transform)
{
    if (count <= 0) return;

    decal.normalThreshold = (decal.normalThreshold == 0.0) ? PI * 2 : decal.normalThreshold * DEG2RAD;
    decal.fadeWidth = decal.fadeWidth * DEG2RAD;

    r3d_render_group_t drawGroup = {0};
    drawGroup.transform = transform;
    drawGroup.instances = instances;
    drawGroup.instanceOffset = R3D_CLAMP(offset, 0, instances.capacity);
    drawGroup.instanceCount = R3D_CLAMP(count, 0, instances.capacity - offset);

    r3d_render_group_push(&drawGroup);

    r3d_render_call_t drawCall = {0};
    drawCall.type = R3D_RENDER_CALL_DECAL;
    drawCall.decal.instance = decal;

    r3d_render_call_push(&drawCall);
}

// ========================================
// INTERNAL FUNCTIONS
// ========================================

static Rectangle resolve_output_rect(RenderTexture target, Rectangle rect)
{
    if (rect.width > 0.0f && rect.height > 0.0f) return rect;

    bool hasTarget = (target.id != 0 && target.texture.id != 0);
    int w = hasTarget ? target.texture.width : GetRenderWidth();
    int h = hasTarget ? target.texture.height : GetRenderHeight();

    return (Rectangle) {0.0f, 0.0f, (float)R3D_MAX(w, 1), (float)R3D_MAX(h, 1)};
}

static Rectangle fit_aspect(Rectangle rect, double aspect)
{
    double rectAspect = (double)rect.width / (double)rect.height;

    if (aspect > rectAspect)
    {
        float newH = (float)((double)rect.width / aspect);
        rect.y += (rect.height - newH) * 0.5f;
        rect.height = newH;
    }
    else
    {
        float newW = (float)((double)rect.height * aspect);
        rect.x += (rect.width - newW) * 0.5f;
        rect.width = newW;
    }

    return rect;
}

/*
 * Resolves the render size, the presented area and the projection aspect from the viewport settings.
 * The render size is limited to the capacity, keeping its aspect.
 */
static void resolve_render_size(Rectangle output, int* outW, int* outH, Rectangle* outPresent, double* outAspect)
{
    R3D_Viewport* viewport = R3D.viewport;
    const R3D_ViewportSettings* settings = &viewport->settings;

    double outputAspect = (double)output.width / (double)output.height;
    float w = 0.0f, h = 0.0f;

    if (settings->renderWidth > 0 && settings->renderHeight > 0)
    {
        w = (float)settings->renderWidth;
        h = (float)settings->renderHeight;

        bool keep = (settings->aspectMode == R3D_ASPECT_KEEP);
        *outAspect = keep ? (double)w / (double)h : outputAspect;
        *outPresent = keep ? fit_aspect(output, *outAspect) : output;
    }
    else
    {
        float scale = (settings->renderScale > 0.0f) ? settings->renderScale : 1.0f;
        w = output.width * scale;
        h = output.height * scale;

        *outAspect = outputAspect;
        *outPresent = output;
    }

    int capW = viewport->targets->capW;
    int capH = viewport->targets->capH;

    if (w > capW || h > capH)
    {
        float f = fminf(capW / w, capH / h);
        w *= f;
        h *= f;

        if (!viewport->clampWarned)
        {
            R3D_TRACELOG(LOG_WARNING, "Render size exceeds the viewport capacity (%dx%d), it will be reduced", capW, capH);
            viewport->clampWarned = true;
        }
    }

    *outW = R3D_CLAMP((int)(w + 0.5f), 1, capW);
    *outH = R3D_CLAMP((int)(h + 0.5f), 1, capH);
}

void update_view_state(R3D_Camera camera, Rectangle outputRect)
{
    Rectangle output = resolve_output_rect(R3D.screen, outputRect);

    Rectangle present = {0};
    double aspect = 1.0;

    resolve_render_size(output, &R3D.renderWidth, &R3D.renderHeight, &present, &aspect);

    Matrix matView = R3D_GetCameraView(camera);
    Matrix matProj = R3D_GetCameraProjection(camera, aspect);
    Matrix matViewProj = MatrixMultiply(matView, matProj);

    R3D.viewState.camera = camera;
    R3D.viewState.outputRect = present;
    R3D.viewState.frustum = R3D_ComputeFrustum(matViewProj);
    R3D.viewState.view = matView;
    R3D.viewState.proj = matProj;
    R3D.viewState.invView = MatrixInvert(matView);
    R3D.viewState.invProj = MatrixInvert(matProj);
    R3D.viewState.viewProj = matViewProj;
    R3D.viewState.aspect = aspect;
}

void upload_light_array_block_for_mesh(const r3d_render_call_t* call, bool shadow)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine

    r3d_shader_block_light_array_t lights = {0};

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const BoundingBox* localAabb = &call->mesh.instance.aabb;

    bool testBounds = !r3d_render_has_instances(group) &&
        (memcmp(localAabb, &(BoundingBox){0}, sizeof(BoundingBox)) != 0);

    BoundingBox worldAabb = {0};
    if (testBounds)
    {
        worldAabb = R3D_TransformBoundingBox(*localAabb, group->transform);
    }

    R3D_LIGHT_FOR_EACH_VISIBLE(light)
    {
        // Check if the geometry touches the light volume
        if (testBounds && light->type != R3D_LIGHT_DIR)
        {
            if (!CheckCollisionBoxSphere(worldAabb, light->volume.center, light->volume.radius))
            {
                continue;
            }
        }

        r3d_shader_block_light_t* data = &lights.uLights[lights.uNumLights];
        data->viewProj        = MatrixTranspose(light->viewProj);
        data->color           = light->color;
        data->position        = light->position;
        data->direction       = light->direction;
        data->energy          = light->energy;
        data->specular        = light->specular;
        data->range           = light->range;
        data->falloff         = light->falloff;
        data->innerCutOff     = light->innerCutOff;
        data->outerCutOff     = light->outerCutOff;
        data->fogEnergy       = light->fogEnergy;
        data->shadowSoftness  = light->shadowSoftness;
        data->shadowOpacity   = light->shadowOpacity;
        data->shadowDepthBias = light->shadowDepthBias;
        data->shadowSlopeBias = light->shadowSlopeBias;
        data->shadowFar       = light->shadowFar;
        data->shadowLayer     = shadow ? light->shadowLayer : -1;
        data->type            = light->type;

        if (++lights.uNumLights == R3D_HINT(R3D_HINT_FORWARD_LIGHT_PER_MESH))
        {
            break;
        }
    }

    r3d_shader_set_uniform_block(R3D_SHADER_BLOCK_LIGHT_ARRAY, &lights, true);
}

void upload_frame_block(void)
{
    int capW = 0, capH = 0;
    r3d_target_get_capacity(&capW, &capH, 0);

    float renderW = (float)R3D_TARGET_RENDER_W;
    float renderH = (float)R3D_TARGET_RENDER_H;

    r3d_shader_block_frame_t frame = {
        .screenSize = (Vector2) {renderW, renderH},
        .texelSize  = (Vector2) {1.0f / renderW, 1.0f / renderH},
        .targetSize = (Vector2) {(float)capW, (float)capH},
        .uvScale    = (Vector2) {renderW / capW, renderH / capH},
        .time       = (float)GetTime(),
        .index      = R3D.viewport->frameIndex,
    };

    r3d_shader_set_uniform_block(R3D_SHADER_BLOCK_FRAME, &frame, false);
}

void upload_view_block(void)
{
    r3d_shader_block_view_t view = {
        .position = R3D.viewState.camera.position,
        .view     = MatrixTranspose(R3D.viewState.view),
        .invView  = MatrixTranspose(R3D.viewState.invView),
        .proj     = MatrixTranspose(R3D.viewState.proj),
        .invProj  = MatrixTranspose(R3D.viewState.invProj),
        .viewProj = MatrixTranspose(R3D.viewState.viewProj),
        .projMode = R3D.viewState.camera.projection,
        .aspect   = (float)R3D.viewState.aspect,
        .near     = (float)R3D.viewState.camera.nearPlane,
        .far      = (float)R3D.viewState.camera.farPlane,
    };

    r3d_shader_set_uniform_block(R3D_SHADER_BLOCK_VIEW, &view, false);
}

void upload_env_block(void)
{
    R3D_STACK_SCOPE(&R3D.stack, sizeof(r3d_shader_block_env_t))
    {
        const R3D_EnvBackground* background = &R3D.environment.background;
        const R3D_EnvAmbient* ambient = &R3D.environment.ambient;

        r3d_shader_block_env_t* env = r3d_stack_alloc(&R3D.stack, sizeof(r3d_shader_block_env_t));

        int iIlluminationProbe = 0;
        R3D_ENV_FOR_EACH_ILLUMINATION_PROBE(probe)
        {
            env->uIlluminationProbes[iIlluminationProbe] = (r3d_shader_block_env_probe_t) {
                .position = probe->position,
                .falloff  = probe->falloff,
                .range    = probe->range,
                .layer    = (int)probe->handle - 1,
            };
            if (++iIlluminationProbe >= R3D_HINT(R3D_HINT_PROBE_ILLUMINATION_MAX_ACTIVE))
            {
                break;
            }
        }

        int iReflectionProbe = 0;
        R3D_ENV_FOR_EACH_REFLECTION_PROBE(probe)
        {
            env->uReflectionProbes[iReflectionProbe] = (r3d_shader_block_env_probe_t) {
                .position = probe->position,
                .falloff  = probe->falloff,
                .range    = probe->range,
                .layer    = (int)probe->handle - 1,
            };
            if (++iReflectionProbe >= R3D_HINT(R3D_HINT_PROBE_REFLECTION_MAX_ACTIVE))
            {
                break;
            }
        }

        env->uAmbient.rotation   = background->rotation;
        env->uAmbient.color      = r3d_color_srgb_to_linear_vec4(ambient->color);
        env->uAmbient.energy     = ambient->energy;
        env->uAmbient.irradiance = (int)ambient->map.irradiance - 1;
        env->uAmbient.prefilter  = (int)ambient->map.prefilter - 1;

        env->uNumIlluminationProbes = iIlluminationProbe;
        env->uNumReflectionProbes   = iReflectionProbe;
        env->uNumPrefilterLevels    = r3d_get_mip_levels_1d(R3D_HINT(R3D_HINT_IBL_PREFILTER_SIZE));

        r3d_shader_set_uniform_block(R3D_SHADER_BLOCK_ENV, env, false);
    }
}

void upload_fx_block(void)
{
    const R3D_Environment* env = &R3D.environment;

    r3d_shader_block_fx_t block = {0};

    if (env->ssao.enabled)
    {
        block.uSsao.sampleCount = env->ssao.sampleCount;
        block.uSsao.intensity   = env->ssao.intensity;
        block.uSsao.power       = env->ssao.power;
        block.uSsao.radius      = env->ssao.radius;
        block.uSsao.bias        = env->ssao.bias;
        block.uSsao.enabled     = env->ssao.enabled;
    }

    if (env->ssil.enabled)
    {
        block.uSsil.sampleCount = env->ssil.sampleCount;
        block.uSsil.giIntensity = env->ssil.giIntensity;
        block.uSsil.aoIntensity = env->ssil.aoIntensity;
        block.uSsil.aoPower     = env->ssil.aoPower;
        block.uSsil.radius      = env->ssil.radius;
        block.uSsil.bias        = env->ssil.bias;
        block.uSsil.enabled     = env->ssil.enabled;
    }

    if (env->ssgi.enabled)
    {
        block.uSsgi.sliceCount      = env->ssgi.sliceCount;
        block.uSsgi.edgeFade        = env->ssgi.edgeFade;
        block.uSsgi.distanceFalloff = env->ssgi.distanceFalloff;
        block.uSsgi.normalRejection = env->ssgi.normalRejection;
        block.uSsgi.intensity       = env->ssgi.intensity;
        block.uSsgi.enabled         = env->ssgi.enabled;
    }

    if (env->ssr.enabled)
    {
        block.uSsr.maxLevel      = r3d_target_get_region_max_level(R3D_TARGET_SSR) - r3d_target_get_min_level(R3D_TARGET_SSR);
        block.uSsr.maxIterations = env->ssr.maxIterations;
        block.uSsr.thickness     = env->ssr.thickness;
        block.uSsr.edgeFade      = env->ssr.edgeFade;
        block.uSsr.enabled       = env->ssr.enabled;
    }

    if (env->fog.mode != R3D_FOG_DISABLED)
    {
        block.uFog.color     = r3d_color_srgb_to_linear_vec4(env->fog.color);
        block.uFog.start     = env->fog.start;
        block.uFog.end       = env->fog.end;
        block.uFog.density   = env->fog.density;
        block.uFog.skyAffect = env->fog.skyAffect;
        block.uFog.mode      = env->fog.mode;
    }

    if (env->volumetricFog.enabled)
    {
        block.uVFog.scatteringColor   = r3d_color_srgb_to_linear_vec4(env->volumetricFog.scatteringColor);
        block.uVFog.emissionColor     = r3d_color_srgb_to_linear_vec4(env->volumetricFog.emissionColor);
        block.uVFog.scatteringDensity = env->volumetricFog.scatteringDensity;
        block.uVFog.absortionDensity  = env->volumetricFog.absortionDensity;
        block.uVFog.anisotropy        = env->volumetricFog.anisotropy;
        block.uVFog.emissionEnergy    = env->volumetricFog.emissionEnergy;
        block.uVFog.skyAffect         = env->volumetricFog.skyAffect;
        block.uVFog.dist              = env->volumetricFog.length;
        block.uVFog.stepSize          = env->volumetricFog.stepSize;
        block.uVFog.enabled           = env->volumetricFog.enabled;
    }

    if (env->dof.mode != R3D_DOF_DISABLED)
    {
        block.uDof.focusPoint  = env->dof.focusPoint;
        block.uDof.focusScale  = env->dof.focusScale;
        block.uDof.nearScale   = env->dof.nearScale;
        block.uDof.maxBlurSize = env->dof.maxBlurSize * 0.5f;
        block.uDof.mode        = env->dof.mode;
    }

    if (env->bloom.mode != R3D_BLOOM_DISABLED)
    {
        float knee = env->bloom.threshold * env->bloom.softThreshold;
        block.uBloom.prefilter.x = env->bloom.threshold;
        block.uBloom.prefilter.y = env->bloom.threshold - knee;
        block.uBloom.prefilter.z = 2.0f * knee;
        block.uBloom.prefilter.w = 0.25f / (knee + 0.00001f);
        block.uBloom.intensity   = env->bloom.intensity;
        block.uBloom.mode        = env->bloom.mode;
    }

    block.uTonemap.mode     = env->tonemap.mode;
    block.uTonemap.exposure = env->tonemap.exposure;
    block.uTonemap.white    = env->tonemap.white;

    block.uBcs.brightness = env->color.brightness;
    block.uBcs.contrast   = env->color.contrast;
    block.uBcs.saturation = env->color.saturation;

    r3d_shader_set_uniform_block(R3D_SHADER_BLOCK_FX, &block, false);
}

void raster_depth(const r3d_render_call_t* call, const Matrix* viewProj, const r3d_light_shadow_job_t* shadowJob)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine
    R3D_ASSERT(shadowJob != NULL);                  //< Only used for shadow maps

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Material* material = &call->mesh.material;
    const R3D_Mesh* mesh = &call->mesh.instance;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->mesh.material.shader;
    R3D_SHADER_USE_SELECT(scene.depth, shader);

    /* --- Send matrices --- */

    R3D_SHADER_SET_MAT4_SELECT(scene.depth, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.depth, shader, uMatViewProj, *viewProj);

    /* --- Send skinning related data --- */

    if (group->skinTexture > 0)
    {
        R3D_SHADER_BIND_SAMPLER_SELECT(scene.depth, shader, uBoneMatricesTex, group->skinTexture);
        R3D_SHADER_SET_INT_SELECT(scene.depth, shader, uSkinning, true);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.depth, shader, uSkinning, false);
    }

    /* --- Send billboard related data --- */

    R3D_SHADER_SET_INT_SELECT(scene.depth, shader, uBillboard, material->billboardMode);
    if (material->billboardMode != R3D_BILLBOARD_DISABLED)
    {
        R3D_SHADER_SET_MAT4_SELECT(scene.depth, shader, uMatInvView, R3D.viewState.invView);
    }

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.depth, shader, uTexCoordOffset, material->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.depth, shader, uTexCoordScale, material->uvScale);

    /* --- Set transparency material data --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.depth, shader, uAlbedoMap, R3D_TEXTURE_SELECT(material->albedo.texture.id, WHITE));
    R3D_SHADER_SET_COL4_SELECT(scene.depth, shader, uAlbedoColor, material->albedo.color);
    R3D_SHADER_SET_FLOAT_SELECT(scene.depth, shader, uAlphaCutoff, material->alphaCutoff);

    /* --- Applying material parameters that are independent of shaders --- */

    r3d_driver_set_shadow_cast_mode(mesh->shadowCastMode, material->cullMode);

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.depth, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.depth, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void raster_depth_cube(const r3d_render_call_t* call, const Matrix* viewProj, const r3d_light_shadow_job_t* shadowJob)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine
    R3D_ASSERT(shadowJob != NULL);                  //< Only used for shadow maps

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Material* material = &call->mesh.material;
    const R3D_Mesh* mesh = &call->mesh.instance;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->mesh.material.shader;
    R3D_SHADER_USE_SELECT(scene.depthCube, shader);

    /* --- Set shadow related data --- */

    R3D_SHADER_SET_FLOAT_SELECT(scene.depthCube, shader, uFar, shadowJob->far);
    R3D_SHADER_SET_VEC3_SELECT(scene.depthCube, shader, uViewPosition, shadowJob->position);

    /* --- Send matrices --- */

    R3D_SHADER_SET_MAT4_SELECT(scene.depthCube, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.depthCube, shader, uMatViewProj, *viewProj);

    /* --- Send skinning related data --- */

    if (group->skinTexture > 0)
    {
        R3D_SHADER_BIND_SAMPLER_SELECT(scene.depthCube, shader, uBoneMatricesTex, group->skinTexture);
        R3D_SHADER_SET_INT_SELECT(scene.depthCube, shader, uSkinning, true);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.depthCube, shader, uSkinning, false);
    }

    /* --- Send billboard related data --- */

    R3D_SHADER_SET_INT_SELECT(scene.depthCube, shader, uBillboard, material->billboardMode);
    if (material->billboardMode != R3D_BILLBOARD_DISABLED)
    {
        R3D_SHADER_SET_MAT4_SELECT(scene.depthCube, shader, uMatInvView, R3D.viewState.invView);
    }

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.depthCube, shader, uTexCoordOffset, material->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.depthCube, shader, uTexCoordScale, material->uvScale);

    /* --- Set transparency material data --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.depthCube, shader, uAlbedoMap, R3D_TEXTURE_SELECT(material->albedo.texture.id, WHITE));
    R3D_SHADER_SET_COL4_SELECT(scene.depthCube, shader, uAlbedoColor, material->albedo.color);
    R3D_SHADER_SET_FLOAT_SELECT(scene.depthCube, shader, uAlphaCutoff, material->alphaCutoff);

    /* --- Applying material parameters that are independent of shaders --- */

    r3d_driver_set_shadow_cast_mode(mesh->shadowCastMode, material->cullMode);

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.depthCube, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.depthCube, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void raster_probe_forward(const r3d_render_call_t* call, const r3d_env_probe_job_t* job, int face, bool opaque)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Material* material = &call->mesh.material;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->mesh.material.shader;
    R3D_SHADER_USE_SELECT(scene.probeForward, shader);

    /* --- Set probe related data --- */

    R3D_SHADER_SET_VEC3_SELECT(scene.probeForward, shader, uViewPosition, job->position);
    R3D_SHADER_SET_INT_SELECT(scene.probeForward, shader, uProbeInterior, job->interior);

    /* --- Send matrices --- */

    Matrix matNormal = r3d_matrix_normal(&group->transform);

    R3D_SHADER_SET_MAT4_SELECT(scene.probeForward, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeForward, shader, uMatNormal, matNormal);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeForward, shader, uMatView, job->view[face]);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeForward, shader, uMatInvView, job->invView[face]);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeForward, shader, uMatViewProj, job->viewProj[face]);

    /* --- Send skinning related data --- */

    if (group->skinTexture > 0)
    {
        R3D_SHADER_BIND_SAMPLER_SELECT(scene.probeForward, shader, uBoneMatricesTex, group->skinTexture);
        R3D_SHADER_SET_INT_SELECT(scene.probeForward, shader, uSkinning, true);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.probeForward, shader, uSkinning, false);
    }

    /* --- Send billboard related data --- */

    R3D_SHADER_SET_INT_SELECT(scene.probeForward, shader, uBillboard, material->billboardMode);

    /* --- Set factor material maps --- */

    bool hybrid = (material->transparencyMode == R3D_TRANSPARENCY_HYBRID);
    float cutoffSign = opaque ? 1.0f : (hybrid ? -1.0f : 0.0f);

    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uEmissionEnergy, material->emission.energy);
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uAlphaCutoff, material->alphaCutoff);
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uCutoffSign, cutoffSign);
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uNormalScale, material->normal.scale);
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uOcclusion, Clamp(material->orm.occlusion, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uRoughness, Clamp(material->orm.roughness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uMetalness, Clamp(material->orm.metalness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeForward, shader, uSpecular, Clamp(material->orm.specular, 0.0f, 1.0f));

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.probeForward, shader, uTexCoordOffset, material->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.probeForward, shader, uTexCoordScale, material->uvScale);

    /* --- Set color material maps --- */

    R3D_SHADER_SET_COL4_SELECT(scene.probeForward, shader, uAlbedoColor, material->albedo.color);
    R3D_SHADER_SET_COL3_SELECT(scene.probeForward, shader, uEmissionColor, material->emission.color);

    /* --- Bind active texture maps --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.probeForward, shader, uAlbedoMap, R3D_TEXTURE_SELECT(material->albedo.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.probeForward, shader, uNormalMap, R3D_TEXTURE_SELECT(material->normal.texture.id, NORMAL));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.probeForward, shader, uEmissionMap, R3D_TEXTURE_SELECT(material->emission.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.probeForward, shader, uOrmMap, R3D_TEXTURE_SELECT(material->orm.texture.id, WHITE));

    /* --- Applying material parameters that are independent of shaders --- */

    r3d_driver_set_depth_state(material->depth);
    r3d_driver_set_stencil_state(material->stencil);
    r3d_driver_set_blend_mode(material->blendMode);
    r3d_driver_set_cull_mode(material->cullMode);

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.probeForward, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.probeForward, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void raster_probe_unlit(const r3d_render_call_t* call, const r3d_env_probe_job_t* job, int face, bool opaque)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Material* material = &call->mesh.material;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->mesh.material.shader;
    R3D_SHADER_USE_SELECT(scene.probeUnlit, shader);

    /* --- Send matrices --- */

    Matrix matNormal = r3d_matrix_normal(&group->transform);

    R3D_SHADER_SET_MAT4_SELECT(scene.probeUnlit, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeUnlit, shader, uMatNormal, matNormal);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeUnlit, shader, uMatView, job->view[face]);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeUnlit, shader, uMatInvView, job->invView[face]);
    R3D_SHADER_SET_MAT4_SELECT(scene.probeUnlit, shader, uMatViewProj, job->viewProj[face]);

    /* --- Send skinning related data --- */

    if (group->skinTexture > 0)
    {
        R3D_SHADER_BIND_SAMPLER_SELECT(scene.probeUnlit, shader, uBoneMatricesTex, group->skinTexture);
        R3D_SHADER_SET_INT_SELECT(scene.probeUnlit, shader, uSkinning, true);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.probeUnlit, shader, uSkinning, false);
    }

    /* --- Send billboard related data --- */

    R3D_SHADER_SET_INT_SELECT(scene.probeUnlit, shader, uBillboard, material->billboardMode);

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.probeUnlit, shader, uTexCoordOffset, material->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.probeUnlit, shader, uTexCoordScale, material->uvScale);

    /* --- Set color material maps --- */

    bool hybrid = (material->transparencyMode == R3D_TRANSPARENCY_HYBRID);
    float cutoffSign = opaque ? 1.0f : (hybrid ? -1.0f : 0.0f);

    R3D_SHADER_SET_COL4_SELECT(scene.probeUnlit, shader, uAlbedoColor, material->albedo.color);
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeUnlit, shader, uAlphaCutoff, material->alphaCutoff);
    R3D_SHADER_SET_FLOAT_SELECT(scene.probeUnlit, shader, uCutoffSign, cutoffSign);

    /* --- Bind active texture maps --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.probeUnlit, shader, uAlbedoMap, R3D_TEXTURE_SELECT(material->albedo.texture.id, WHITE));

    /* --- Applying material parameters that are independent of shaders --- */

    r3d_driver_set_depth_state(material->depth);
    r3d_driver_set_stencil_state(material->stencil);
    r3d_driver_set_blend_mode(material->blendMode);
    r3d_driver_set_cull_mode(material->cullMode);

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.probeUnlit, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.probeUnlit, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void raster_geometry(const r3d_render_call_t* call)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Material* material = &call->mesh.material;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->mesh.material.shader;
    R3D_SHADER_USE_SELECT(scene.geometry, shader);

    /* --- Send matrices --- */

    Matrix matNormal = r3d_matrix_normal(&group->transform);

    R3D_SHADER_SET_MAT4_SELECT(scene.geometry, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.geometry, shader, uMatNormal, matNormal);

    /* --- Send skinning related data --- */

    if (group->skinTexture > 0)
    {
        R3D_SHADER_BIND_SAMPLER_SELECT(scene.geometry, shader, uBoneMatricesTex, group->skinTexture);
        R3D_SHADER_SET_INT_SELECT(scene.geometry, shader, uSkinning, true);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.geometry, shader, uSkinning, false);
    }

    /* --- Send billboard related data --- */

    R3D_SHADER_SET_INT_SELECT(scene.geometry, shader, uBillboard, material->billboardMode);

    /* --- Set factor material maps --- */

    R3D_SHADER_SET_FLOAT_SELECT(scene.geometry, shader, uEmissionEnergy, material->emission.energy);
    R3D_SHADER_SET_FLOAT_SELECT(scene.geometry, shader, uAlphaCutoff, material->alphaCutoff);
    R3D_SHADER_SET_FLOAT_SELECT(scene.geometry, shader, uNormalScale, material->normal.scale);
    R3D_SHADER_SET_FLOAT_SELECT(scene.geometry, shader, uOcclusion, Clamp(material->orm.occlusion, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.geometry, shader, uRoughness, Clamp(material->orm.roughness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.geometry, shader, uMetalness, Clamp(material->orm.metalness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.geometry, shader, uSpecular, Clamp(material->orm.specular, 0.0f, 1.0f));

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.geometry, shader, uTexCoordOffset, material->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.geometry, shader, uTexCoordScale, material->uvScale);

    /* --- Set color material maps --- */

    R3D_SHADER_SET_COL4_SELECT(scene.geometry, shader, uAlbedoColor, material->albedo.color);
    R3D_SHADER_SET_COL3_SELECT(scene.geometry, shader, uEmissionColor, material->emission.color);

    /* --- Bind active texture maps --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.geometry, shader, uAlbedoMap, R3D_TEXTURE_SELECT(material->albedo.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.geometry, shader, uNormalMap, R3D_TEXTURE_SELECT(material->normal.texture.id, NORMAL));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.geometry, shader, uEmissionMap, R3D_TEXTURE_SELECT(material->emission.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.geometry, shader, uOrmMap, R3D_TEXTURE_SELECT(material->orm.texture.id, WHITE));

    /* --- Applying material parameters that are independent of shaders --- */

    r3d_driver_set_cull_mode(material->cullMode);
    r3d_driver_set_depth_state(material->depth);
    r3d_driver_set_stencil_state(material->stencil);

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.geometry, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.geometry, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void raster_decal(const r3d_render_call_t* call)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_DECAL); //< Paranoid assert, should be fine

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Decal* decal = &call->decal.instance;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->decal.instance.shader;
    R3D_SHADER_USE_SELECT(scene.decal, shader);

    /* --- Bind global textures --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.decal, shader, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 0));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.decal, shader, uGeomNormalTex, r3d_target_get(R3D_TARGET_GEOM_NORMAL));

    /* --- Set additional matrix uniforms --- */

    Matrix matNormal = r3d_matrix_normal(&group->transform);

    R3D_SHADER_SET_MAT4_SELECT(scene.decal, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.decal, shader, uMatNormal, matNormal);

    /* --- Set factor material maps --- */

    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uEmissionEnergy, decal->emission.energy);
    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uAlphaCutoff, decal->alphaCutoff);
    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uNormalScale, decal->normal.scale);
    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uOcclusion, Clamp(decal->orm.occlusion, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uRoughness, Clamp(decal->orm.roughness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uMetalness, Clamp(decal->orm.metalness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uSpecular, Clamp(decal->orm.specular, 0.0f, 1.0f));

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.decal, shader, uTexCoordOffset, decal->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.decal, shader, uTexCoordScale, decal->uvScale);

    /* --- Set color material maps --- */

    R3D_SHADER_SET_COL4_SELECT(scene.decal, shader, uAlbedoColor, decal->albedo.color);
    R3D_SHADER_SET_COL3_SELECT(scene.decal, shader, uEmissionColor, decal->emission.color);

    /* --- Set decal specific values --- */

    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uNormalThreshold, decal->normalThreshold);
    R3D_SHADER_SET_FLOAT_SELECT(scene.decal, shader, uFadeWidth, decal->fadeWidth);
    R3D_SHADER_SET_INT_SELECT(scene.decal, shader, uApplyColor, decal->applyColor && (decal->albedo.texture.id != 0));

    /* --- Bind active texture maps --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.decal, shader, uAlbedoMap, R3D_TEXTURE_SELECT(decal->albedo.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.decal, shader, uNormalMap, R3D_TEXTURE_SELECT(decal->normal.texture.id, NORMAL));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.decal, shader, uEmissionMap, R3D_TEXTURE_SELECT(decal->emission.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.decal, shader, uOrmMap, R3D_TEXTURE_SELECT(decal->orm.texture.id, WHITE));

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.decal, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.decal, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void raster_forward(const r3d_render_call_t* call)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Material* material = &call->mesh.material;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->mesh.material.shader;
    R3D_SHADER_USE_SELECT(scene.forward, shader);

    /* --- Set view related data --- */

    // NOTE: We don't use the UBO view position because this shader is reused by probes with their own view position
    R3D_SHADER_SET_VEC3_SELECT(scene.forward, shader, uViewPosition, R3D.viewState.camera.position);

    /* --- Send matrices --- */

    Matrix matNormal = r3d_matrix_normal(&group->transform);

    R3D_SHADER_SET_MAT4_SELECT(scene.forward, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.forward, shader, uMatNormal, matNormal);

    /* --- Send skinning related data --- */

    if (group->skinTexture > 0)
    {
        R3D_SHADER_BIND_SAMPLER_SELECT(scene.forward, shader, uBoneMatricesTex, group->skinTexture);
        R3D_SHADER_SET_INT_SELECT(scene.forward, shader, uSkinning, true);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.forward, shader, uSkinning, false);
    }

    /* --- Send billboard related data --- */

    R3D_SHADER_SET_INT_SELECT(scene.forward, shader, uBillboard, material->billboardMode);

    /* --- Set factor material maps --- */

    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uEmissionEnergy, material->emission.energy);
    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uAlphaCutoff, material->alphaCutoff);
    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uCutoffSign, (material->transparencyMode == R3D_TRANSPARENCY_HYBRID) ? -1.0f : 0.0f);
    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uNormalScale, material->normal.scale);
    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uOcclusion, Clamp(material->orm.occlusion, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uRoughness, Clamp(material->orm.roughness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uMetalness, Clamp(material->orm.metalness, 0.0f, 1.0f));
    R3D_SHADER_SET_FLOAT_SELECT(scene.forward, shader, uSpecular, Clamp(material->orm.specular, 0.0f, 1.0f));

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.forward, shader, uTexCoordOffset, material->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.forward, shader, uTexCoordScale, material->uvScale);

    /* --- Set color material maps --- */

    R3D_SHADER_SET_COL4_SELECT(scene.forward, shader, uAlbedoColor, material->albedo.color);
    R3D_SHADER_SET_COL3_SELECT(scene.forward, shader, uEmissionColor, material->emission.color);

    /* --- Bind active texture maps --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.forward, shader, uAlbedoMap, R3D_TEXTURE_SELECT(material->albedo.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.forward, shader, uNormalMap, R3D_TEXTURE_SELECT(material->normal.texture.id, NORMAL));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.forward, shader, uEmissionMap, R3D_TEXTURE_SELECT(material->emission.texture.id, WHITE));
    R3D_SHADER_BIND_SAMPLER_SELECT(scene.forward, shader, uOrmMap, R3D_TEXTURE_SELECT(material->orm.texture.id, WHITE));

    /* --- Applying material parameters that are independent of shaders --- */

    r3d_driver_set_depth_state(material->depth);
    r3d_driver_set_stencil_state(material->stencil);
    r3d_driver_set_blend_mode(material->blendMode);
    r3d_driver_set_cull_mode(material->cullMode);

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.forward, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.forward, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void raster_unlit(const r3d_render_call_t* call, bool opaque)
{
    R3D_ASSERT(call->type == R3D_RENDER_CALL_MESH); //< Paranoid assert, should be fine

    const r3d_render_group_t* group = r3d_render_get_call_group(call);
    const R3D_Material* material = &call->mesh.material;

    /* --- Use shader --- */

    R3D_SurfaceShader* shader = call->mesh.material.shader;
    R3D_SHADER_USE_SELECT(scene.unlit, shader);

    /* --- Send matrices --- */

    Matrix matNormal = r3d_matrix_normal(&group->transform);

    R3D_SHADER_SET_MAT4_SELECT(scene.unlit, shader, uMatModel, group->transform);
    R3D_SHADER_SET_MAT4_SELECT(scene.unlit, shader, uMatNormal, matNormal);

    /* --- Send skinning related data --- */

    if (group->skinTexture > 0)
    {
        R3D_SHADER_BIND_SAMPLER_SELECT(scene.unlit, shader, uBoneMatricesTex, group->skinTexture);
        R3D_SHADER_SET_INT_SELECT(scene.unlit, shader, uSkinning, true);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.unlit, shader, uSkinning, false);
    }

    /* --- Send billboard related data --- */

    R3D_SHADER_SET_INT_SELECT(scene.unlit, shader, uBillboard, material->billboardMode);

    /* --- Set texcoord offset/scale --- */

    R3D_SHADER_SET_VEC2_SELECT(scene.unlit, shader, uTexCoordOffset, material->uvOffset);
    R3D_SHADER_SET_VEC2_SELECT(scene.unlit, shader, uTexCoordScale, material->uvScale);

    /* --- Set color material maps --- */

    bool hybrid = (material->transparencyMode == R3D_TRANSPARENCY_HYBRID);
    float cutoffSign = opaque ? 1.0f : (hybrid ? -1.0f : 0.0f);

    R3D_SHADER_SET_COL4_SELECT(scene.unlit, shader, uAlbedoColor, material->albedo.color);
    R3D_SHADER_SET_FLOAT_SELECT(scene.unlit, shader, uAlphaCutoff, material->alphaCutoff);
    R3D_SHADER_SET_FLOAT_SELECT(scene.unlit, shader, uCutoffSign, cutoffSign);

    /* --- Bind active texture maps --- */

    R3D_SHADER_BIND_SAMPLER_SELECT(scene.unlit, shader, uAlbedoMap, R3D_TEXTURE_SELECT(material->albedo.texture.id, WHITE));

    /* --- Applying material parameters that are independent of shaders --- */

    r3d_driver_set_depth_state(material->depth);
    r3d_driver_set_stencil_state(material->stencil);
    if (!opaque) r3d_driver_set_blend_mode(material->blendMode);
    r3d_driver_set_cull_mode(material->cullMode);

    /* --- Rendering the object corresponding to the draw call --- */

    if (r3d_render_has_instances(group))
    {
        R3D_SHADER_SET_INT_SELECT(scene.unlit, shader, uInstancing, true);
        r3d_render_draw_instanced(call);
    }
    else
    {
        R3D_SHADER_SET_INT_SELECT(scene.unlit, shader, uInstancing, false);
        r3d_render_draw(call);
    }
}

void pass_scene_shadows(void)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_depth_func(GL_LEQUAL);
    r3d_driver_set_depth_mask(GL_TRUE);

    #define COND (                                                          \
        (call->mesh.instance.shadowCastMode != R3D_SHADOW_CAST_DISABLED) && \
        IS_MESH_VISIBLE(call->mesh.instance, job->cullMask)                 \
    )

    R3D_LIGHT_FOR_EACH_SHADOW_JOB(job)
    {
        r3d_light_bind_shadow_fbo(job->type, job->shadowLayer, job->layerFace);
        glClear(GL_DEPTH_BUFFER_BIT);

        const R3D_Frustum* frustum = &job->frustum;
        r3d_render_cull_groups(frustum);

        R3D_RENDER_FOR_EACH(call, COND, frustum, R3D_RENDER_LIST_OPAQUE_INST, R3D_RENDER_LIST_OPAQUE)
        {
            if (r3d_render_should_cast_shadow(call))
            {
                if (job->type == R3D_LIGHT_OMNI)
                {
                    raster_depth_cube(call, &job->viewProj, job);
                }
                else
                {
                    raster_depth(call, &job->viewProj, job);
                }
            }
        }
    }

    #undef COND
}

void pass_scene_probes(void)
{
    #define RASTER_PROBE(opaque)                                    \
    do {                                                            \
        if (!call->mesh.material.unlit)                             \
        {                                                           \
            upload_light_array_block_for_mesh(call, job->shadows);  \
            raster_probe_forward(call, job, iFace, (opaque));       \
        }                                                           \
        else                                                        \
        {                                                           \
            raster_probe_unlit(call, job, iFace, (opaque));         \
        }                                                           \
    } while(0)

    const R3D_EnvBackground* bg = &R3D.environment.background;
    const R3D_EnvFog* fog = &R3D.environment.fog;

    R3D_ENV_FOR_EACH_PROBE_JOB(job)
    {
        for (int iFace = 0; iFace < 6; iFace++)
        {
            // Generates the list of visible groups for the current face of the capture
            const R3D_Frustum* frustum = &job->frustum[iFace];
            r3d_render_cull_groups(frustum);

            // Render scene
            r3d_driver_enable(GL_STENCIL_TEST);
            r3d_driver_enable(GL_DEPTH_TEST);
            r3d_driver_enable(GL_BLEND);

            r3d_driver_set_depth_mask(GL_TRUE);

            r3d_env_probe_capture_bind_fbo(job->probeType, iFace);
            glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

            R3D_RENDER_FOR_EACH(call, true, frustum, R3D_RENDER_LIST_OPAQUE_INST, R3D_RENDER_LIST_OPAQUE)
            {
                RASTER_PROBE(true);
            }

            R3D_RENDER_FOR_EACH(call, true, frustum, R3D_RENDER_LIST_BLEND_INST, R3D_RENDER_LIST_BLEND)
            {
                RASTER_PROBE(false);
            }

            r3d_driver_set_depth_offset(0.0f, 0.0f);
            r3d_driver_set_depth_range(0.0f, 1.0f);

            // Render background
            r3d_driver_disable(GL_STENCIL_TEST);
            r3d_driver_disable(GL_CULL_FACE);
            r3d_driver_disable(GL_BLEND);

            r3d_driver_set_depth_func(GL_LEQUAL);
            r3d_driver_set_depth_mask(GL_FALSE);

            if (bg->sky.texture != 0)
            {
                R3D_SHADER_USE(scene.skybox);
                float lod = (float)r3d_get_mip_levels_1d(bg->sky.size);
                R3D_SHADER_BIND_SAMPLER(scene.skybox, uSkyMap, bg->sky.texture);
                R3D_SHADER_SET_FLOAT(scene.skybox, uEnergy, bg->energy);
                R3D_SHADER_SET_FLOAT(scene.skybox, uLod, bg->skyBlur * lod);
                R3D_SHADER_SET_VEC4(scene.skybox, uRotation, bg->rotation);
                R3D_SHADER_SET_MAT4(scene.skybox, uMatInvView, job->invView[iFace]);
                R3D_SHADER_SET_MAT4(scene.skybox, uMatInvProj, job->invProj);
            }
            else
            {
                Vector3 bgColor = r3d_color_srgb_to_linear_vec3(bg->color);
                bgColor = Vector3Scale(bgColor, bg->energy);
                if (fog->mode != R3D_FOG_DISABLED)
                {
                    Vector3 fogColor = r3d_color_srgb_to_linear_vec3(fog->color);
                    bgColor = Vector3Lerp(bgColor, fogColor, fog->skyAffect);
                }
                R3D_SHADER_USE(scene.background);
                R3D_SHADER_SET_VEC4(scene.background, uColor, (Vector4) {bgColor.x, bgColor.y, bgColor.z, 1.0f});
            }

            R3D_RENDER_SCREEN();
        }

        // Generate irradiance/prefilter map

        switch (job->probeType)
        {
        case R3D_PROBE_ILLUMINATION:
            {
                GLuint captureTex = r3d_env_probe_capture_get(job->probeType);
                r3d_pass_prepare_irradiance(job->layer, captureTex);
            }
            break;

        case R3D_PROBE_REFLECTION:
            {
                r3d_env_probe_capture_gen_mipmaps(job->probeType);
                GLuint captureTex = r3d_env_probe_capture_get(job->probeType);
                int captureSize   = r3d_env_probe_capture_size(job->probeType);
                r3d_pass_prepare_prefilter(job->layer, captureTex, captureSize);
            }
            break;

        default:
            R3D_ASSERT(false);
            break;
        }

        r3d_target_invalidate_cache(); //< The IBL gen functions bind framebuffers; resetting them prevents any problems
    }

    #undef RASTER_PROBE
}

void pass_scene_geometry(void)
{
    r3d_driver_enable(GL_STENCIL_TEST);
    r3d_driver_enable(GL_DEPTH_TEST);
    r3d_driver_enable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_set_depth_mask(GL_TRUE);
    r3d_driver_set_stencil_mask(0xFF);

    R3D_TARGET_BIND_LOAD(0, true, R3D_TARGET_GBUFFER);

    #define COND (IS_MESH_VISIBLE_CAMERA(call->mesh.instance) && (!call->mesh.material.unlit))
    R3D_RENDER_FOR_EACH(call, COND, &R3D.viewState.frustum, R3D_RENDER_LIST_OPAQUE_INST, R3D_RENDER_LIST_OPAQUE)
    {
        raster_geometry(call);
    }
    #undef COND

    r3d_driver_set_depth_offset(0.0f, 0.0f);
    r3d_driver_set_depth_range(0.0f, 1.0f);
}

void pass_scene_decals(void)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_DEPTH_TEST);
    r3d_driver_enable(GL_CULL_FACE);
    r3d_driver_enable(GL_BLEND);

    r3d_driver_set_cull_face(GL_FRONT); // Only render back faces to avoid clipping issues

    R3D_TARGET_BIND_LOAD(0, true, R3D_TARGET_DECAL);

    // FIXME: The decal shader uses the alpha channel of the ORM attachment as a blend factor,
    //        but this channel now stores the material specular (F0) written during the geometry
    //        pass. We mask alpha writes to preserve the underlying specular, at the cost of
    //        making orm.specular ineffective for decals.
    glColorMaski(2, GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);

    R3D_RENDER_FOR_EACH(call, true, &R3D.viewState.frustum, R3D_RENDER_LIST_DECAL_INST, R3D_RENDER_LIST_DECAL)
    {
        raster_decal(call);
    }

    glColorMaski(2, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void pass_prepare_pyramid(void)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0x00);
    r3d_driver_set_depth_mask(GL_TRUE);
    r3d_driver_set_depth_func(GL_ALWAYS);

    R3D_SHADER_USE(prepare.pyramid);

    int maxLevel = r3d_target_get_region_max_level(R3D_TARGET_DEPTH);

    for (int iDst = 1; iDst <= maxLevel; iDst++)
    {
        R3D_TARGET_BIND_CLEAR(iDst, true, R3D_TARGET_DEPTH, R3D_TARGET_SELECTOR);
        R3D_SHADER_BIND_SAMPLER(prepare.pyramid, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, iDst - 1));
        R3D_RENDER_SCREEN();
    }
}

void pass_prepare_downsample(r3d_target_t target, int level)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0x00);
    r3d_driver_set_depth_mask(GL_FALSE);
    r3d_driver_set_depth_func(GL_GREATER);

    R3D_TARGET_BIND_CLEAR(level, true, target);

    R3D_SHADER_USE(prepare.downsample);
    R3D_SHADER_BIND_SAMPLER(prepare.downsample, uSelectorTex, r3d_target_get_level(R3D_TARGET_SELECTOR, level));
    R3D_SHADER_BIND_SAMPLER(prepare.downsample, uSourceTex, r3d_target_get_level(target, level - 1));
    R3D_RENDER_SCREEN();
}

r3d_target_t pass_prepare_ssao(void)
{
    /* --- Setup OpenGL pipeline --- */

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0x00);
    r3d_driver_set_depth_mask(GL_FALSE);
    r3d_driver_set_depth_func(GL_GREATER);

    /* --- Calculate SSAO --- */

    R3D_TARGET_BIND_CLEAR(1, true, R3D_TARGET_SSAO_0);
    R3D_SHADER_USE(prepare.ssao);

    R3D_SHADER_BIND_SAMPLER(prepare.ssao, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssao, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));

    R3D_RENDER_SCREEN();

    /* --- Denoise SSAO --- */

    R3D_TARGET_BIND_CLEAR(1, true, R3D_TARGET_SSAO_1);
    R3D_SHADER_USE(prepare.denoiserSparse);

    R3D_SHADER_BIND_SAMPLER(prepare.denoiserSparse, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.denoiserSparse, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.denoiserSparse, uSourceTex, r3d_target_get(R3D_TARGET_SSAO_0));

    const float radius = 4.0f;

    R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uNormalSharpness, 20.0f);
    R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uDepthSharpness, 100.0f);
    R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uInvBlurRadius2, 1.0f / (radius * radius));
    R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uBlurRadius, radius);

    R3D_RENDER_SCREEN();

    return R3D_TARGET_SSAO_1;
}

r3d_target_t pass_prepare_ssil(void)
{
    /* --- Setup OpenGL pipeline --- */

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0x00);
    r3d_driver_set_depth_mask(GL_FALSE);
    r3d_driver_set_depth_func(GL_GREATER);

    /* --- Calculate SSIL --- */

    R3D_TARGET_BIND_CLEAR(1, true, R3D_TARGET_SSIL_0);
    R3D_SHADER_USE(prepare.ssil);

    R3D_SHADER_BIND_SAMPLER(prepare.ssil, uRadianceTex, r3d_target_get_level(R3D_TARGET_RADIANCE, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssil, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssil, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));

    R3D_RENDER_SCREEN();

    /* --- Denoise SSIL --- */

    r3d_target_t src = R3D_TARGET_SSIL_0;
    r3d_target_t dst = R3D_TARGET_SSIL_1;

    R3D_SHADER_USE(prepare.denoiserSparse);

    R3D_SHADER_BIND_SAMPLER(prepare.denoiserSparse, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.denoiserSparse, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));

    R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uNormalSharpness, 20.0f);
    R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uDepthSharpness, 100.0f);

    float radius = 16.0f;
    for (int i = 0; i < 3; i++, radius *= 0.5f)
    {
        R3D_TARGET_BIND_CLEAR(1, true, dst);
        R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uBlurRadius, radius);
        R3D_SHADER_SET_FLOAT(prepare.denoiserSparse, uInvBlurRadius2, 1.0f / (radius * radius));
        R3D_SHADER_BIND_SAMPLER(prepare.denoiserSparse, uSourceTex, r3d_target_get(src));
        R3D_RENDER_SCREEN();

        R3D_SWAP(r3d_target_t, src, dst);
    }

    return src;
}

r3d_target_t pass_prepare_ssgi(void)
{
    /* --- Setup OpenGL pipeline --- */

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0x00);
    r3d_driver_set_depth_mask(GL_FALSE);
    r3d_driver_set_depth_func(GL_GREATER);

    /* --- Calculate SSGI (RAW) --- */

    R3D_TARGET_BIND_CLEAR(1, true, R3D_TARGET_SSGI_0);
    R3D_SHADER_USE(prepare.ssgi);

    R3D_SHADER_BIND_SAMPLER(prepare.ssgi, uRadianceTex, r3d_target_get_level(R3D_TARGET_RADIANCE, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssgi, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssgi, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));

    R3D_RENDER_SCREEN();

    /*
        A-trous step schedule (largest -> smallest).

        We use a fixed pyramid: {16, 8, 4, 2, 1}.
        When fewer iterations are requested we simply truncate the list.

        The largest steps are what stabilize the filter in motion.
        The small ones mostly refine the result and hide the pattern left
        by the large kernels.

        If we derived the pyramid from the iteration count (e.g. 16,8,4,2,1
        for 5 steps), the max radius would shrink and the result becomes
        noticeably less stable when the camera moves.

        Keeping the same large radii and only dropping the final refinement
        passes preserves the spatial stability of the 5-step filter while
        allowing cheaper configurations.

        Examples:
            5 steps : 16  8  4  2  1
            4 steps : 16  8  4  2
            3 steps : 16  8  4
    */

    r3d_target_t src = R3D_TARGET_SSGI_0;
    r3d_target_t dst = R3D_TARGET_SSGI_1;

    int steps = R3D.environment.ssgi.denoiseSteps;

    if (steps > 0)
    {
        R3D_SHADER_USE(prepare.denoiserAtrous);

        R3D_SHADER_BIND_SAMPLER(prepare.denoiserAtrous, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 1));
        R3D_SHADER_BIND_SAMPLER(prepare.denoiserAtrous, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));

        R3D_SHADER_SET_FLOAT(prepare.denoiserAtrous, uNormalSharpness, 20.0f);
        R3D_SHADER_SET_FLOAT(prepare.denoiserAtrous, uDepthSharpness, 100.0f);

        int stepWidth[] = {16, 8, 4, 2, 1};
        steps = R3D_MIN(steps, (int)R3D_ARRAY_SIZE(stepWidth));

        for (int i = 0; i < steps; i++)
        {
            float invStepWidth2 = 1.0f / (stepWidth[i]*stepWidth[i]);

            R3D_TARGET_BIND_CLEAR(1, true, dst);
            R3D_SHADER_BIND_SAMPLER(prepare.denoiserAtrous, uSourceTex, r3d_target_get(src));
            R3D_SHADER_SET_FLOAT(prepare.denoiserAtrous, uInvStepWidth2, invStepWidth2);
            R3D_SHADER_SET_INT(prepare.denoiserAtrous, uStepWidth, stepWidth[i]);
            R3D_RENDER_SCREEN();

            R3D_SWAP(r3d_target_t, src, dst);
        }
    }

    return src;
}

r3d_target_t pass_prepare_ssr(void)
{
    /* --- Downsample needed buffers --- */

    pass_prepare_downsample(R3D_TARGET_RADIANCE, 1);
    pass_prepare_downsample(R3D_TARGET_SPECULAR, 1);

    /* --- Setup OpenGL pipeline --- */

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0x00);
    r3d_driver_set_depth_mask(GL_FALSE);
    r3d_driver_set_depth_func(GL_GREATER);

    int minLevel = r3d_target_get_min_level(R3D_TARGET_SSR);
    int maxLevel = r3d_target_get_region_max_level(R3D_TARGET_SSR);

    /* --- Calculate SSR --- */

    R3D_TARGET_BIND_CLEAR(minLevel, true, R3D_TARGET_SSR);
    R3D_SHADER_USE(prepare.ssr);

    R3D_SHADER_BIND_SAMPLER(prepare.ssr, uRadianceTex, r3d_target_get_level(R3D_TARGET_RADIANCE, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssr, uSpecularTex, r3d_target_get_level(R3D_TARGET_SPECULAR, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssr, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 1));
    R3D_SHADER_BIND_SAMPLER(prepare.ssr, uDepthTex, r3d_target_get_levels(R3D_TARGET_DEPTH, minLevel, maxLevel));

    R3D_RENDER_SCREEN();

    /* --- Downsample --- */

    R3D_SHADER_USE(prepare.blurDown);
    R3D_SHADER_BIND_SAMPLER(prepare.blurDown, uSourceTex, r3d_target_get(R3D_TARGET_SSR));

    for (int iDst = minLevel + 1; iDst <= maxLevel; iDst++)
    {
        r3d_target_set_read_level(R3D_TARGET_SSR, iDst - 1);
        r3d_target_set_write_level(iDst);
        r3d_target_set_viewport(iDst);

        // Clear sky texels to prevent stale data from previous frames
        glClearBufferfv(GL_COLOR, 0, (float[4]) {0});

        R3D_RENDER_SCREEN();
    }

    /* --- Upsample --- */

    R3D_SHADER_USE(prepare.blurUp);
    R3D_SHADER_BIND_SAMPLER(prepare.blurUp, uSourceTex, r3d_target_get(R3D_TARGET_SSR));

    for (int iDst = minLevel + 1; iDst < maxLevel; iDst++)
    {
        r3d_target_set_read_level(R3D_TARGET_SSR, iDst + 1);
        r3d_target_set_write_level(iDst);
        r3d_target_set_viewport(iDst);

        R3D_RENDER_SCREEN();
    }

    r3d_target_set_read_levels(R3D_TARGET_SSR, minLevel, maxLevel);

    return R3D_TARGET_SSR;
}

void pass_deferred_lights(void)
{
    /* --- Setup OpenGL pipeline --- */

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);

    r3d_driver_enable(GL_SCISSOR_TEST);
    r3d_driver_enable(GL_DEPTH_TEST);
    r3d_driver_enable(GL_BLEND);

    r3d_driver_set_blend_func(GL_FUNC_ADD, GL_ONE, GL_ONE);
    r3d_driver_set_depth_func(GL_GREATER);
    r3d_driver_set_depth_mask(GL_FALSE);

    /* --- Bind FBO and shader then setup constant stuff --- */

    R3D_TARGET_BIND_LOAD(0, true, R3D_TARGET_RADIANCE, R3D_TARGET_SPECULAR);
    R3D_SHADER_USE(deferred.lighting);

    R3D_SHADER_BIND_SAMPLER(deferred.lighting, uAlbedoTex, r3d_target_get_level(R3D_TARGET_ALBEDO, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.lighting, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.lighting, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.lighting, uOrmTex, r3d_target_get_level(R3D_TARGET_ORM, 0));

    /* --- Calculate lighting contributions --- */

    R3D_LIGHT_FOR_EACH_VISIBLE(light)
    {
        // Set scissors rect
        r3d_rect_t dst = r3d_light_screen_rect(light, R3D_TARGET_RENDER_W, R3D_TARGET_RENDER_H);
        r3d_driver_set_scissor(dst.x, dst.y, dst.w, dst.h);

        // Send light data to the GPU
        r3d_shader_block_light_t data = {
            .viewProj        = MatrixTranspose(light->viewProj),
            .color           = light->color,
            .position        = light->position,
            .direction       = light->direction,
            .energy          = light->energy,
            .specular        = light->specular,
            .range           = light->range,
            .falloff         = light->falloff,
            .innerCutOff     = light->innerCutOff,
            .outerCutOff     = light->outerCutOff,
            .fogEnergy       = light->fogEnergy,
            .shadowSoftness  = light->shadowSoftness,
            .shadowOpacity   = light->shadowOpacity,
            .shadowDepthBias = light->shadowDepthBias,
            .shadowSlopeBias = light->shadowSlopeBias,
            .shadowFar       = light->shadowFar,
            .shadowLayer     = light->shadowLayer,
            .type            = light->type,
        };
        r3d_shader_set_uniform_block(R3D_SHADER_BLOCK_LIGHT, &data, true);

        // Accumulate this light!
        R3D_RENDER_SCREEN();
    }

    /* --- Reset undesired states --- */

    r3d_driver_set_scissor(0, 0, R3D_TARGET_RENDER_W, R3D_TARGET_RENDER_H);
    r3d_driver_disable(GL_SCISSOR_TEST);
}

void pass_deferred_ambient(r3d_target_t ssaoSource, r3d_target_t ssilSource, r3d_target_t ssgiSource)
{
    /* --- Setup OpenGL pipeline --- */

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);

    r3d_driver_enable(GL_DEPTH_TEST);
    r3d_driver_enable(GL_BLEND);

    // Set additive blending to accumulate light contributions
    r3d_driver_set_blend_func(GL_FUNC_ADD, GL_ONE, GL_ONE);
    r3d_driver_set_depth_func(GL_GREATER);
    r3d_driver_set_depth_mask(GL_FALSE);

    /* --- Calculation and composition of ambient/indirect lighting --- */

    R3D_TARGET_BIND_LOAD(0, true, R3D_TARGET_RADIANCE, R3D_TARGET_SPECULAR);
    R3D_SHADER_USE(deferred.ambient);

    R3D_SHADER_BIND_SAMPLER(deferred.ambient, uAlbedoTex, r3d_target_get_level(R3D_TARGET_ALBEDO, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.ambient, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.ambient, uDepthTex, r3d_target_get_levels(R3D_TARGET_DEPTH, 0, 1));
    R3D_SHADER_BIND_SAMPLER(deferred.ambient, uSsaoTex, r3d_target_get_or_null(ssaoSource));
    R3D_SHADER_BIND_SAMPLER(deferred.ambient, uSsilTex, r3d_target_get_or_null(ssilSource));
    R3D_SHADER_BIND_SAMPLER(deferred.ambient, uSsgiTex, r3d_target_get_or_null(ssgiSource));
    R3D_SHADER_BIND_SAMPLER(deferred.ambient, uOrmTex, r3d_target_get_level(R3D_TARGET_ORM, 0));

    R3D_RENDER_SCREEN();
}

void pass_deferred_compose(r3d_target_t sceneTarget, r3d_target_t ssrSource)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0x00);
    r3d_driver_set_depth_mask(GL_FALSE);
    r3d_driver_set_depth_func(GL_GREATER);

    R3D_TARGET_BIND_LOAD(0, true, sceneTarget);
    R3D_SHADER_USE(deferred.compose);

    R3D_SHADER_BIND_SAMPLER(deferred.compose, uAlbedoTex, r3d_target_get_level(R3D_TARGET_ALBEDO, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.compose, uRadianceTex, r3d_target_get_level(R3D_TARGET_RADIANCE, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.compose, uSpecularTex, r3d_target_get_level(R3D_TARGET_SPECULAR, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.compose, uOrmTex, r3d_target_get_level(R3D_TARGET_ORM, 0));
    R3D_SHADER_BIND_SAMPLER(deferred.compose, uSsrTex, R3D_TEXTURE_SELECT(r3d_target_get_or_null(ssrSource), BLANK));

    int ssrNumLevels = r3d_target_get_region_max_level(R3D_TARGET_SSR) - r3d_target_get_min_level(R3D_TARGET_SSR) + 1;
    R3D_SHADER_SET_FLOAT(deferred.compose, uSsrNumLevels, (float)ssrNumLevels);

    R3D_RENDER_SCREEN();
}

void pass_deferred_fog(r3d_target_t sceneTarget)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_DEPTH_TEST);
    r3d_driver_disable(GL_CULL_FACE);

    r3d_driver_enable(GL_BLEND);
    r3d_driver_set_blend_func_separate(GL_FUNC_ADD, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    R3D_TARGET_BIND_LOAD(0, false, sceneTarget);
    R3D_SHADER_USE(deferred.fog);

    R3D_SHADER_BIND_SAMPLER(deferred.fog, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 0));
    R3D_RENDER_SCREEN();
}

void pass_deferred_volumetric_fog(r3d_target_t sceneTarget)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_DEPTH_TEST);
    r3d_driver_disable(GL_CULL_FACE);

    /* --- Apply transmittance --- */

    r3d_driver_enable(GL_BLEND);
    r3d_driver_set_blend_func_separate(GL_FUNC_ADD, GL_ONE, GL_SRC_ALPHA, GL_ZERO, GL_ONE);

    R3D_TARGET_BIND_LOAD(0, false, sceneTarget);

    R3D_SHADER_USE(deferred.vfogTransmittance);
    R3D_SHADER_BIND_SAMPLER(deferred.vfogTransmittance, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 0));

    R3D_RENDER_SCREEN();

    /* --- Accumulate radiance in half resolution --- */

    R3D_TARGET_BIND_CLEAR(1, false, R3D_TARGET_VFOG_RAD);

    r3d_driver_enable(GL_SCISSOR_TEST);
    r3d_driver_enable(GL_BLEND);

    r3d_driver_set_blend_func(GL_FUNC_ADD, GL_ONE, GL_ONE);

    R3D_SHADER_USE(deferred.vfogRadiance);
    R3D_SHADER_BIND_SAMPLER(deferred.vfogRadiance, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));

    R3D_LIGHT_FOR_EACH_VISIBLE(light)
    {
        if (light->fogEnergy == 0.0f) continue;

        int halfW = 0, halfH = 0;
        r3d_target_get_resolution(&halfW, &halfH, 1);
        r3d_rect_t dst = r3d_light_screen_rect(light, halfW, halfH);
        r3d_driver_set_scissor(dst.x, dst.y, dst.w, dst.h);

        r3d_shader_block_light_t data = {
            .viewProj        = MatrixTranspose(light->viewProj),
            .color           = light->color,
            .position        = light->position,
            .direction       = light->direction,
            .energy          = light->energy,
            .specular        = light->specular,
            .range           = light->range,
            .falloff         = light->falloff,
            .innerCutOff     = light->innerCutOff,
            .outerCutOff     = light->outerCutOff,
            .fogEnergy       = light->fogEnergy,
            .shadowSoftness  = light->shadowSoftness,
            .shadowOpacity   = light->shadowOpacity,
            .shadowDepthBias = light->shadowDepthBias,
            .shadowSlopeBias = light->shadowSlopeBias,
            .shadowFar       = light->shadowFar,
            .shadowLayer     = light->shadowLayer,
            .type            = light->type,
        };
        r3d_shader_set_uniform_block(R3D_SHADER_BLOCK_LIGHT, &data, true);

        R3D_RENDER_SCREEN();
    }

    r3d_driver_set_scissor(0, 0, R3D_TARGET_RENDER_W, R3D_TARGET_RENDER_H);
    r3d_driver_disable(GL_SCISSOR_TEST);

    /* --- Compose radiance to the scene --- */

    R3D_TARGET_BIND_LOAD(0, false, sceneTarget);
    R3D_SHADER_USE(deferred.vfogCompose);

    r3d_driver_enable(GL_BLEND);
    r3d_driver_set_blend_func_separate(GL_FUNC_ADD, GL_ONE, GL_ONE, GL_ZERO, GL_ONE);

    R3D_SHADER_BIND_SAMPLER(deferred.vfogCompose, uRadianceTex, r3d_target_get_level(R3D_TARGET_VFOG_RAD, 1));
    R3D_SHADER_BIND_SAMPLER(deferred.vfogCompose, uDepthTex, r3d_target_get_levels(R3D_TARGET_DEPTH, 0, 1));

    R3D_RENDER_SCREEN();
}

void pass_scene_forward(r3d_target_t sceneTarget)
{
    R3D_TARGET_BIND_LOAD(0, true, sceneTarget);

    r3d_driver_enable(GL_STENCIL_TEST);
    r3d_driver_enable(GL_DEPTH_TEST);

    /* --- Render all unlit opaque --- */

    r3d_driver_disable(GL_BLEND);
    r3d_driver_set_depth_mask(GL_TRUE);

    #define COND (IS_MESH_VISIBLE_CAMERA(call->mesh.instance) && (call->mesh.material.unlit))
    R3D_RENDER_FOR_EACH(call, COND, &R3D.viewState.frustum, R3D_RENDER_LIST_OPAQUE_INST, R3D_RENDER_LIST_OPAQUE)
    {
        raster_unlit(call, true);
    }
    #undef COND

    /* --- Render all lit/unlit blended --- */

    r3d_driver_enable(GL_BLEND);
    r3d_driver_set_depth_mask(GL_FALSE);

    R3D_RENDER_FOR_EACH(call, IS_MESH_VISIBLE_CAMERA(call->mesh.instance), &R3D.viewState.frustum, R3D_RENDER_LIST_BLEND_INST, R3D_RENDER_LIST_BLEND)
    {
        if (!call->mesh.material.unlit)
        {
            upload_light_array_block_for_mesh(call, true);
            raster_forward(call);
        }
        else
        {
            raster_unlit(call, false);
        }
    }

    /* --- Reset undesired states --- */

    r3d_driver_set_depth_offset(0.0f, 0.0f);
    r3d_driver_set_depth_range(0.0f, 1.0f);
}

void pass_scene_background(r3d_target_t sceneTarget)
{
    R3D_TARGET_BIND_LOAD(0, true, sceneTarget);

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_enable(GL_DEPTH_TEST);
    r3d_driver_set_depth_func(GL_LEQUAL);
    r3d_driver_set_depth_mask(GL_FALSE);

    const R3D_EnvBackground* bg = &R3D.environment.background;

    if (bg->sky.texture != 0)
    {
        R3D_SHADER_USE(scene.skybox);
        float lod = (float)r3d_get_mip_levels_1d(bg->sky.size);
        R3D_SHADER_BIND_SAMPLER(scene.skybox, uSkyMap, bg->sky.texture);
        R3D_SHADER_SET_FLOAT(scene.skybox, uEnergy, bg->energy);
        R3D_SHADER_SET_FLOAT(scene.skybox, uLod, bg->skyBlur * lod);
        R3D_SHADER_SET_VEC4(scene.skybox, uRotation, bg->rotation);
        R3D_SHADER_SET_MAT4(scene.skybox, uMatInvView, R3D.viewState.invView);
        R3D_SHADER_SET_MAT4(scene.skybox, uMatInvProj, R3D.viewState.invProj);
    }
    else
    {
        Vector4 bgColor = r3d_color_srgb_to_linear_vec4(bg->color);
        float bgPremult = bg->energy * bgColor.w;

        R3D_SHADER_USE(scene.background);
        R3D_SHADER_SET_VEC4(scene.background, uColor, (Vector4) {
            bgColor.x * bgPremult,
            bgColor.y * bgPremult,
            bgColor.z * bgPremult,
            bgColor.w
        });
    }

    R3D_RENDER_SCREEN();
}

r3d_target_t pass_post_setup(r3d_target_t sceneTarget)
{
    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_DEPTH_TEST);
    r3d_driver_disable(GL_CULL_FACE);
    r3d_driver_disable(GL_BLEND);

    return r3d_target_swap_scene(sceneTarget);
}

r3d_target_t pass_post_dof(r3d_target_t sceneTarget)	
{
    /* --- Calculate CoC --- */

    R3D_TARGET_BIND_CLEAR(0, false, R3D_TARGET_DOF_COC);
    R3D_SHADER_USE(prepare.dofCoc);

    R3D_SHADER_BIND_SAMPLER(prepare.dofCoc, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 0));
    R3D_RENDER_SCREEN();

    /* --- Downsample CoC to half resolution --- */

    R3D_TARGET_BIND_CLEAR(1, false, R3D_TARGET_DOF_0);

    R3D_SHADER_USE(prepare.dofDown);
    R3D_SHADER_BIND_SAMPLER(prepare.dofDown, uSceneTex, r3d_target_get(r3d_target_swap_scene(sceneTarget)));
    R3D_SHADER_BIND_SAMPLER(prepare.dofDown, uCoCTex, r3d_target_get(R3D_TARGET_DOF_COC));

    R3D_RENDER_SCREEN();

    /* --- Calculate DoF in half resolution --- */

    R3D_TARGET_BIND_CLEAR(1, false, R3D_TARGET_DOF_1);

    R3D_SHADER_USE(prepare.dofBlur);
    R3D_SHADER_BIND_SAMPLER(prepare.dofBlur, uSceneTex, r3d_target_get(R3D_TARGET_DOF_0));
    R3D_SHADER_BIND_SAMPLER(prepare.dofBlur, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 1));

    R3D_RENDER_SCREEN();

    /* --- Compose DoF with the scene ---  */

    R3D_TARGET_BIND_AND_SWAP_SCENE(sceneTarget);
    R3D_SHADER_USE(post.dof);

    R3D_SHADER_BIND_SAMPLER(post.dof, uSceneTex, r3d_target_get(sceneTarget));
    R3D_SHADER_BIND_SAMPLER(post.dof, uBlurTex, r3d_target_get(R3D_TARGET_DOF_1));

    R3D_RENDER_SCREEN();

    return sceneTarget;
}

r3d_target_t pass_post_bloom(r3d_target_t sceneTarget)
{
    r3d_target_t sceneSource = r3d_target_swap_scene(sceneTarget);
    GLuint sceneSourceID = r3d_target_get(sceneSource);

    /* --- Compute mip count to sample --- */

    int minLevel = r3d_target_get_min_level(R3D_TARGET_BLOOM);
    int maxLevel = r3d_target_get_region_max_level(R3D_TARGET_BLOOM);

    maxLevel = (int)(Lerp((float)(minLevel + 1), (float)(maxLevel), R3D.environment.bloom.levels) + 0.5f);

    /* --- Karis average for the first downsampling to half res --- */

    R3D_TARGET_BIND_CLEAR(minLevel, false, R3D_TARGET_BLOOM);

    R3D_SHADER_USE(prepare.bloomDown);
    R3D_SHADER_BIND_SAMPLER(prepare.bloomDown, uTexture, sceneSourceID);
    R3D_SHADER_SET_VEC2(prepare.bloomDown, uTexelSize, r3d_target_get_texel_size(0));
    R3D_SHADER_SET_INT(prepare.bloomDown, uFirstPass, true);

    R3D_RENDER_SCREEN();

    /* --- Bloom Downsampling --- */

    R3D_SHADER_BIND_SAMPLER(prepare.bloomDown, uTexture, r3d_target_get(R3D_TARGET_BLOOM));
    R3D_SHADER_SET_INT(prepare.bloomDown, uFirstPass, false);

    for (int dstLevel = minLevel + 1; dstLevel <= maxLevel; dstLevel++)
    {
        r3d_target_set_read_level(R3D_TARGET_BLOOM, dstLevel - 1);
        r3d_target_set_write_level(dstLevel);
        r3d_target_set_viewport(dstLevel);

        R3D_SHADER_SET_VEC2(prepare.bloomDown, uTexelSize, r3d_target_get_texel_size(dstLevel - 1));
        R3D_RENDER_SCREEN();
    }

    /* --- Bloom Upsampling --- */

    r3d_driver_enable(GL_BLEND);
    r3d_driver_set_blend_func(GL_FUNC_ADD, GL_ONE, GL_ONE);

    R3D_SHADER_USE(prepare.bloomUp);
    R3D_SHADER_BIND_SAMPLER(prepare.bloomUp, uTexture, r3d_target_get(R3D_TARGET_BLOOM));

    for (int dstLevel = maxLevel - 1; dstLevel >= minLevel; dstLevel--)
    {
        r3d_target_set_read_level(R3D_TARGET_BLOOM, dstLevel + 1);
        r3d_target_set_write_level(dstLevel);
        r3d_target_set_viewport(dstLevel);

        Vector2 filterRadius = r3d_target_get_texel_size(dstLevel + 1);
        filterRadius = Vector2Scale(filterRadius, R3D.environment.bloom.filterRadius);
        R3D_SHADER_SET_VEC2(prepare.bloomUp, uFilterRadius, filterRadius);

        R3D_RENDER_SCREEN();
    }

    r3d_driver_disable(GL_BLEND);

    /* --- Apply bloom to the scene --- */

    R3D_TARGET_BIND_AND_SWAP_SCENE(sceneTarget);

    R3D_SHADER_USE(post.bloom);
    R3D_SHADER_BIND_SAMPLER(post.bloom, uSceneTex, sceneSourceID);
    R3D_SHADER_BIND_SAMPLER(post.bloom, uBloomTex, r3d_target_get_level(R3D_TARGET_BLOOM, minLevel));

    R3D_RENDER_SCREEN();

    return sceneTarget;
}

r3d_target_t pass_post_auto_exposure(r3d_target_t sceneTarget)
{
    r3d_target_t sceneSource = r3d_target_swap_scene(sceneTarget);
    GLuint sceneSourceID = r3d_target_get(sceneSource);

    /* --- Build log-luminance pyramid --- */

    R3D_TARGET_BIND_CLEAR(1, false, R3D_TARGET_LUMINANCE);
    r3d_target_set_viewport_full(1); // the scene region is stretched over the whole texture for glGenerateMipmap

    R3D_SHADER_USE(prepare.luminance);
    R3D_SHADER_BIND_SAMPLER(prepare.luminance, uSourceTex, sceneSourceID);
    R3D_RENDER_SCREEN();

    r3d_target_gen_mipmap(R3D_TARGET_LUMINANCE);

    /* --- Update auto-exposure history on GPU --- */

    const R3D_EnvAutoExposure *autoExposure = &R3D.environment.autoExposure;

    float minLogLum = R3D_LOG018 + autoExposure->minEV * R3D_LOG2;
    float maxLogLum = R3D_LOG018 + autoExposure->maxEV * R3D_LOG2;

    float timeToBright = fmaxf(autoExposure->adaptationToBright, 1e-3f);
    float timeToDark   = fmaxf(autoExposure->adaptationToDark,   1e-3f);

    float speedUp   = 1.0f / timeToBright;
    float speedDown = 1.0f / timeToDark;

    float exposureCompLog = autoExposure->exposureCompensation * R3D_LOG2;

    R3D_Viewport* viewport = R3D.viewport;

    r3d_target_t EXPOSURE_DST = viewport->exposureSwap ? R3D_TARGET_EXPOSURE_1 : R3D_TARGET_EXPOSURE_0;
    r3d_target_t EXPOSURE_SRC = viewport->exposureSwap ? R3D_TARGET_EXPOSURE_0 : R3D_TARGET_EXPOSURE_1;

    if (!r3d_target_exists(EXPOSURE_SRC))
    {
        R3D_TARGET_BIND_CLEAR(r3d_target_get_max_level(EXPOSURE_SRC), false, EXPOSURE_SRC);
    }

    // Elapsed time since the last rendering of this viewport, not of the frame
    float deltaTime = (viewport->lastRenderTime > 0.0) ? (float)(GetTime() - viewport->lastRenderTime) : 0.0f;

    R3D_TARGET_BIND_CLEAR(r3d_target_get_max_level(EXPOSURE_DST), false, EXPOSURE_DST);
    R3D_SHADER_USE(prepare.exposureAdapt);

    R3D_SHADER_BIND_SAMPLER(prepare.exposureAdapt, uMeasuredLogLumTex, r3d_target_get_level(R3D_TARGET_LUMINANCE, r3d_target_get_max_level(R3D_TARGET_LUMINANCE)));
    R3D_SHADER_BIND_SAMPLER(prepare.exposureAdapt, uPrevAutoExposureTex, r3d_target_get(EXPOSURE_SRC));

    R3D_SHADER_SET_FLOAT(prepare.exposureAdapt, uDeltaTime, deltaTime);
    R3D_SHADER_SET_FLOAT(prepare.exposureAdapt, uMinLogLum, minLogLum);
    R3D_SHADER_SET_FLOAT(prepare.exposureAdapt, uMaxLogLum, maxLogLum);
    R3D_SHADER_SET_FLOAT(prepare.exposureAdapt, uSpeedUp, speedUp);
    R3D_SHADER_SET_FLOAT(prepare.exposureAdapt, uSpeedDown, speedDown);
    R3D_SHADER_SET_FLOAT(prepare.exposureAdapt, uExposureCompLog, exposureCompLog);

    R3D_RENDER_SCREEN();

    R3D_SWAP(r3d_target_t, EXPOSURE_DST, EXPOSURE_SRC);
    viewport->exposureSwap = !viewport->exposureSwap;

    /* --- Apply exposure --- */

    R3D_TARGET_BIND_AND_SWAP_SCENE(sceneTarget);

    R3D_SHADER_USE(post.autoExposure);
    R3D_SHADER_BIND_SAMPLER(post.autoExposure, uSceneTex, sceneSourceID);
    R3D_SHADER_BIND_SAMPLER(post.autoExposure, uExposureTex, r3d_target_get(EXPOSURE_SRC));
    R3D_RENDER_SCREEN();

    return sceneTarget;
}

r3d_target_t pass_post_screen(R3D_ScreenShaderStage stage, r3d_target_t sceneTarget)
{
    for (int i = 0; i < (int)R3D_ARRAY_SIZE(R3D.screenShaders[stage]); i++)
    {
        R3D_ScreenShader* shader = R3D.screenShaders[stage][i];
        if (shader == NULL) continue;

        R3D_TARGET_BIND_AND_SWAP_SCENE(sceneTarget);
        R3D_SHADER_USE_CUSTOM(R3D.screenShaders[stage][i], post.screen);

        R3D_SHADER_BIND_SAMPLER_CUSTOM(shader, post.screen, uSceneTex, r3d_target_get(sceneTarget));
        R3D_SHADER_BIND_SAMPLER_CUSTOM(shader, post.screen, uNormalTex, r3d_target_get_level(R3D_TARGET_NORMAL, 0));
        R3D_SHADER_BIND_SAMPLER_CUSTOM(shader, post.screen, uDepthTex, r3d_target_get_level(R3D_TARGET_DEPTH, 0));

        R3D_RENDER_SCREEN();
    }

    return sceneTarget;
}

r3d_target_t pass_post_output(r3d_target_t sceneTarget)
{
    R3D_TARGET_BIND_AND_SWAP_SCENE(sceneTarget);
    R3D_SHADER_USE(post.output);

    R3D_SHADER_BIND_SAMPLER(post.output, uSceneTex, r3d_target_get(sceneTarget));
    R3D_RENDER_SCREEN();

    return sceneTarget;
}

r3d_target_t pass_post_fxaa(r3d_target_t sceneTarget)
{
    R3D_AntiAliasingPreset preset = R3D.viewport->settings.antiAliasingPreset;

    R3D_TARGET_BIND_AND_SWAP_SCENE(sceneTarget);
    R3D_SHADER_USE(post.fxaa[preset]);

    R3D_SHADER_BIND_SAMPLER(post.fxaa[preset], uSceneTex, r3d_target_get(sceneTarget));
    R3D_RENDER_SCREEN();

    return sceneTarget;
}

r3d_target_t pass_post_smaa(r3d_target_t sceneTarget)
{
    R3D_AntiAliasingPreset preset = R3D.viewport->settings.antiAliasingPreset;

    r3d_target_t sceneSource = r3d_target_swap_scene(sceneTarget);

    /* --- Clear previous content --- */

    // Bind and clear the stencil buffer. Since AA is the last post-processing
    // pass, clearing it here is safe. The stencil is used to avoid running the
    // blending weight calculation on pixels that have no edges, pass 1 writes 1
    // to the stencil for each edge pixel (non-edge pixels are discarded by the
    // shader), then pass 2 only executes where stencil == 1.

    r3d_driver_enable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_DEPTH_TEST);

    r3d_driver_set_stencil_mask(0xFF);

    R3D_TARGET_BIND_CLEAR(0, true, R3D_TARGET_SMAA_EDGES, R3D_TARGET_SMAA_BLEND);

    /* --- Edge detection ---  */

    r3d_driver_set_stencil_func(GL_ALWAYS, 1, 0xFF);
    r3d_driver_set_stencil_op(GL_KEEP, GL_KEEP, GL_REPLACE);

    R3D_TARGET_BIND_LOAD(0, true, R3D_TARGET_SMAA_EDGES);
    R3D_SHADER_USE(prepare.smaaEdgeDetection[preset]);

    R3D_SHADER_BIND_SAMPLER(prepare.smaaEdgeDetection[preset], uSceneTex, r3d_target_get(sceneSource));

    R3D_RENDER_SCREEN();

    /* --- Compute blending weights --- */

    r3d_driver_set_stencil_func(GL_EQUAL, 1, 0xFF);
    r3d_driver_set_stencil_op(GL_KEEP, GL_KEEP, GL_KEEP);

    R3D_TARGET_BIND_LOAD(0, true, R3D_TARGET_SMAA_BLEND);
    R3D_SHADER_USE(prepare.smaaBlendingWeights[preset]);

    R3D_SHADER_BIND_SAMPLER(prepare.smaaBlendingWeights[preset], uEdgesTex, r3d_target_get(R3D_TARGET_SMAA_EDGES));
    R3D_SHADER_BIND_SAMPLER(prepare.smaaBlendingWeights[preset], uAreaTex, r3d_texture_get(R3D_TEXTURE_SMAA_AREA));
    R3D_SHADER_BIND_SAMPLER(prepare.smaaBlendingWeights[preset], uSearchTex, r3d_texture_get(R3D_TEXTURE_SMAA_SEARCH));

    R3D_RENDER_SCREEN();

    /* --- Apply anti aliasing to the scene --- */

    r3d_driver_disable(GL_STENCIL_TEST);

    R3D_TARGET_BIND_AND_SWAP_SCENE(sceneTarget);
    R3D_SHADER_USE(post.smaa[preset]);

    R3D_SHADER_BIND_SAMPLER(post.smaa[preset], uSceneTex, r3d_target_get(sceneTarget));
    R3D_SHADER_BIND_SAMPLER(post.smaa[preset], uBlendTex, r3d_target_get(R3D_TARGET_SMAA_BLEND));

    R3D_RENDER_SCREEN();

    return sceneTarget;
}

/*
 * Presented area in GL window coordinates (bottom-left origin).
 */
static void get_present_rect(int* x, int* y, int* w, int* h)
{
    int targetH = R3D.screen.id ? R3D.screen.texture.height : GetRenderHeight();
    Rectangle rect = R3D.viewState.outputRect;

    *x = (int)(rect.x + 0.5f);
    *w = (int)(rect.width + 0.5f);
    *h = (int)(rect.height + 0.5f);
    *y = targetH - (int)(rect.y + 0.5f) - *h;
}

void blit_to_screen(r3d_target_t source)
{
    if (!r3d_target_exists(source)) return;

    const R3D_ViewportSettings* settings = &R3D.viewport->settings;

    int dstX = 0, dstY = 0, dstW = 0, dstH = 0;
    get_present_rect(&dstX, &dstY, &dstW, &dstH);
    if (dstW <= 0 || dstH <= 0) return;

    int dstSq = dstW * dstH;
    int srcSq = R3D_TARGET_RENDER_W * R3D_TARGET_RENDER_H;
    int sign = (dstSq > srcSq) - (dstSq < srcSq);

    glBindFramebuffer(GL_FRAMEBUFFER, R3D.screen.id);
    glViewport(dstX, dstY, dstW, dstH);

    r3d_driver_enable(GL_DEPTH_TEST);
    r3d_driver_disable(GL_BLEND);

    r3d_driver_set_depth_func(GL_ALWAYS);
    r3d_driver_set_depth_mask(GL_TRUE);

    if (sign > 0)
    {
        switch (settings->upscaleMode)
        {
        case R3D_UPSCALE_NEAREST:
            R3D_SHADER_USE(blit.commonNearest);
            R3D_SHADER_BIND_SAMPLER(blit.commonNearest, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.commonNearest, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        case R3D_UPSCALE_LINEAR:
            R3D_SHADER_USE(blit.commonLinear);
            R3D_SHADER_BIND_SAMPLER(blit.commonLinear, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.commonLinear, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        case R3D_UPSCALE_BICUBIC:
            R3D_SHADER_USE(blit.upBicubic);
            R3D_SHADER_BIND_SAMPLER(blit.upBicubic, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.upBicubic, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        case R3D_UPSCALE_LANCZOS:
            R3D_SHADER_USE(blit.upLanczos);
            R3D_SHADER_BIND_SAMPLER(blit.upLanczos, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.upLanczos, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        default:
            break;
        }
    }
    else if (sign < 0)
    {
        switch (settings->downscaleMode)
        {
        case R3D_DOWNSCALE_NEAREST:
            R3D_SHADER_USE(blit.commonNearest);
            R3D_SHADER_BIND_SAMPLER(blit.commonNearest, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.commonNearest, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        case R3D_DOWNSCALE_LINEAR:
            R3D_SHADER_USE(blit.commonLinear);
            R3D_SHADER_BIND_SAMPLER(blit.commonLinear, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.commonLinear, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        case R3D_DOWNSCALE_RGSS:
            R3D_SHADER_USE(blit.downRgss);
            R3D_SHADER_SET_VEC2(blit.downRgss, uDestTexel, (Vector2) {1.0f / dstW, 1.0f / dstH});
            R3D_SHADER_BIND_SAMPLER(blit.downRgss, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.downRgss, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        case R3D_DOWNSCALE_PDSS:
            R3D_SHADER_USE(blit.downPdss);
            R3D_SHADER_SET_VEC2(blit.downPdss, uDestTexel, (Vector2) {1.0f / dstW, 1.0f / dstH});
            R3D_SHADER_BIND_SAMPLER(blit.downPdss, uSourceTex, r3d_target_get(source));
            R3D_SHADER_BIND_SAMPLER(blit.downPdss, uDepthTex, r3d_target_get_depth_buffer());
            R3D_RENDER_SCREEN();
            break;
        default:
            break;
        }
    }
    else
    {
        R3D_SHADER_USE(blit.commonCopy);
        R3D_SHADER_BIND_SAMPLER(blit.commonCopy, uSourceTex, r3d_target_get(source));
        R3D_SHADER_BIND_SAMPLER(blit.commonCopy, uDepthTex, r3d_target_get_depth_buffer());
        R3D_RENDER_SCREEN();
    }
}

void visualize_to_screen(r3d_target_t source)
{
    if (!r3d_target_exists(source)) return;

    int dstX = 0, dstY = 0, dstW = 0, dstH = 0;
    get_present_rect(&dstX, &dstY, &dstW, &dstH);
    if (dstW <= 0 || dstH <= 0) return;

    GLuint dstId = R3D.screen.id;
    glBindFramebuffer(GL_FRAMEBUFFER, dstId);
    glViewport(dstX, dstY, dstW, dstH);

    R3D_SHADER_USE(post.visualizer);
    R3D_SHADER_SET_INT(post.visualizer, uOutputMode, R3D.viewport->settings.outputMode);
    R3D_SHADER_BIND_SAMPLER(post.visualizer, uSourceTex, r3d_target_get(source));

    R3D_RENDER_SCREEN();

    r3d_target_blit(R3D_TARGET_INVALID, true, dstId, dstX, dstY, dstW, dstH, false);
}

void cleanup_after_render(void)
{
    r3d_shader_invalidate_cache();
    r3d_target_invalidate_cache();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindVertexArray(0);

    r3d_driver_restore_viewport();

    r3d_driver_disable(GL_STENCIL_TEST);
    r3d_driver_disable(GL_DEPTH_TEST);
    r3d_driver_enable(GL_CULL_FACE);
    r3d_driver_enable(GL_BLEND);

    r3d_driver_set_blend_func(GL_FUNC_ADD, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    r3d_driver_set_depth_offset(0.0f, 0.0f);
    r3d_driver_set_depth_range(0.0f, 1.0f);
    r3d_driver_set_depth_func(GL_LEQUAL);
    r3d_driver_set_depth_mask(GL_TRUE);
    r3d_driver_set_cull_face(GL_BACK);

    // Here we re-define the blend mode via rlgl to ensure its internal state
    // matches what we've just set manually with OpenGL.

    // It's not enough to change the blend mode only through rlgl, because if we
    // previously used a different blend mode (not "alpha") but rlgl still thinks it's "alpha",
    // then rlgl won't correctly apply the intended blend mode.

    // We do this at the end because calling rlSetBlendMode can trigger a draw call for
    // any content accumulated by rlgl, and we want that to be rendered into the main
    // framebuffer, not into one of R3D's internal framebuffers that will be discarded afterward.

    rlSetBlendMode(RL_BLEND_ALPHA);

    // Here we reset the target sampling levels to facilitate debugging with RenderDoc
    // WARNING: Make sure that everything that affects levels works in release mode!

#ifndef NDEBUG
    for (int iTarget = 0; iTarget < R3D_TARGET_COUNT; iTarget++)
    {
        if (r3d_target_exists(iTarget))
        {
            int minLevel = r3d_target_get_min_level(iTarget);
            int maxLevel = r3d_target_get_max_level(iTarget);
            r3d_target_set_read_levels(iTarget, minLevel, maxLevel);
        }
    }
#endif
}
