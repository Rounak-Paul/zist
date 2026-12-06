# zist

## Build and run

Install CMake 3.20 or newer, a C/C++ toolchain, and the Vulkan SDK. Running Zist requires a Vulkan loader and driver, such as MoltenVK on macOS.

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
./bin/zist
```

On Windows, run `bin/zist.exe`. Causality is statically linked into the application.
