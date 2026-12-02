# Ayaneo 2 Cross12 efficiency (2026-12-02)

Device: Ayaneo 2, AMD Radeon Graphics (RADV Rembrandt), 1280×800 → 1920×1200 @ 1.5× RGBA8.

`mako-cli spatial-profile` with `-u 50 -W 3000 -n 80` unless noted.

| Configuration | Median GPU µs |
|---|---:|
| cross12 copy fp32 | 588.68 |
| cross12 copy fp16 | 607.14 |
| cross12 direct fp32 | 595.86 |
| cross12 direct fp16 | 526.68 |
| cross12-smaa copy fp32 (fused blend) | 1434.78 |
| cross12-smaa copy fp16 (fused blend) | 1486.72 |
| cross12-smaa direct fp32 | 1436.06 |
| cross12-smaa direct fp16 | 1513.78 |
| mako copy fp32 baseline | 988.60 |
| mako copy fp16 baseline | 880.20 |

`--compare-direct-output` for Cross12 FP32 reported identical pixels (0 differing bytes of 9 216 000).

Raw log: [`ayaneo2-cross12-efficiency-2026-12-02.txt`](ayaneo2-cross12-efficiency-2026-12-02.log).
