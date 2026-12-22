# Examples

| Example | Content |
|---|---|
| `basics.c` | A model lit by an HDR panorama |
| `materials.c` | Roughness, metalness and transparency under different environments |
| `lights.c` | Directional, spot and omni lights, shadows, volumetric fog |
| `sponza.c` | Showcase: sun, moon and lamps with shadows, probes, SSAO, SSGI, volumetric fog, debug views |
| `cornell_box.c` | Indirect lighting: SSAO, SSGI, SSR and a light probe, every setting exposed |
| `post_processing.c` | Bloom, depth of field, exposure, tonemapping, color grading, anti-aliasing, render scale |
| `user_shaders.c` | Surface, decal, sky and screen shaders |
| `animation.c` | Skeletal animation, animation tree, instanced crowd |
| `character.c` | Character controller, decals, stencil |
| `forest.c` | Instancing, nested clusters, many small lights |
| `viewports.c` | Split screen and render to texture |
| `basics.cpp` | Minimal C++ program |

`common.h` contains the settings panel ([raygui](https://github.com/raysan5/raygui)) and the camera controllers used by the examples.

The shaders used by `user_shaders.c` and `sponza.c` are in `resources/shaders`, see `docs/shaders` for their documentation.
