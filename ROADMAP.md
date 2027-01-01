# R3D Roadmap

## **v1.0.0**

### Models

* [x] **Remove Assimp**
  Replace it with the same lightweight C loaders as raylib, embedded with prefixed symbols to avoid any conflict with the linked raylib.
  The built-in formats are glTF, OBJ and FBX (through `ufbx`), each one can be disabled at build time. Others are left to custom loaders.

* [x] **Redesign the model loading API**
  Replace `R3D_Importer` with a public CPU-side `R3D_ModelData` (meshes, materials, images, skeleton, animations), editable before being uploaded to the GPU.

* [x] **Support custom model loaders**
  Allow users to register their own loader for a file extension, which simply fills an `R3D_ModelData` like the built-in ones.

* [x] **Rework parallel loading**
  Use a shared worker pool for all CPU work (parsing, image decoding, mesh processing), across one or several models at once.

* [x] **Add asynchronous model loading**
  Load models in the background without blocking the program, with GPU uploads spread over several frames on the main thread within a given budget.

* [ ] **Review import flags and mesh processing**
  Remove the flags that no longer make sense, and provide our own mesh operations where needed (vertex welding, vertex cache optimization, etc).

* [x] **Add a second UV set**
  Add it to `R3D_Vertex` and expose it to custom shaders, even if R3D does not use it internally at first.

* [ ] **Think about morph targets**
  Study how they could fit into the API without breaking it later. Support itself is not promised for this version.

### Rendering

* [x] **Redesign texture sampling parameters**
  Expose min/mag/mip filters, per-axis wrap and anisotropy independently.
  Use the parameters defined in model files, with global defaults only filling in the missing ones.

* [x] **Support compressed textures**
  Load BC1 to BC7 (and ETC2/ASTC when the GPU supports them) from DDS and KTX2 files, including in models, with the same sRGB handling as other images.

* [ ] **Implement Cascaded Shadow Maps (or an alternative)**
  For directional lights, building on the shadow atlas.

* [ ] **Simplify the custom shader system**
  Mostly internal restructuring, with any user-facing changes made before the API is frozen.

### Release

* [ ] **Harmonize the API and clean up the code**
  Review names, conventions and consistency across all modules, as the API will be stable from this version onwards.

* [ ] **Rework the CMakeLists entirely**
  Including install rules, `find_package(r3d)` support and `R3D_VERSION_*` macros. This will also ease vcpkg integration ([#53](https://github.com/Bigfoot71/r3d/issues/53)).

* [ ] **Fix the remaining known bugs**
  Decal specular ([#300](https://github.com/Bigfoot71/r3d/issues/300)) and the macOS driver warning ([#311](https://github.com/Bigfoot71/r3d/issues/311)).

* [ ] **Add regression tests**
  Reference models for each supported format, rendered image comparisons, and a CI check for symbol conflicts with raylib.

* [ ] **Complete the documentation**
  Create the wiki pages, maybe a migration guide from v0.12, and see to define the compatibility policy.

*Note: This will be the first official R3D release, preceded by `1.0.0-beta1` once the API is frozen.*

## **Ideas (Not Planned Yet)**

* [ ] Add a GL 4.3 build option and implement clustered light culling.
* [ ] Improve support for shadow/transparency interaction (e.g., colored shadows).
* [ ] Add a lightmapping solution ([#60](https://github.com/Bigfoot71/r3d/issues/60)).
