/* r3d_cgltf.h -- cgltf with prefixed symbols
 *
 * raylib also embeds cgltf, the functions are renamed so that both can be linked together.
 * Always include this file instead of cgltf.h.
 */

#ifndef R3D_CGLTF_H
#define R3D_CGLTF_H

#define cgltf_parse                   r3d_cgltf_parse
#define cgltf_parse_file              r3d_cgltf_parse_file
#define cgltf_load_buffers            r3d_cgltf_load_buffers
#define cgltf_load_buffer_base64      r3d_cgltf_load_buffer_base64
#define cgltf_decode_string           r3d_cgltf_decode_string
#define cgltf_decode_uri              r3d_cgltf_decode_uri
#define cgltf_validate                r3d_cgltf_validate
#define cgltf_free                    r3d_cgltf_free
#define cgltf_node_transform_local    r3d_cgltf_node_transform_local
#define cgltf_node_transform_world    r3d_cgltf_node_transform_world
#define cgltf_buffer_view_data        r3d_cgltf_buffer_view_data
#define cgltf_find_accessor           r3d_cgltf_find_accessor
#define cgltf_accessor_read_float     r3d_cgltf_accessor_read_float
#define cgltf_accessor_read_uint      r3d_cgltf_accessor_read_uint
#define cgltf_accessor_read_index     r3d_cgltf_accessor_read_index
#define cgltf_num_components          r3d_cgltf_num_components
#define cgltf_component_size          r3d_cgltf_component_size
#define cgltf_calc_size               r3d_cgltf_calc_size
#define cgltf_accessor_unpack_floats  r3d_cgltf_accessor_unpack_floats
#define cgltf_accessor_unpack_indices r3d_cgltf_accessor_unpack_indices
#define cgltf_copy_extras_json        r3d_cgltf_copy_extras_json
#define cgltf_mesh_index              r3d_cgltf_mesh_index
#define cgltf_material_index          r3d_cgltf_material_index
#define cgltf_accessor_index          r3d_cgltf_accessor_index
#define cgltf_buffer_view_index       r3d_cgltf_buffer_view_index
#define cgltf_buffer_index            r3d_cgltf_buffer_index
#define cgltf_image_index             r3d_cgltf_image_index
#define cgltf_texture_index           r3d_cgltf_texture_index
#define cgltf_sampler_index           r3d_cgltf_sampler_index
#define cgltf_skin_index              r3d_cgltf_skin_index
#define cgltf_camera_index            r3d_cgltf_camera_index
#define cgltf_light_index             r3d_cgltf_light_index
#define cgltf_node_index              r3d_cgltf_node_index
#define cgltf_scene_index             r3d_cgltf_scene_index
#define cgltf_animation_index         r3d_cgltf_animation_index
#define cgltf_animation_sampler_index r3d_cgltf_animation_sampler_index
#define cgltf_animation_channel_index r3d_cgltf_animation_channel_index

#include "./cgltf.h"

#endif // R3D_CGLTF_H
