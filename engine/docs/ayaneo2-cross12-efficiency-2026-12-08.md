# Ayaneo 2 Cross12 efficiency (2026-12-08)

Device: Ayaneo 2, AMD Radeon Graphics (RADV Rembrandt), Mesa 26.3.1, Bazzite, on AC power, 1280×800 -> 1920×1200 @ 1.5× RGBA8.

`mako-cli spatial-profile -u 50 -W 3000 -n 80 -p rgba8 --source controlled-00.rgba` with the fsr4-handheld `controlled-00` frame as the source. The source is restored before every sample, outside the timed region. Each configuration ran five times, interleaved with the others; the table shows the median, minimum and maximum of the five run medians.

| Configuration | Median GPU µs | Min | Max |
| --- | --: | --: | --: |
| cross12 copy fp32 | 695 | 648 | 701 |
| cross12 copy fp16 | 642 | 517 | 647 |
| cross12 direct fp32 | 616 | 599 | 619 |
| cross12 direct fp16 | 515 | 508 | 524 |
| cross12-smaa copy fp32 | 1111 | 1103 | 1135 |
| cross12-smaa copy fp16 | 1122 | 1118 | 1124 |
| cross12-smaa direct fp32 | 1099 | 1085 | 1104 |
| cross12-smaa direct fp16 | 990 | 986 | 1004 |
| mako copy fp32 | 1068 | 1064 | 1079 |
| mako copy fp16 | 931 | 925 | 1010 |
| mako direct fp32 | 896 | 893 | 905 |
| mako direct fp16 | 771 | 758 | 771 |
| cross12 direct fp16, `radv_disable_dcc_stores=true` | 492 | 478 | 511 |
| cross12-smaa direct fp16, `radv_disable_dcc_stores=true` | 1013 | 944 | 1044 |

These numbers replace the 2026-12-02 capture. That capture used a flat 0x80 source, and the profiler then fed each sample's output into the next sample on the copy path, so both effects hid content-dependent cost. On the same frame, the fused blend from that capture measured 1880 µs against 1444 µs for the separate blend pass at FP32 (five interleaved runs each), which is why this branch keeps the separate pass.

Gamescope session (vkcube, 1280×800 -> 1920×1200, `RADV_DEBUG=img`): the swapchain is B8G8R8A8_UNORM, so Cross12 takes the copy path there; the swapchain images carry DCC with 128-byte independent blocks, which RADV keeps compressed under image stores on GFX10.3, and `radv_disable_dcc_stores=true` selects a modifier without DCC. `RADV_DEBUG=nodcc` does not change the swapchain modifier.

Raw per-run data: [`ayaneo2-cross12-efficiency-2026-12-08.csv`](ayaneo2-cross12-efficiency-2026-12-08.csv).
