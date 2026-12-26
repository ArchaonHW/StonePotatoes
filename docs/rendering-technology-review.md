# 2D/3D Rendering Technology Review

> Review date: 2026-12-15. Discussion: [Rendering roadmap: modern 2D and 3D techniques](https://github.com/ArchaonHW/StonePotatoes/discussions/81).

## Current project baseline

The renderer presents through a shared Vulkan context when Vulkan is available,
with a CPU-only OpenGL fallback. Its 2D path has atlas-backed sprites, stable
layer ordering, and animation. 3D includes a CPU-projected triangle path, an
opt-in flat metallic-roughness PBR slice, and an optional Vulkan indexed opaque
mesh pass with per-swapchain depth attachments and per-pixel Cook-Torrance
metallic-roughness lighting. Indexed draw calls accept affine model transforms;
PBR vertex normals use the inverse-transpose transform. CPU-only builds retain
the transformed flat triangle fallback. Renderer-owned mesh handles retain
persistent Vulkan vertex/index buffers and submit per-instance transform and
material data. Destroyed handles are invalidated immediately while buffer
reclamation is deferred until presentation completion or renderer shutdown, so
resource release avoids a device-wide idle wait. When the selected presentation
device exposes and enables `VK_KHR_dynamic_rendering`, both indexed meshes and
ImGui use dynamic rendering with explicit swapchain/depth image layout
transitions. Devices without that feature continue through the Vulkan 1.1
render-pass path. This capability-selected path does not claim a performance
improvement. The 2D path now culls fully offscreen projected sprites before
adding ImGui geometry, while retaining rotated and partially visible edge
sprites. The submission benchmark reports its visible sprite count with the
draw-data totals. 2D GPU instancing remains a follow-up opportunity.

## Decision proposal

### 3D first: depth-tested indexed mesh pass

The first pass uses vertex/index buffers and a depth attachment to correctly
resolve overlapping opaque meshes. Keep Vulkan handles internal and CPU-only
builds supported. Issue #206 implements this with the renderer's current
Vulkan 1.1 render-pass path, including per-image depth resources that follow
swapchain resize and shutdown.

Dynamic rendering is enabled when the selected presentation device exposes
`VK_KHR_dynamic_rendering` and reports the feature. The renderer records
explicit color/depth layout barriers and creates compatible mesh and ImGui
pipelines. The render-pass path remains available on devices without the
extension. Dynamic rendering is core in Vulkan 1.3, and the extension path
keeps the application's Vulkan 1.1 instance request compatible with older
devices. CI runs the renderer and resize smoke tests with the capability-selected
path, plus a forced render-pass smoke to retain direct coverage of the fallback.
[Khronos documents dynamic rendering as core Vulkan 1.3](https://docs.vulkan.org/refpages/latest/refpages/source/VK_KHR_dynamic_rendering.html).

The opaque indexed pass now supports position/normal vertices and a shared
scene-light uniform, with GGX distribution, Smith geometry, Schlick Fresnel,
direct light, and a small ambient term. Its demo contrasts a metallic surface
with a rough dielectric under the same light. Defer image-based lighting,
HDR tone mapping, glTF asset loading, mesh shaders, task shaders, and
device-generated commands until there is a representative scene and measured
need. The license-safe MMD-to-GLB path and prerequisites are tracked in
[`mmd-engine-integration.md`](mmd-engine-integration.md).

### 2D next: instanced atlas sprites

The next 2D scaling slice should retain the current atlas and public sprite API,
but upload per-sprite transform, UV rectangle, tint, and layer data as instance
records. Draw a shared indexed quad for each compatible batch and use instanced
draws; preserve stable layer order and keep the current OpenGL fallback.
Issue #210 adds `StonePotatoesSpriteSubmissionBenchmark` to report configurable
sprite counts, ImGui vertex/index/command counts, queue submission time, and
frame timing. Frame timing includes presentation/vsync and is intended for
same-machine comparisons, not CI thresholds. Use this baseline to justify an
instanced path and compare the same workload before and after. Add indirect multi-draw,
texture arrays, or KTX2/Basis Universal only if profiling shows the first
instanced path is insufficient.

### 3D next: measure retained mesh submission

Issue #218 adds `StonePotatoesIndexedMeshSubmissionBenchmark`, which alternates
the same indexed geometry and transforms through immediate and renderer-owned
retained mesh APIs. It reports per-mode CPU submission and frame p50/p95, plus
the estimated geometry payload accepted by the API. Run it on the same machine,
backend, instance count, and window configuration when comparing revisions.
Frame time includes presentation/vsync; these values are diagnostic and are
not CI performance thresholds. Both modes issue one logical indexed draw per
instance, so consider draw batching only if the benchmark shows material CPU
submission cost at representative scene sizes.
The Vulkan CI job also records a fixed Mesa software-driver run in its Actions
summary. This gives a repeatable reference environment, but it is not a proxy
for target hardware and is not used as a pass/fail performance threshold.

### Deferred options

| Technology | Potential value | Why it is deferred |
|---|---|---|
| Vulkan mesh/task shaders | Flexible GPU geometry generation and meshlet culling | Optional hardware/driver feature; Vulkan guidance warns it is not automatically faster than the traditional vertex pipeline. |
| GPU-generated indirect commands | Reduce CPU draw submission for large scenes | The project has no measured draw-call pressure or scene size to justify added synchronization and capability paths. |
| KTX2/Basis Universal | Compressed, transcodable texture distribution and streaming | Useful after image/asset loading is in scope; decoder choice needs a license, platform, and package-size review. |
| glTF 2.0 asset loader (MMD conversion target) | Standard runtime format for indexed meshes, materials, skinning, animation, and morph targets | Requires the indexed mesh, texture, skinning, and animation runtime first. MMD Tools is GPL-3.0-or-later and stays an optional external authoring tool; see [`mmd-engine-integration.md`](mmd-engine-integration.md). |
| Ray tracing | Specialized reflections, shadows, or GI | No current scene or performance target warrants an optional hardware path. |

## Legal and portability constraints

- Implement against published API/format contracts; do not copy tutorial or
  sample source into engine files.
- Do not add third-party runtime dependencies until the selected component,
  version, license, notices, supported platforms, and maintenance state have
  been reviewed. Update `THIRD_PARTY_NOTICES.md` when code is adopted.
- Query Vulkan features and limits. The core raster path must not require
  mesh-shader or ray-tracing support.
- Keep the headless installed C++ package independent of GLFW and Vulkan.
- Benchmark the Vulkan path against representative workloads before claiming a
  performance improvement; feature availability alone is not evidence of a
  speedup.

## References

- [Khronos Vulkan 1.4 specification](https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html)
- [Vulkan dynamic rendering tutorial](https://docs.vulkan.org/tutorial/latest/courses/18_Ray_tracing/01_Dynamic_rendering.html)
- [Vulkan depth buffering tutorial](https://docs.vulkan.org/tutorial/latest/07_Depth_buffering.html)
- [Vulkan instanced scene rendering](https://docs.vulkan.org/tutorial/latest/Building_a_Simple_Engine/Loading_Models/07_scene_rendering.html)
- [VK_EXT_mesh_shader feature proposal](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_mesh_shader.html)
- [KTX 2.0 specification](https://github.com/KhronosGroup/KTX-Specification/blob/main/ktxspec.adoc)
