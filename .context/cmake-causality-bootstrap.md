# CMake and Causality bootstrap

- `src/main.c` owns the Causality instance, opens a resizable native Zist window, and runs the event loop until it closes.
- `vendors/stb` (stb_image, header only, SYSTEM include) is required too.
- `vendors/causality` is a pinned Git submodule with nested dependencies. Initialize it recursively before configuring.
- CMake builds one application with static vendored libraries and places it directly in `bin/` for every configuration. Causality uses the host Vulkan loader and driver at runtime.
- The macOS Release build produced only `bin/zist`. Core Graphics confirmed a visible 960-point-wide native window. Link inspection confirmed Vulkan is the only non-system dynamic library.
- Desktop targets are macOS, Windows, and Linux. `.github/workflows/build.yml` builds Release on all three and verifies a single file in `bin/`. Windows compiles Causality without DLL symbol attributes and keeps MSVC debug symbols in the build directory.
- Windows CI exposed a collision with the Win32 `near` macro and MSVC's opt-in requirement for C11 atomics. The Win32 precompiled header clears the macro. CMake compiles Causality's motion list source with atomics enabled and skips the shared precompiled header for that source because MSVC requires matching atomics flags.
- Tests (`ZIST_BUILD_TESTS`, default ON) compile with `C_EXTENSIONS NO` and `_POSIX_C_SOURCE`, which hides BSD/Darwin extensions such as `mkdtemp` on macOS. Use libuv equivalents (`uv_fs_mkdtemp`) instead of non-POSIX libc calls. Run them with `ctest` from `build/`.
