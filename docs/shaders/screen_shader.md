# Screen Shaders

Screen shaders are post-processing effects applied to the entire rendered frame.
Unlike surface shaders, they operate on the final image rather than individual objects.

## Table of Contents

- [Overview](#overview)
- [Entry Point](#entry-point)
- [Built-in Variables](#built-in-variables)
- [Helper Functions](#helper-functions)
- [Uniforms](#uniforms)
- [Stages](#stages)
- [Shader Chains](#shader-chains)
- [Screen Buffers](#screen-buffers)
- [Best Practices](#best-practices)
- [Quick Reference](#quick-reference)

---

## Overview

Screen shaders process the rendered frame as a 2D image. They run at one of the [stages](#stages) of the frame, most of them after all 3D rendering is complete, and can read from depth, color, and geometry buffers to create post-processing effects.

They run at the render resolution of the viewport, before the upscaling to the output.

### Basic Example

```glsl
void fragment() {
    COLOR = SampleColor(TEXCOORD) * vec4(1.0, 0.5, 0.5, 1.0); // Red tint
}
```

### Loading a Shader

```c
// From file
R3D_ScreenShader* shader = R3D_LoadScreenShader("vignette.glsl");

// From memory
const char* code = "void fragment() { COLOR = vec4(1.0 - SampleColor(TEXCOORD).rgb, 1.0); }";
R3D_ScreenShader* shader = R3D_LoadScreenShaderFromMemory(code);

// Run it at the output stage of the default viewport
R3D_SetScreenShaderChain(NULL, R3D_SCREEN_SHADER_STAGE_OUTPUT, &shader, 1);

// Don't forget to unload when done, this also removes it from the chains
R3D_UnloadScreenShader(shader);
```

---

## Entry Point

Screen shaders have only **one required entry point**: `fragment()`. There is no vertex stage, and consequently, no varyings.

### Fragment Stage

Runs once per screen pixel to compute the final output color.

```glsl
void fragment() {
    // Read input color
    vec4 color = SampleColor(TEXCOORD);
    
    // Apply effect
    color.rgb = vec3(dot(color.rgb, vec3(0.299, 0.587, 0.114))); // Grayscale conversion
    
    // Write output
    COLOR = color;
}
```

---

## Built-in Variables

Screen shaders provide built-in variables for screen-space operations:

| Variable | Type | Description |
|----------|------|-------------|
| `CAMERA_POSITION` | `vec3` | Camera position in world space (read-only) |
| `MATRIX_VIEW` | `mat4` | View matrix (read-only) |
| `MATRIX_INV_VIEW` | `mat4` | Inverse view matrix (read-only) |
| `MATRIX_PROJECTION` | `mat4` | Projection matrix (read-only) |
| `MATRIX_INV_PROJECTION` | `mat4` | Inverse projection matrix (read-only) |
| `MATRIX_VIEW_PROJECTION` | `mat4` | Combined view-projection matrix (read-only) |
| `PROJECTION_MODE` | `int` | Projection mode (same as raylib's projection type) (read-only) |
| `NEAR_PLANE` | `float` | Near clipping plane distance (read-only) |
| `FAR_PLANE` | `float` | Far clipping plane distance (read-only) |
| `RESOLUTION` | `vec2` | Resolution of the pass in pixels: the render resolution, the output resolution in the [FINAL stage](#stages), or the size of the [output buffer](#screen-buffers) (read-only) |
| `TEXEL_SIZE` | `vec2` | Size of one texel of the pass (1.0 / RESOLUTION) (read-only) |
| `ASPECT` | `float` | Screen aspect ratio (read-only) |
| `TEXCOORD` | `vec2` | Normalized texture coordinates (0.0 to 1.0) |
| `PIXCOORD` | `ivec2` | Integer pixel coordinates of the pass (0 to RESOLUTION-1) |
| `FRAME_INDEX` | `int` | Number of frames rendered by the viewport |
| `JITTER_INDEX` | `int` | 0 to 63 along the frames accumulated by TAA or TAAU, 0 otherwise (not accumulated in the [FINAL stage](#stages)) |
| `TIME` | `float` | Time provided by the raylib's `GetTime()` |
| `DELTA_TIME` | `float` | Seconds since the last render of the viewport, 0 for its first render |
| `COLOR` | `vec4` | Output color (write to this) |

### Usage Examples

**Texture coordinates:**
```glsl
void fragment() {
    // Sample at current screen position
    COLOR = SampleColor(TEXCOORD);
}
```

**Pixel coordinates:**
```glsl
void fragment() {
    // Checkerboard pattern
    int checker = (PIXCOORD.x / 8 + PIXCOORD.y / 8) % 2;
    COLOR = SampleColor(TEXCOORD) * (checker == 0 ? 1.0 : 0.5);
}
```

**Resolution-aware effects:**
```glsl
void fragment() {
    // Blur using texel size for offset
    vec3 color = vec3(0.0);
    for (int x = -1; x <= 1; x++) {
        for (int y = -1; y <= 1; y++) {
            vec2 offset = vec2(x, y) * TEXEL_SIZE;
            color += SampleColor(TEXCOORD + offset).rgb;
        }
    }
    COLOR = vec4(color / 9.0, 1.0); // Average of 3x3 grid
}
```

---

## Helper Functions

Screen shaders provide convenience functions for accessing frame data. Each function comes in two variants: `Fetch` (uses integer pixel coordinates) and `Sample` (uses normalized texture coordinates).

### Color Sampling

```glsl
vec4 FetchColor(ivec2 pixCoord);  // Fast, no filtering
vec4 SampleColor(vec2 texCoord);  // Bilinear filtering
```

**Example:**
```glsl
void fragment() {
    // Fetch exact pixel (faster)
    vec3 center = FetchColor(PIXCOORD).rgb;
    
    // Sample with filtering (smoother)
    vec3 blurred = SampleColor(TEXCOORD + vec2(0.01, 0.0)).rgb;
    
    COLOR = vec4(mix(center, blurred, 0.5), 1.0);
}
```

### Depth Sampling

Returns linear depth values from the depth buffer.

```glsl
float FetchDepth(ivec2 pixCoord);    // linear depth [near, far]
float SampleDepth(vec2 texCoord);

float FetchDepth01(ivec2 pixCoord);  // linear depth normalized [0, 1]
float SampleDepth01(vec2 texCoord);
```

**Example:**
```glsl
void fragment() {
    vec3 color = SampleColor(TEXCOORD).rgb;

    const float outline_size = 1.5;
    vec2 px = TEXEL_SIZE * outline_size;

    // Edge detection using depth
    float d  = SampleDepth(TEXCOORD);
    float dx1 = abs(d - SampleDepth(TEXCOORD + vec2(px.x, 0)));
    float dx2 = abs(d - SampleDepth(TEXCOORD - vec2(px.x, 0)));
    float dy1 = abs(d - SampleDepth(TEXCOORD + vec2(0, px.y)));
    float dy2 = abs(d - SampleDepth(TEXCOORD - vec2(0, px.y)));

    float edge = step(0.5, max(max(dx1, dx2), max(dy1, dy2)));

    COLOR = vec4(mix(color, vec3(0.0), edge), 1.0);
}
```

### Sky Test

Returns `true` where no opaque surface was rendered, the background (skybox, background color) is visible there.

```glsl
bool IsSky(float depth);        // From a linear depth already read with FetchDepth() or SampleDepth()
bool IsSky(ivec2 pixCoord);
bool IsSky(vec2 texCoord);
```

**Example:**
```glsl
void fragment() {
    vec3 color = SampleColor(TEXCOORD).rgb;

    // Darkens the background only
    if (IsSky(TEXCOORD)) color *= 0.5;

    COLOR = vec4(color, 1.0);
}
```

Blended surfaces do not count: a pixel covered only by transparent surfaces is still considered as sky.

### Position Sampling

Returns view-space position (camera-relative coordinates).

```glsl
vec3 FetchPosition(ivec2 pixCoord);
vec3 SamplePosition(vec2 texCoord);
```

**Example:**
```glsl
void fragment() {
    vec3 position = SamplePosition(TEXCOORD);
    
    // Distance from camera
    float distance = length(position);
    
    // Depth-based effect
    vec3 color = SampleColor(TEXCOORD).rgb;
    COLOR = vec4(color * (1.0 - smoothstep(10.0, 50.0, distance)), 1.0);
}
```

### Normal Sampling

Returns view-space surface normal.

```glsl
vec3 FetchNormal(ivec2 pixCoord);
vec3 SampleNormal(vec2 texCoord);
```

**Example:**
```glsl
void fragment() {
    vec3 normal = SampleNormal(TEXCOORD);
    
    // Edge detection using normals
    vec3 normal_right = SampleNormal(TEXCOORD + vec2(TEXEL_SIZE.x, 0.0));
    float edge = length(normal - normal_right);
    
    vec3 color = SampleColor(TEXCOORD).rgb;
    COLOR = vec4(mix(color, vec3(0.0), edge * 10.0), 1.0);
}
```

### Albedo Sampling

Returns the linear albedo of the surface.

```glsl
vec3 FetchAlbedo(ivec2 pixCoord);
vec3 SampleAlbedo(vec2 texCoord);
```

### Material Sampling

Returns the material properties of the surface: occlusion (`x`), roughness (`y`), metalness (`z`) and specular (`w`).

```glsl
vec4 FetchORM(ivec2 pixCoord);
vec4 SampleORM(vec2 texCoord);
```

**Example:**
```glsl
void fragment() {
    vec3 color = SampleColor(TEXCOORD).rgb;

    // Highlights metallic surfaces in gold
    float metalness = SampleORM(TEXCOORD).z;
    vec3 gold = SampleAlbedo(TEXCOORD) * vec3(1.0, 0.8, 0.3);

    COLOR = vec4(mix(color, gold, metalness * 0.5), 1.0);
}
```

Albedo, normals and material properties are written by opaque surfaces and decals only, they are zero on the background, and blended surfaces do not write them.

### Velocity Sampling

Returns the motion of the pixel since the previous frame in screen UV, the pixel was at `TEXCOORD - velocity` on the previous frame.

```glsl
vec2 FetchVelocity(ivec2 pixCoord);
vec2 SampleVelocity(vec2 texCoord);
```

The velocity is rendered with TAA, temporal upscaling, or when enabled on the viewport with `R3D_SetVelocityEnabled()`. Otherwise these functions return zero. The background and the surfaces that do not write it (forward, transparent) only move with the camera.

The motion is per frame, divide it by `DELTA_TIME` for a motion per second.

**Example:**
```glsl
uniform float u_strength;   // Fraction of the motion of a frame to blur, 0.5 for a half shutter

void fragment() {
    vec2 velocity = SampleVelocity(TEXCOORD) * u_strength;

    vec3 color = vec3(0.0);
    for (int i = 0; i < 8; i++) {
        color += SampleColor(TEXCOORD - velocity * (float(i) / 7.0 - 0.5)).rgb;
    }

    COLOR = vec4(color / 8.0, 1.0);
}
```

```c
R3D_SetVelocityEnabled(NULL, true);  // Not needed with TAA or temporal upscaling
```

### Fetch vs Sample

- **`Fetch`**: Uses integer pixel coordinates, no filtering, faster
  - Best for: Exact pixel reads, performance-critical code
  - Use with: `PIXCOORD`

- **`Sample`**: Uses normalized coordinates, bilinear filtering, smoother
  - Best for: Smooth effects, interpolated values
  - Use with: `TEXCOORD`

Only the color and the screen buffers are filtered, the `Sample` functions of depth, normals, albedo, material properties and velocity read the nearest pixel, these data cannot be interpolated between surfaces.

`PIXCOORD` is in pixels of the pass, while each `Fetch` function reads its data at its own resolution, the color at the resolution of the scene (the output resolution in the FINAL stage), the depth, normals, albedo, material properties and velocity at the render resolution. When they differ, use the `Sample` functions with `TEXCOORD` instead. This is the case in a pass writing a [buffer](#screen-buffers) of lower resolution, and for the geometry data in the FINAL stage when the render size differs from the output size.

---

## Uniforms

Screen shaders support the same uniform system as surface shaders, with the same limits and behavior.

### Supported Types

**Values:**
- Scalars: `bool`, `int`, `float`
- Vectors: `ivec2`, `ivec3`, `ivec4`, `vec2`, `vec3`, `vec4`
- Matrices: `mat2`, `mat3`, `mat4`
- Arrays of any of these (see [Arrays](#arrays))

**Samplers:**
- `sampler1D`, `sampler2D`, `sampler3D`, `samplerCube`

### Limits

- **Uniform values:** no fixed count, they must fit in 16 KB (std140 layout), the uniform block size guaranteed on every OpenGL 3.3 driver
- **Maximum samplers:** 4 by default (configurable via `R3D_MAX_SHADER_SAMPLERS`)

### Arrays

Arrays of any value type are supported, declared either way:

```glsl
uniform float u_weights[4];
uniform vec3[3] u_colors;
```

The size must be an integer literal, a macro or a constant (`u_weights[N]`) is rejected and the shader fails to load. Sampler arrays are not supported.

From C, pass a tightly packed C array to set every element, or add the index to the name to set a single one:

```c
float weights[4] = {0.1f, 0.2f, 0.3f, 0.4f};
R3D_SetScreenShaderUniform(shader, "u_weights", weights);

Vector3 orange = {1.0f, 0.5f, 0.0f};
R3D_SetScreenShaderUniform(shader, "u_colors[2]", &orange);
```

Matrices are read column by column without padding, like raylib's `Matrix` for a `mat4`, `float[9]` for a `mat3`, `float[4]` for a `mat2`.

With std140, every array element takes at least 16 bytes: `float u_weights[64]` uses 1 KB, as much as `vec4 u_weights[64]`. For large arrays of scalars, pack them four by four in `vec4`.

### Example

```glsl
uniform float u_intensity;
uniform sampler2D u_lut;

void fragment() {
    vec4 color = SampleColor(TEXCOORD);

    // Apply color grading
    color.rgb = texture(u_lut, color.rg).rgb;

    // Apply intensity
    COLOR = vec4(mix(SampleColor(TEXCOORD), color.rgb, u_intensity), color.a);
}
```

```c
float intensity = 0.5f;
Texture2D lut = LoadTexture("color_lut.png");

R3D_SetScreenShaderUniform(shader, "u_intensity", &intensity);
R3D_SetScreenShaderSampler(shader, "u_lut", lut);
```

---

## Stages

Each screen shader runs at one stage of the frame, chosen when it is added to a chain:

| Stage | Runs | Input color |
|-------|------|-------------|
| `R3D_SCREEN_SHADER_STAGE_OPAQUE` | After the opaque surfaces and the background, before fog and forward rendering | Scene-referred HDR linear, opaque surfaces and background only |
| `R3D_SCREEN_SHADER_STAGE_SCENE` | Before the built-in post-processing (DoF, bloom, auto exposure) | Scene-referred HDR linear, before auto exposure |
| `R3D_SCREEN_SHADER_STAGE_POST` | After the built-in HDR post-processing, before output conversion | Scene-referred HDR linear |
| `R3D_SCREEN_SHADER_STAGE_OUTPUT` | After tonemapping and output conversion, before anti-aliasing | Display-referred LDR |
| `R3D_SCREEN_SHADER_STAGE_FINAL` | After anti-aliasing and the scaling to the output size | Final display-referred image, at the output resolution |

- **OPAQUE**: only the opaque surfaces and the background, each pixel matches the geometry buffers. Linear color (proportional to light).
- **SCENE**: the whole scene, before bloom, depth of field and auto exposure, which all see what is written here. Linear color, for advanced uses.
- **OUTPUT**: the tonemapped image, before anti-aliasing. Perceptual color (as displayed), the place for most artistic effects: color grading, outlines, distortions.
- **FINAL**: the finished image, at the output resolution. Perceptual color, for overlays, grain, scanlines and fades, which stay sharp even with a lower render size.

---

## Shader Chains

Screen shaders are chained, R3D executes them using internal ping-pong buffers, avoiding extra buffers like with a `RenderTexture`.

### Setting Up a Chain

```c
void R3D_SetScreenShaderChain(R3D_Viewport* viewport, R3D_ScreenShaderStage stage, R3D_ScreenShader** shaders, int count);
```

- Each viewport has its own chain for each stage, `viewport = NULL` sets the chain of the default viewport
- There is no limit on the number of shaders in a chain
- Shaders execute in the order specified
- Each shader receives the output of the previous shader
- `NULL` entries in the array are ignored
- The pointers are copied, the array can be freed after the call
- Passing `shaders = NULL` or `count = 0` clears the chain of the stage
- The same shader can be used in several chains, stages, and viewports
- Unloading a shader removes it from all the chains

To run the same shader several times with different parameters, use aliases (`R3D_LoadScreenShaderAlias`), each alias holds its own uniforms. Aliases must be unloaded before their original shader.

### Example

```c
// Create shaders
R3D_ScreenShader* outline = R3D_LoadScreenShader("outline.glsl");
R3D_ScreenShader* fisheye = R3D_LoadScreenShader("fisheye.glsl");
R3D_ScreenShader* grain = R3D_LoadScreenShader("grain.glsl");

// Set up the chains of the default viewport
R3D_ScreenShader* chain[] = {outline, fisheye};
R3D_SetScreenShaderChain(NULL, R3D_SCREEN_SHADER_STAGE_OUTPUT, chain, 2);
R3D_SetScreenShaderChain(NULL, R3D_SCREEN_SHADER_STAGE_FINAL, &grain, 1);

// Render loop
while (!WindowShouldClose()) {
    R3D_Begin(camera);
    // ... draw 3D scene ...
    R3D_End(); // Screen shaders execute here
}

// Disable the output stage effects
R3D_SetScreenShaderChain(NULL, R3D_SCREEN_SHADER_STAGE_OUTPUT, NULL, 0);

// Cleanup, the shaders are removed from the chains
R3D_UnloadScreenShader(fisheye);
R3D_UnloadScreenShader(grain);
R3D_UnloadScreenShader(outline);
```

### Per Viewport

```c
R3D_Viewport* minimap = R3D_LoadViewport(256, 256);

// Grain on the main view only, a thermal effect on the minimap
R3D_SetScreenShaderChain(NULL, R3D_SCREEN_SHADER_STAGE_FINAL, &grain, 1);
R3D_SetScreenShaderChain(minimap, R3D_SCREEN_SHADER_STAGE_OUTPUT, &thermal, 1);
```

---

## Screen Buffers

By default, a screen shader writes into the scene. A screen buffer is another render target, a shader can write into it instead, and the next shaders can read it. This allows multi-pass effects, effects at a lower resolution followed by a custom upsampling, or effects using the previous frames.

### Creating a Buffer

```c
R3D_ScreenBuffer* R3D_LoadScreenBuffer(R3D_ScreenBufferScale scale, R3D_ScreenBufferFormat format, unsigned int flags);
void R3D_UnloadScreenBuffer(R3D_ScreenBuffer* buffer);
```

| Scale | Resolution |
|-------|------------|
| `R3D_SCREEN_BUFFER_SCALE_FULL` | Render resolution |
| `R3D_SCREEN_BUFFER_SCALE_HALF` | 1/2 of the render resolution |
| `R3D_SCREEN_BUFFER_SCALE_QUARTER` | 1/4 of the render resolution |
| `R3D_SCREEN_BUFFER_SCALE_EIGHTH` | 1/8 of the render resolution |

| Format | Content |
|--------|---------|
| `R3D_SCREEN_BUFFER_FORMAT_RGBA16F` | HDR color with alpha |
| `R3D_SCREEN_BUFFER_FORMAT_RGBA8` | LDR color with alpha |
| `R3D_SCREEN_BUFFER_FORMAT_R11G11B10F` | Compact HDR color, alpha reads as 1 |
| `R3D_SCREEN_BUFFER_FORMAT_R16F` | Single channel, e.g. a mask or a distance |
| `R3D_SCREEN_BUFFER_FORMAT_RG16F` | Two channels, e.g. a vector |
| `R3D_SCREEN_BUFFER_FORMAT_R8` | Single channel in [0, 1], low precision |

Flags:
- `R3D_SCREEN_BUFFER_MIPMAPS`: mipmaps are generated after each write, readable with `SampleBufferLod()`
- `R3D_SCREEN_BUFFER_NEAREST`: nearest filtering instead of linear, for data that must not be interpolated (masks, identifiers) or pixelated effects. With mipmaps the nearest level is read too

A buffer is only a description, each viewport allocates its own texture, at its capacity, the first time a pass uses the buffer in this viewport. The same buffer can be used by several viewports, they never share content.

### Writing and Reading

```c
// Where the shader writes, NULL = the scene (default)
void R3D_SetScreenShaderOutput(R3D_ScreenShader* shader, R3D_ScreenBuffer* buffer);

// Binds a buffer to a sampler2D of the shader
void R3D_SetScreenShaderBuffer(R3D_ScreenShader* shader, const char* name, R3D_ScreenBuffer* buffer);
```

- A shader writing into a buffer runs at the buffer resolution, and leaves the scene untouched
- The shaders reading a buffer declare a `sampler2D`, which counts in the `R3D_MAX_SHADER_SAMPLERS` limit
- The output and the bound buffers belong to the shader instance, an alias can use other buffers
- `R3D_SetScreenShaderSampler` on the same name replaces the buffer by a texture, and the other way around

In GLSL, a buffer is read with these helpers, they handle the rendered region and the resolution of the buffer:

```glsl
vec4 SampleBuffer(sampler2D buffer, vec2 texCoord);                 // Filtered, screen coordinates [0..1]
vec4 SampleBufferLod(sampler2D buffer, vec2 texCoord, float lod);   // Needs R3D_SCREEN_BUFFER_MIPMAPS
vec4 FetchBuffer(sampler2D buffer, ivec2 pixCoord);                 // In pixels of the buffer, clamped
vec2 BufferSize(sampler2D buffer);                                  // Size in pixels
```

`SampleBufferLod` must stay within the mip levels of the buffer.

The coordinates are clamped to the edges. Only the rendered region of a buffer is valid, so there is no hardware repeat, it is done on the coordinates instead:

```glsl
SampleBuffer(buffer, fract(uv));                        // Repeat
SampleBuffer(buffer, 1.0 - abs(1.0 - mod(uv, 2.0)));    // Mirror
```

Unlike a hardware repeat, the filtering does not blend the opposite edges at the seam.

### Content Over Time

- The content is kept until it is written again: reading a buffer before writing it in a frame gives the previous frame
- A shader reading the buffer it writes gets the content before its pass, this allows iterative passes and accumulation over the frames
- A buffer starts at zero in each viewport, and is reset to zero when the render size of the viewport changes

### Lifetime

- Unloading a viewport releases its textures
- Unloading a buffer releases its textures in all viewports, and unbinds it from all shaders: a shader writing it writes into the scene again, a shader reading it reads zero

### Example: Glow at Lower Resolution

```glsl
// glow_down.glsl, half resolution, keeps the bright parts
void fragment() {
    vec3 color = SampleColor(TEXCOORD).rgb;
    COLOR = vec4(max(color - 1.0, 0.0), 1.0);
}
```

```glsl
// glow_blur.glsl, separable blur, u_dir is (1, 0) or (0, 1)
uniform sampler2D u_src;
uniform vec2 u_dir;

void fragment() {
    vec2 offset = 1.5 * u_dir / BufferSize(u_src);
    vec3 sum = SampleBuffer(u_src, TEXCOORD).rgb * 0.4;
    sum += SampleBuffer(u_src, TEXCOORD + offset).rgb * 0.3;
    sum += SampleBuffer(u_src, TEXCOORD - offset).rgb * 0.3;
    COLOR = vec4(sum, 1.0);
}
```

```glsl
// glow_comp.glsl, writes into the scene
uniform sampler2D u_glow;

void fragment() {
    vec3 glow = SampleBuffer(u_glow, TEXCOORD).rgb;
    COLOR = vec4(SampleColor(TEXCOORD).rgb + glow, 1.0);
}
```

```c
R3D_ScreenBuffer* half = R3D_LoadScreenBuffer(R3D_SCREEN_BUFFER_SCALE_HALF, R3D_SCREEN_BUFFER_FORMAT_R11G11B10F, 0);
R3D_ScreenBuffer* quarter = R3D_LoadScreenBuffer(R3D_SCREEN_BUFFER_SCALE_QUARTER, R3D_SCREEN_BUFFER_FORMAT_R11G11B10F, 0);

R3D_ScreenShader* down = R3D_LoadScreenShader("glow_down.glsl");
R3D_ScreenShader* blurH = R3D_LoadScreenShader("glow_blur.glsl");
R3D_ScreenShader* blurV = R3D_LoadScreenShaderAlias(blurH);
R3D_ScreenShader* comp = R3D_LoadScreenShader("glow_comp.glsl");

R3D_SetScreenShaderOutput(down, half);

// Half to quarter, horizontally
R3D_SetScreenShaderBuffer(blurH, "u_src", half);
R3D_SetScreenShaderUniform(blurH, "u_dir", &(Vector2){1, 0});
R3D_SetScreenShaderOutput(blurH, quarter);

// Quarter to quarter, vertically: it reads the content before its pass
R3D_SetScreenShaderBuffer(blurV, "u_src", quarter);
R3D_SetScreenShaderUniform(blurV, "u_dir", &(Vector2){0, 1});
R3D_SetScreenShaderOutput(blurV, quarter);

R3D_SetScreenShaderBuffer(comp, "u_glow", quarter);

R3D_ScreenShader* chain[] = {down, blurH, blurV, comp};
R3D_SetScreenShaderChain(NULL, R3D_SCREEN_SHADER_STAGE_POST, chain, 4);
```

### Example: Trails Over Frames

```glsl
// trails.glsl, writes and reads the same buffer
uniform sampler2D u_history;

void fragment() {
    vec3 previous = SampleBuffer(u_history, TEXCOORD).rgb;
    COLOR = vec4(mix(SampleColor(TEXCOORD).rgb, previous, 0.9), 1.0);
}
```

```c
R3D_ScreenBuffer* history = R3D_LoadScreenBuffer(R3D_SCREEN_BUFFER_SCALE_FULL, R3D_SCREEN_BUFFER_FORMAT_RGBA16F, 0);
R3D_SetScreenShaderBuffer(trails, "u_history", history);
R3D_SetScreenShaderOutput(trails, history);

// 'show' copies the history into the scene
R3D_SetScreenShaderBuffer(show, "u_buffer", history);

R3D_ScreenShader* chain[] = {trails, show};
R3D_SetScreenShaderChain(NULL, R3D_SCREEN_SHADER_STAGE_POST, chain, 2);
```

---

## Best Practices

### Performance

1. **Use Fetch when possible:** `FetchColor(PIXCOORD)` is faster than `SampleColor(TEXCOORD)` when filtering isn't needed
2. **Minimize texture samples:** Cache sampled values if used multiple times
3. **Keep chains short:** Each shader in the chain adds overhead
4. **Avoid heavy loops:** Keep iterations bounded and minimal
5. **Leverage built-ins:** Use `TEXEL_SIZE` instead of computing `1.0 / RESOLUTION`

### Quality

1. **Respect aspect ratio:** Use `ASPECT` for aspect-aware effects
2. **Test at different resolutions:** Effects should scale properly
3. **Use linear filtering wisely:** Sample (filtered) for smooth effects, Fetch (unfiltered) for sharp details
4. **Consider edge cases:** Check behavior at screen edges (TEXCOORD = 0.0 or 1.0)

### Organization

1. **One effect per shader:** Keep shaders focused and reusable
2. **Chain for complexity:** Combine simple shaders instead of creating monolithic ones
3. **Name meaningfully:** Use clear, descriptive names for shaders and uniforms
4. **Document parameters:** Comment uniform purposes and expected ranges

### Example: Well-Structured Effect

**vignette.glsl:**
```glsl
// Simple vignette effect
// u_intensity: Controls vignette strength (0.0 = none, 1.0 = full)
// u_radius: Controls vignette size (0.0 = tight, 1.0 = wide)

uniform float u_intensity;
uniform float u_radius;

void fragment() {
    vec3 color = SampleColor(TEXCOORD).rgb;

    // Calculate distance from center
    vec2 center = TEXCOORD - vec2(0.5);
    center.x *= ASPECT; // Aspect correction
    float dist = length(center);

    // Apply vignette
    float vignette = smoothstep(u_radius, u_radius * 0.5, dist);
    COLOR = vec4(color * mix(1.0, vignette, u_intensity), 1.0);
}
```

---

## Quick Reference

### Loading/Unloading
```c
R3D_ScreenShader* R3D_LoadScreenShader(const char* filePath);
R3D_ScreenShader* R3D_LoadScreenShaderFromMemory(const char* code);
R3D_ScreenShader* R3D_LoadScreenShaderAlias(R3D_ScreenShader* shader);
void R3D_UnloadScreenShader(R3D_ScreenShader* shader);
```

### Setting Uniforms
```c
void R3D_SetScreenShaderUniform(R3D_ScreenShader* shader, const char* name, const void* value);
void R3D_SetScreenShaderSampler(R3D_ScreenShader* shader, const char* name, Texture texture);
```

### Shader Chain
```c
void R3D_SetScreenShaderChain(R3D_Viewport* viewport, R3D_ScreenShaderStage stage, R3D_ScreenShader** shaders, int count);
```

### Screen Buffers
```c
R3D_ScreenBuffer* R3D_LoadScreenBuffer(R3D_ScreenBufferScale scale, R3D_ScreenBufferFormat format, unsigned int flags);
void R3D_UnloadScreenBuffer(R3D_ScreenBuffer* buffer);
void R3D_SetScreenShaderOutput(R3D_ScreenShader* shader, R3D_ScreenBuffer* buffer);
void R3D_SetScreenShaderBuffer(R3D_ScreenShader* shader, const char* name, R3D_ScreenBuffer* buffer);
```

### Shader Structure
```glsl
uniform <type> <name>;          // Optional: uniforms
uniform <type> <name>[N];       // Optional: uniform arrays, N being an integer literal

void fragment() {               // Required: fragment stage
    // Read: TEXCOORD, PIXCOORD, RESOLUTION, TEXEL_SIZE, ASPECT
    // Sample: SampleColor(), SampleAlbedo(), SampleORM(), SampleDepth(), SamplePosition(), SampleNormal(), SampleVelocity()
    // Fetch: FetchColor(), FetchAlbedo(), FetchORM(), FetchDepth(), FetchPosition(), FetchNormal(), FetchVelocity()
    // Write: COLOR
}
```

### Built-in Variables
```glsl
// Input (read-only)
vec2 TEXCOORD;      // Normalized coordinates [0..1]
ivec2 PIXCOORD;     // Integer pixel coordinates
vec2 TEXEL_SIZE;    // Size of one pixel of the pass (1.0 / RESOLUTION)
vec2 RESOLUTION;    // Resolution of the pass (render size, output size in FINAL, or output buffer size)
float ASPECT;       // Screen aspect ratio
float TIME;         // Time in seconds
float DELTA_TIME;   // Seconds since the last render of the viewport
int FRAME_INDEX;    // Number of frames rendered by the viewport
int JITTER_INDEX;   // Varies along the frames accumulated by TAA/TAAU, 0 otherwise

// Output (write)
vec4 COLOR;         // Final pixel color
```

### Helper Functions
```glsl
// Color
vec4 FetchColor(ivec2 pixCoord);
vec4 SampleColor(vec2 texCoord);

// Albedo (linear)
vec3 FetchAlbedo(ivec2 pixCoord);
vec3 SampleAlbedo(vec2 texCoord);

// Material properties (occlusion, roughness, metalness, specular)
vec4 FetchORM(ivec2 pixCoord);
vec4 SampleORM(vec2 texCoord);

// Depth (linear, near to far)
float FetchDepth(ivec2 pixCoord);
float SampleDepth(vec2 texCoord);

// Depth (linear normalized, 0 to 1)
float FetchDepth01(ivec2 pixCoord);
float SampleDepth01(vec2 texCoord);

// Sky (no opaque surface)
bool IsSky(float depth);
bool IsSky(ivec2 pixCoord);
bool IsSky(vec2 texCoord);

// Position (view-space)
vec3 FetchPosition(ivec2 pixCoord);
vec3 SamplePosition(vec2 texCoord);

// Normal (view-space)
vec3 FetchNormal(ivec2 pixCoord);
vec3 SampleNormal(vec2 texCoord);

// Velocity (screen UV since the previous frame, zero when not rendered)
vec2 FetchVelocity(ivec2 pixCoord);
vec2 SampleVelocity(vec2 texCoord);

// Screen buffers
vec4 SampleBuffer(sampler2D buffer, vec2 texCoord);
vec4 SampleBufferLod(sampler2D buffer, vec2 texCoord, float lod);
vec4 FetchBuffer(sampler2D buffer, ivec2 pixCoord);
vec2 BufferSize(sampler2D buffer);
```
