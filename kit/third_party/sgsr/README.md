# Snapdragon Game Super Resolution 1

From [quic/snapdragon-gsr](https://github.com/quic/snapdragon-gsr) at
d926f074bcb9: `sgsr/v1/include/glsl/sgsr1_shader_mobile.frag` and the
repository's `LICENSE` (BSD-3-Clause, Copyright (c) 2023-2025 Qualcomm
Innovation Center, Inc.), as they were.

`host/gpu/vulkan/d3d9_vulkan.cpp` (kUpscalePixel) carries the shader as
Vulkan GLSL: the viewport in a push constant, the sampler in set 0, the
gather component a constant, no precision on constructors, RGBA mode only. Android APKs carry the licence
as `assets/sgsr-LICENSE.txt` (tools/build.py).
