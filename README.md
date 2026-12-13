# zist

## Build and run

Zist targets macOS, Windows, and Linux. Install CMake 3.20 or newer and the build dependencies for your platform.

| Platform | Build dependencies | Run |
| --- | --- | --- |
| macOS | Xcode Command Line Tools and the LunarG Vulkan SDK with MoltenVK | `./bin/zist` |
| Windows | Visual Studio with Desktop development with C++, the LunarG Vulkan SDK, and the WebView2 SDK | `.\bin\zist.exe` |
| Linux | A C/C++ toolchain and the Vulkan, shaderc, glslang, SPIRV-Tools, X11, Wayland, and WebKitGTK development packages | `./bin/zist` |

On Ubuntu 24.04, install the Linux dependencies with:

```sh
sudo apt-get install build-essential cmake libvulkan-dev libshaderc-dev glslang-dev spirv-tools \
  xorg-dev libwayland-dev wayland-protocols libxkbcommon-dev libwebkit2gtk-4.1-dev
```

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

Causality is statically linked into the executable. Running Zist requires a Vulkan loader and driver with Vulkan 1.3 support.

The rich document editor uses the platform web engine. On Windows, set `CAUSALITY_WEBVIEW2_SDK_DIR` to the extracted WebView2 SDK and install the WebView2 Runtime on the machine running Zist. On Linux the WebKitGTK surface uses X11. Zist uses a continuous plain-text editor when the platform engine is unavailable. The editor page is embedded in the executable. To rebuild it after modifying its JavaScript or CSS, run `npm ci --prefix src/markdown_web` and `npm run build --prefix src/markdown_web`.

## Workflow editor

Run `zist` from a project directory, pass one as `zist [project-directory]`, or choose **Open folder** in Zist. Select a file in **Files** to open it in a central tab beside the pinned **Graph** tab. Click anywhere in a Markdown note and type. Formatting stays visible throughout the note, and Markdown markers appear on the lines you are editing. Use **Cmd-click** on macOS or **Ctrl-click** on Windows and Linux to follow a project link. The editor supports UTF-8 files up to 16 KiB, and larger text files open read-only with a preview up to 256 KiB.

Markdown renders aligned GFM tables, local images, links, lists, task checkboxes, and callouts. Click a rendered table cell to edit its Markdown source. Code blocks are editable in place and have their own line numbers, **Copy**, and **Wrap** controls. Long lines scroll inside the block by default. **Copy** keeps the code's indentation and omits the Markdown fences. Fenced code uses the declared language for syntax highlighting, including C, C++, Python, JavaScript, TypeScript, Rust, Go, shell, SQL, and shader languages. Unrecognized languages render as plain code. PNG, JPEG, GIF, and WebP images up to 1 MiB can be loaded from the current project.

Plain-text and source files have a line-number gutter, active-line highlighting, and a line and column display. Supported source files get syntax highlighting, bracket matching, and code folding where the language supports it. Use **Cmd+F** or **Ctrl+F** for Find and Replace, or click the line and column display to jump to a line. The **Wrap** control remembers its setting for each open file.

Create and edit Markdown in **Instructions** and **Skills**, then add saved documents to the graph. Zist stores those libraries under `.zist/instructions/` and `.zist/skills/` in the project.

Install Git and make sure `git` is on your `PATH` to use Source Control. Open **Source Control** in the Inspector, or press **Ctrl+Shift+G** (**Shift+Cmd+G** on macOS), to see changes, branches, remotes, stashes, history, and submodules. Stage files and commit from the pane; file and item menus provide actions such as diff, discard, and switch branch. A project outside a repository offers **Initialize** and **Clone**. Git commands show progress and report failures without blocking the editor. Wait for a running command or refresh to finish before starting another Git action.

The **Submodules** section shows each registered path, checked-out and recorded revisions, and whether its files have local changes. Use **Add submodule** to register another repository, **Initialize and update** to check out an uninitialized one, or **Update all** for a recursive checkout. Right-click a submodule to sync its URL, deinitialize it, or remove it. Click an initialized submodule to work in its repository; use **Back** to return to the parent, where you can stage and commit a changed gitlink. Zist confirms actions that discard work or remove saved state.

Add Markdown, Agent, and Concat nodes from the toolbar. Drag pins to wire them together, drag the canvas to pan, and scroll to zoom. **Fit** frames the entire graph. **Preview flow** animates through the current links and shows progress. The graph is editable for the current app session.
