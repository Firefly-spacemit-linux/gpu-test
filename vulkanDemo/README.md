# Vulkan Triangle Demo - Optimized Version

This is an optimized version of the minimal Vulkan rotating-color triangle demo.

## Building

```bash
mkdir build
cd build
cmake ..
make -j
```

## Running

```bash
./gpu-vulkanTriangle
```

While running, the application will print FPS statistics to the console every 5 seconds:

```
150 frames in 5 seconds: 30.00 fps
298 frames in 5 seconds: 59.60 fps
...
```

## Dependencies

- Vulkan SDK
- glslangValidator (for shader compilation)

