# CMake and Causality bootstrap

- `src/main.c` owns the Causality instance, opens a resizable native Zist window, and runs the event loop until it closes.
- `vendors/causality` is a pinned Git submodule with nested dependencies. Initialize it recursively before configuring.
- CMake builds one application with static vendored libraries and places it directly in `bin/` for every configuration. Causality uses the host Vulkan loader and driver at runtime.
- The macOS Release build produced only `bin/zist`. Core Graphics confirmed a visible 960-point-wide native window. Link inspection confirmed Vulkan is the only non-system dynamic library.
