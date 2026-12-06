# zist

## Build and run

Zist targets macOS, Windows, and Linux. Install CMake 3.20 or newer and the build dependencies for your platform.

| Platform | Build dependencies | Run |
| --- | --- | --- |
| macOS | Xcode Command Line Tools and the LunarG Vulkan SDK with MoltenVK | `./bin/zist` |
| Windows | Visual Studio with Desktop development with C++ and the LunarG Vulkan SDK | `.\bin\zist.exe` |
| Linux | A C/C++ toolchain and the Vulkan, shaderc, glslang, SPIRV-Tools, X11, and Wayland development packages | `./bin/zist` |

On Ubuntu 24.04, install the Linux dependencies with:

```sh
sudo apt-get install build-essential cmake libvulkan-dev libshaderc-dev glslang-dev spirv-tools \
  xorg-dev libwayland-dev wayland-protocols libxkbcommon-dev
```

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

Causality is statically linked into the executable. Running Zist requires a Vulkan loader and driver with Vulkan 1.3 support.

## Workflow editor

Run `zist` from a project directory, pass one as `zist [project-directory]`, or choose **Open folder** in Zist. **Files** browses the project. Create and edit Markdown in **Instructions** and **Skills**, then add saved documents to the graph. Zist stores those libraries under `.zist/instructions/` and `.zist/skills/` in the project.

Add Markdown, Agent, and Concat nodes from the toolbar. Drag pins to wire them together, drag the canvas to pan, and scroll to zoom. **Fit** frames the entire graph. **Preview flow** animates through the current links and shows progress. The graph is editable for the current app session.
