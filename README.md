# Vulkan 1.3 Engine Starter (vkguide-cpp)

A modern C++20 Vulkan 1.3 graphics engine starter project implementing the concepts from the **vkguide** tutorial series, featuring dynamic rendering, synchronization2, buffer device addresses, and compute-shader post/background effects.

---

## Features

- **Modern Vulkan 1.3 API**: Requires Vulkan 1.3 with complete removal of legacy objects.
- **Dynamic Rendering (`VK_KHR_dynamic_rendering`)**: Zero legacy render passes or framebuffers.
- **Advanced Synchronization (`synchronization2`)**: Modern submission info and pipeline barriers (`VkSubmitInfo2`, `vkQueueSubmit2`).
- **Buffer Device Address (`VK_EXT_buffer_reference`)**: Binds vertex and uniform buffers directly via GPU memory addresses in push constants.
- **Compute Shader Backgrounds**: Full-screen gradient or starfield/sky compute shaders generating backgrounds into an offscreen render target.
- **Offscreen HDR Rendering**: Renders scene into an `R16G16B16A16_SFLOAT` offscreen image and depth buffer, then blits to the swapchain.
- **GLB/glTF Model Loading**: Loads 3D meshes (e.g., Suzanne monkey and cubes) using **fastgltf** with a PBR metallic-roughness material system.
- **ImGui Debug Overlay**: Integrated immediate-mode GUI with Vulkan and SDL2 backends for real-time adjustments (background effects, render scale, transforms, FOV, sensitivity).
- **Triple-Buffering (`FRAME_OVERLAP = 3`)**: Asynchronous frame overlap with per-frame command buffers, fences, semaphores, and growable descriptor allocators.
- **Vulkan Memory Allocator (VMA)**: Efficient memory management for buffers and images.

---

## System Requirements & Dependencies

### System Dependencies

- **Vulkan SDK** (Runtime supporting Vulkan 1.3)
- **SDL2** development libraries
- **CMake** (3.12 or newer)
- **C++20** compatible compiler (GCC, Clang, MSVC)
- **glslangValidator** (must be available on your `PATH` or via `$VULKAN_SDK/Bin` for build-time shader compilation)

### Vendored Third-Party Libraries (`third_party/`)

- **VkBootstrap** : Instance, physical device, logical device, and swapchain helper
- **Vulkan Memory Allocator (VMA)** : GPU memory allocation
- **fastgltf** : Modern glTF 2.0 / GLB file parser
- **Dear ImGui** : Debug interface
- **GLM** : OpenGL Mathematics (with Vulkan 0..1 depth clip space)
- **fmt** : Formatting library
- **stb_image** : Texture and image loading

---

## Building & Running

### 1. Clone & Configure

Ensure you have submodules checked out if applicable, and configure with CMake:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
```

### 2. Build

```bash
cmake --build build
```

*(This automatically triggers shader compilation via `glslangValidator` and builds the `engine` executable inside `./bin`).*

### 3. Run

Run the engine **from the project root directory** so it can locate `./shaders/*.spv` and `./assets/basicmesh.glb`:

```bash
./bin/engine
```

---

## Controls

| Key / Mouse | Action |
| `W`, `A`, `S`, `D` | Move camera (First-person flight) |
| `Mouse Look` | Look around (Hold/release capture with `ESC`) |
| `ESC` | Toggle mouse capture / ImGui interaction mode |

---

## Project Structure

```
.
├── assets/               # 3D assets (e.g., basicmesh.glb)
├── shaders/              # GLSL compute and graphics shaders + precompiled .spv
├── src/                  # Core engine source code
│   ├── main.cpp          # Application entry point
│   ├── vk_engine.h/.cpp  # Main VulkanEngine class & render loop
│   ├── vk_types.h        # Shared structs, GPU data layouts, macros
│   ├── vk_initializers.h # Helper functions for Vulkan create-info structs
│   ├── vk_images.h/.cpp  # Image layout transitions & blitting
│   ├── vk_pipelines.h/.cpp # Pipeline builder & shader loader
│   ├── vk_descriptors.h  # Descriptor allocators & writers
│   ├── vk_loader.h/.cpp  # glTF mesh loading & scene graph
│   └── camera.h/.cpp     # First-person camera controller
└── third_party/          # Vendored dependency libraries
```

---

## License

Distributed under the **MIT License**. See `LICENSE.txt` for details.
