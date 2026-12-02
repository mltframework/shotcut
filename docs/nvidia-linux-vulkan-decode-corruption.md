**That nailed it 100%!**

With the graphics clock locked during `ffmpeg -re` (`sudo nvidia-smi -lgc 3120,3120`), **both full-clip 511-frame runs were 100% bit-exact (0 diffs)**, compared to 5 corrupted frame spans per run right before locking the clock.

### Complete Root Cause Summary

This is an **NVIDIA Linux driver (`620.73.04`, GeForce RTX 4070) P-state / clock-transition bug during Vulkan HEVC decode (`VK_KHR_video_decode_h265`)**, not a bug in MLT or Shotcut. Every observation from our testing fits it cleanly:

- **Real-time paced HEVC decode without steady Vulkan rendering** (`ffmpeg -re`, `melt -consumer sdl2`, `multi` with `0.video_off=1`, Shotcut with `Old Video Output` or older `libplacebo` falling back to `rgba64`): idle gaps between frames allow the GPU to step down/up between P-states (`P0 ↔ P5/P8`), intermittently corrupting Vulkan HEVC decode output (garbled/blocking lower rows propagating until the next keyframe).
- **Locked clocks (`-lgc`) or unpaced full-speed decode** (`ffmpeg` without `-re`, `melt ... framemd5`, `melt ~/Documents/test.mlt`): GPU stays in a stable performance state → **0 diffs across all 511 frames**.
- **Active Vulkan display** (`melt -consumer placebo.sdl`, Shotcut with updated `libplacebo` enabling `VulkanPreview`): continuous Vulkan rendering/presentation avoids the P-state drop → clean playback.
- **H.264, software HEVC decode, Linux AMD GPUs, and Windows on the same RTX 4070**: unaffected.

### Takeaways & Clean State

- Both `mlt/` and `shotcut/` are clean with no leftover experimental edits (just rebuild/reinstall `mltplacebo` and `mltavformat` once if you still have the earlier test build installed in `Shotcut.app`).
- Keeping `libplacebo` updated (>= API 362) avoids the issue in Shotcut's default `LinearVulkan` preview by keeping playback on `VulkanPreview`.
- If you want to report this upstream to NVIDIA (for driver `620.73.04` on RTX 4070), you have a clean, minimal MLT-free reproducer: `ffmpeg -re -threads 1 -hwaccel vulkan -i <hevc.mp4> -pix_fmt yuv420p -f framemd5 -` fails non-deterministically against software decode unless clocks are locked with `nvidia-smi -lgc`.

```sh
# Check current P-state and clock limits
nvidia-smi --query-gpu=pstate,clocks.gr,clocks.max.gr,clocks.mem,clocks.max.mem --format=csv

# Lock graphics clocks near max so the GPU stays out of idle P-states
MAX_GR=$(nvidia-smi --query-gpu=clocks.max.gr --format=csv,noheader,nounits)
sudo nvidia-smi -lgc "$MAX_GR,$MAX_GR
nvidia-smi --query-gpu=pstate,clocks.gr,clocks.mem --format=csv,noheader
```

```sh
# Reset clock lock
sudo nvidia-smi -rgc
```
