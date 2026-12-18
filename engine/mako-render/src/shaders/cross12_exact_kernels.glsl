// Generated direct-fetch exact-ratio Cross12 kernels.
// One lane reconstructs p adjacent outputs (two 2x cells for 2x),
// reusing source rows and luminance taps without shared memory.
#if CROSS12_PHASE == 2
vec4 cross12Weights2(int phase) {
    if (phase == 0) return vec4(-2.343750000e-02, 2.265625000e-01, 8.671875000e-01, -7.031250000e-02);
    return vec4(-7.031250000e-02, 8.671875000e-01, 2.265625000e-01, -2.343750000e-02);
}
void cross12Pair2Cell(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = y / 2;
    int phaseY = y - cellY * 2;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights2(phaseY);
    const vec4 wx0 = vec4(-2.343750000e-02, 2.265625000e-01, 8.671875000e-01, -7.031250000e-02);
    const vec4 wx1 = vec4(-7.031250000e-02, 8.671875000e-01, 2.265625000e-01, -2.343750000e-02);
    int x0 = 4 * cell - 1;
    int sx0 = 2 * cell - 2;
    int phaseBase = phaseY * 2;

    { // output group 0
        vec3 base0 = vec3(0.0);
        float detail0 = 0.0;
        float center0 = 0.0;
        vec3 lo0 = vec3(0.0);
        vec3 hi0 = vec3(0.0);
        vec3 base1 = vec3(0.0);
        float detail1 = 0.0;
        float center1 = 0.0;
        vec3 lo1 = vec3(0.0);
        vec3 hi1 = vec3(0.0);
        vec3 base2 = vec3(0.0);
        float detail2 = 0.0;
        float center2 = 0.0;
        vec3 lo2 = vec3(0.0);
        vec3 hi2 = vec3(0.0);
        vec3 base3 = vec3(0.0);
        float detail3 = 0.0;
        float center3 = 0.0;
        vec3 lo3 = vec3(0.0);
        vec3 hi3 = vec3(0.0);
        { // source row 1
            int sy = by + (0);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            vec3 rc0 = c0 * wx1.x + c1 * wx1.y + c2 * wx1.z + c3 * wx1.w;
            base0 += rc0 * wy.y;
            center0 = l1;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 1) * 4 + 1]);
            lo0 = min(c1, c2);
            hi0 = max(c1, c2);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.y;
            center1 = l1;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 1]);
            lo1 = min(c1, c2);
            hi1 = max(c1, c2);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.y;
            center2 = l2;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 1]);
            lo2 = min(c2, c3);
            hi2 = max(c2, c3);
            vec3 rc3 = c1 * wx0.x + c2 * wx0.y + c3 * wx0.z + c4 * wx0.w;
            base3 += rc3 * wy.y;
            center3 = l2;
            detail3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), cross12PhaseWeights[(phaseBase + 0) * 4 + 1]);
            lo3 = min(c2, c3);
            hi3 = max(c2, c3);
        }
        { // source row 2
            int sy = by + (1);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            vec3 rc0 = c0 * wx1.x + c1 * wx1.y + c2 * wx1.z + c3 * wx1.w;
            base0 += rc0 * wy.z;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 1) * 4 + 2]);
            lo0 = min(lo0, min(c1, c2));
            hi0 = max(hi0, max(c1, c2));
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.z;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 2]);
            lo1 = min(lo1, min(c1, c2));
            hi1 = max(hi1, max(c1, c2));
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.z;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 2]);
            lo2 = min(lo2, min(c2, c3));
            hi2 = max(hi2, max(c2, c3));
            vec3 rc3 = c1 * wx0.x + c2 * wx0.y + c3 * wx0.z + c4 * wx0.w;
            base3 += rc3 * wy.z;
            detail3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), cross12PhaseWeights[(phaseBase + 0) * 4 + 2]);
            lo3 = min(lo3, min(c2, c3));
            hi3 = max(hi3, max(c2, c3));
        }
        { // source row 0
            int sy = by + (-1);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            vec3 rc0 = c1 * (wx1.x + wx1.y) + c2 * (wx1.z + wx1.w);
            base0 += rc0 * wy.x;
            detail0 += dot(vec2(l1, l2) - vec2(center0), vec2(cross12PhaseWeights[(phaseBase + 1) * 4 + 0].x + cross12PhaseWeights[(phaseBase + 1) * 4 + 0].y, cross12PhaseWeights[(phaseBase + 1) * 4 + 0].z + cross12PhaseWeights[(phaseBase + 1) * 4 + 0].w));
            vec3 rc1 = c1 * (wx0.x + wx0.y) + c2 * (wx0.z + wx0.w);
            base1 += rc1 * wy.x;
            detail1 += dot(vec2(l1, l2) - vec2(center1), vec2(cross12PhaseWeights[(phaseBase + 0) * 4 + 0].x + cross12PhaseWeights[(phaseBase + 0) * 4 + 0].y, cross12PhaseWeights[(phaseBase + 0) * 4 + 0].z + cross12PhaseWeights[(phaseBase + 0) * 4 + 0].w));
            vec3 rc2 = c2 * (wx1.x + wx1.y) + c3 * (wx1.z + wx1.w);
            base2 += rc2 * wy.x;
            detail2 += dot(vec2(l2, l3) - vec2(center2), vec2(cross12PhaseWeights[(phaseBase + 1) * 4 + 0].x + cross12PhaseWeights[(phaseBase + 1) * 4 + 0].y, cross12PhaseWeights[(phaseBase + 1) * 4 + 0].z + cross12PhaseWeights[(phaseBase + 1) * 4 + 0].w));
            vec3 rc3 = c2 * (wx0.x + wx0.y) + c3 * (wx0.z + wx0.w);
            base3 += rc3 * wy.x;
            detail3 += dot(vec2(l2, l3) - vec2(center3), vec2(cross12PhaseWeights[(phaseBase + 0) * 4 + 0].x + cross12PhaseWeights[(phaseBase + 0) * 4 + 0].y, cross12PhaseWeights[(phaseBase + 0) * 4 + 0].z + cross12PhaseWeights[(phaseBase + 0) * 4 + 0].w));
        }
        { // source row 3
            int sy = by + (2);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            vec3 rc0 = c1 * (wx1.x + wx1.y) + c2 * (wx1.z + wx1.w);
            base0 += rc0 * wy.w;
            detail0 += dot(vec2(l1, l2) - vec2(center0), vec2(cross12PhaseWeights[(phaseBase + 1) * 4 + 3].x + cross12PhaseWeights[(phaseBase + 1) * 4 + 3].y, cross12PhaseWeights[(phaseBase + 1) * 4 + 3].z + cross12PhaseWeights[(phaseBase + 1) * 4 + 3].w));
            vec3 rc1 = c1 * (wx0.x + wx0.y) + c2 * (wx0.z + wx0.w);
            base1 += rc1 * wy.w;
            detail1 += dot(vec2(l1, l2) - vec2(center1), vec2(cross12PhaseWeights[(phaseBase + 0) * 4 + 3].x + cross12PhaseWeights[(phaseBase + 0) * 4 + 3].y, cross12PhaseWeights[(phaseBase + 0) * 4 + 3].z + cross12PhaseWeights[(phaseBase + 0) * 4 + 3].w));
            vec3 rc2 = c2 * (wx1.x + wx1.y) + c3 * (wx1.z + wx1.w);
            base2 += rc2 * wy.w;
            detail2 += dot(vec2(l2, l3) - vec2(center2), vec2(cross12PhaseWeights[(phaseBase + 1) * 4 + 3].x + cross12PhaseWeights[(phaseBase + 1) * 4 + 3].y, cross12PhaseWeights[(phaseBase + 1) * 4 + 3].z + cross12PhaseWeights[(phaseBase + 1) * 4 + 3].w));
            vec3 rc3 = c2 * (wx0.x + wx0.y) + c3 * (wx0.z + wx0.w);
            base3 += rc3 * wy.w;
            detail3 += dot(vec2(l2, l3) - vec2(center3), vec2(cross12PhaseWeights[(phaseBase + 0) * 4 + 3].x + cross12PhaseWeights[(phaseBase + 0) * 4 + 3].y, cross12PhaseWeights[(phaseBase + 0) * 4 + 3].z + cross12PhaseWeights[(phaseBase + 0) * 4 + 3].w));
        }
        {
            int x = x0 + 0;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi0 - lo0) * 0.125;
                vec3 rgb = clamp(base0, lo0 - margin, hi0 + margin) +
                    clamp(vec3(detail0), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 1;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi1 - lo1) * 0.125;
                vec3 rgb = clamp(base1, lo1 - margin, hi1 + margin) +
                    clamp(vec3(detail1), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 2;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi2 - lo2) * 0.125;
                vec3 rgb = clamp(base2, lo2 - margin, hi2 + margin) +
                    clamp(vec3(detail2), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 3;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi3 - lo3) * 0.125;
                vec3 rgb = clamp(base3, lo3 - margin, hi3 + margin) +
                    clamp(vec3(detail3), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
    }

}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int y = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (y >= size.y) return;
    cross12Pair2Cell(cell, y, size, last);
}
#endif

#if CROSS12_PHASE == 4
vec4 cross12Weights4(int phase) {
    if (phase == 0) return vec4(-6.835937500e-03, 9.082031250e-02, 9.638671875e-01, -4.785156250e-02);
    if (phase == 1) return vec4(-4.394531250e-02, 3.896484375e-01, 7.275390625e-01, -7.324218750e-02);
    if (phase == 2) return vec4(-7.324218750e-02, 7.275390625e-01, 3.896484375e-01, -4.394531250e-02);
    return vec4(-4.785156250e-02, 9.638671875e-01, 9.082031250e-02, -6.835937500e-03);
}
void cross12Cell4(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = y / 4;
    int phaseY = y - cellY * 4;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights4(phaseY);
    const vec4 wx0 = vec4(-6.835937500e-03, 9.082031250e-02, 9.638671875e-01, -4.785156250e-02);
    const vec4 wx1 = vec4(-4.394531250e-02, 3.896484375e-01, 7.275390625e-01, -7.324218750e-02);
    const vec4 wx2 = vec4(-7.324218750e-02, 7.275390625e-01, 3.896484375e-01, -4.394531250e-02);
    const vec4 wx3 = vec4(-4.785156250e-02, 9.638671875e-01, 9.082031250e-02, -6.835937500e-03);
    int x0 = 4 * cell - 1;
    int sx0 = 3 * cell - 2;
    int phaseBase = phaseY * 4;

    { // output group 0
        vec3 base0 = vec3(0.0);
        float detail0 = 0.0;
        float center0 = 0.0;
        vec3 lo0 = vec3(0.0);
        vec3 hi0 = vec3(0.0);
        vec3 base1 = vec3(0.0);
        float detail1 = 0.0;
        float center1 = 0.0;
        vec3 lo1 = vec3(0.0);
        vec3 hi1 = vec3(0.0);
        vec3 base2 = vec3(0.0);
        float detail2 = 0.0;
        float center2 = 0.0;
        vec3 lo2 = vec3(0.0);
        vec3 hi2 = vec3(0.0);
        vec3 base3 = vec3(0.0);
        float detail3 = 0.0;
        float center3 = 0.0;
        vec3 lo3 = vec3(0.0);
        vec3 hi3 = vec3(0.0);
        { // source row 1
            int sy = by + (0);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            vec3 rc0 = c0 * wx3.x + c1 * wx3.y + c2 * wx3.z + c3 * wx3.w;
            base0 += rc0 * wy.y;
            center0 = l1;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 3) * 4 + 1]);
            lo0 = min(c1, c2);
            hi0 = max(c1, c2);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.y;
            center1 = l1;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 1]);
            lo1 = min(c1, c2);
            hi1 = max(c1, c2);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.y;
            center2 = l2;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 1]);
            lo2 = min(c2, c3);
            hi2 = max(c2, c3);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.y;
            center3 = l3;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 1]);
            lo3 = min(c3, c4);
            hi3 = max(c3, c4);
        }
        { // source row 2
            int sy = by + (1);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            vec3 rc0 = c0 * wx3.x + c1 * wx3.y + c2 * wx3.z + c3 * wx3.w;
            base0 += rc0 * wy.z;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 3) * 4 + 2]);
            lo0 = min(lo0, min(c1, c2));
            hi0 = max(hi0, max(c1, c2));
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.z;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 2]);
            lo1 = min(lo1, min(c1, c2));
            hi1 = max(hi1, max(c1, c2));
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.z;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 2]);
            lo2 = min(lo2, min(c2, c3));
            hi2 = max(hi2, max(c2, c3));
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.z;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 2]);
            lo3 = min(lo3, min(c3, c4));
            hi3 = max(hi3, max(c3, c4));
        }
        { // source row 0
            int sy = by + (-1);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            vec3 rc0 = c0 * wx3.x + c1 * wx3.y + c2 * wx3.z + c3 * wx3.w;
            base0 += rc0 * wy.x;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 3) * 4 + 0]);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.x;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 0]);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.x;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 0]);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.x;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 0]);
        }
        { // source row 3
            int sy = by + (2);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            vec3 rc0 = c0 * wx3.x + c1 * wx3.y + c2 * wx3.z + c3 * wx3.w;
            base0 += rc0 * wy.w;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 3) * 4 + 3]);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.w;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 3]);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.w;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 3]);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.w;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 3]);
        }
        {
            int x = x0 + 0;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi0 - lo0) * 0.125;
                vec3 rgb = clamp(base0, lo0 - margin, hi0 + margin) +
                    clamp(vec3(detail0), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 1;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi1 - lo1) * 0.125;
                vec3 rgb = clamp(base1, lo1 - margin, hi1 + margin) +
                    clamp(vec3(detail1), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 2;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi2 - lo2) * 0.125;
                vec3 rgb = clamp(base2, lo2 - margin, hi2 + margin) +
                    clamp(vec3(detail2), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 3;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi3 - lo3) * 0.125;
                vec3 rgb = clamp(base3, lo3 - margin, hi3 + margin) +
                    clamp(vec3(detail3), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
    }

}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int y = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (y >= size.y) return;
    cross12Cell4(cell, y, size, last);
}
#endif

#if CROSS12_PHASE == 5
vec4 cross12Weights5(int phase) {
    if (phase == 0) return vec4(-4.500000000e-03, 6.850000000e-02, 9.765000000e-01, -4.050000000e-02);
    if (phase == 1) return vec4(-3.150000000e-02, 2.895000000e-01, 8.155000000e-01, -7.350000000e-02);
    if (phase == 2) return vec4(-6.250000000e-02, 5.625000000e-01, 5.625000000e-01, -6.250000000e-02);
    if (phase == 3) return vec4(-7.350000000e-02, 8.155000000e-01, 2.895000000e-01, -3.150000000e-02);
    return vec4(-4.050000000e-02, 9.765000000e-01, 6.850000000e-02, -4.500000000e-03);
}
void cross12Cell5(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = y / 5;
    int phaseY = y - cellY * 5;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights5(phaseY);
    const vec4 wx0 = vec4(-4.500000000e-03, 6.850000000e-02, 9.765000000e-01, -4.050000000e-02);
    const vec4 wx1 = vec4(-3.150000000e-02, 2.895000000e-01, 8.155000000e-01, -7.350000000e-02);
    const vec4 wx2 = vec4(-6.250000000e-02, 5.625000000e-01, 5.625000000e-01, -6.250000000e-02);
    const vec4 wx3 = vec4(-7.350000000e-02, 8.155000000e-01, 2.895000000e-01, -3.150000000e-02);
    const vec4 wx4 = vec4(-4.050000000e-02, 9.765000000e-01, 6.850000000e-02, -4.500000000e-03);
    int x0 = 5 * cell - 1;
    int sx0 = 4 * cell - 2;
    int phaseBase = phaseY * 5;

    { // output group 0
        vec3 base0 = vec3(0.0);
        float detail0 = 0.0;
        float center0 = 0.0;
        vec3 lo0 = vec3(0.0);
        vec3 hi0 = vec3(0.0);
        vec3 base1 = vec3(0.0);
        float detail1 = 0.0;
        float center1 = 0.0;
        vec3 lo1 = vec3(0.0);
        vec3 hi1 = vec3(0.0);
        vec3 base2 = vec3(0.0);
        float detail2 = 0.0;
        float center2 = 0.0;
        vec3 lo2 = vec3(0.0);
        vec3 hi2 = vec3(0.0);
        vec3 base3 = vec3(0.0);
        float detail3 = 0.0;
        float center3 = 0.0;
        vec3 lo3 = vec3(0.0);
        vec3 hi3 = vec3(0.0);
        vec3 base4 = vec3(0.0);
        float detail4 = 0.0;
        float center4 = 0.0;
        vec3 lo4 = vec3(0.0);
        vec3 hi4 = vec3(0.0);
        { // source row 1
            int sy = by + (0);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            vec3 rc0 = c0 * wx4.x + c1 * wx4.y + c2 * wx4.z + c3 * wx4.w;
            base0 += rc0 * wy.y;
            center0 = l1;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 4) * 4 + 1]);
            lo0 = min(c1, c2);
            hi0 = max(c1, c2);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.y;
            center1 = l1;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 1]);
            lo1 = min(c1, c2);
            hi1 = max(c1, c2);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.y;
            center2 = l2;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 1]);
            lo2 = min(c2, c3);
            hi2 = max(c2, c3);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.y;
            center3 = l3;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 1]);
            lo3 = min(c3, c4);
            hi3 = max(c3, c4);
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.y;
            center4 = l4;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 1]);
            lo4 = min(c4, c5);
            hi4 = max(c4, c5);
        }
        { // source row 2
            int sy = by + (1);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            vec3 rc0 = c0 * wx4.x + c1 * wx4.y + c2 * wx4.z + c3 * wx4.w;
            base0 += rc0 * wy.z;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 4) * 4 + 2]);
            lo0 = min(lo0, min(c1, c2));
            hi0 = max(hi0, max(c1, c2));
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.z;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 2]);
            lo1 = min(lo1, min(c1, c2));
            hi1 = max(hi1, max(c1, c2));
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.z;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 2]);
            lo2 = min(lo2, min(c2, c3));
            hi2 = max(hi2, max(c2, c3));
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.z;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 2]);
            lo3 = min(lo3, min(c3, c4));
            hi3 = max(hi3, max(c3, c4));
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.z;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 2]);
            lo4 = min(lo4, min(c4, c5));
            hi4 = max(hi4, max(c4, c5));
        }
        { // source row 0
            int sy = by + (-1);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            vec3 rc0 = c0 * wx4.x + c1 * wx4.y + c2 * wx4.z + c3 * wx4.w;
            base0 += rc0 * wy.x;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 4) * 4 + 0]);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.x;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 0]);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.x;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 0]);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.x;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 0]);
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.x;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 0]);
        }
        { // source row 3
            int sy = by + (2);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            vec3 rc0 = c0 * wx4.x + c1 * wx4.y + c2 * wx4.z + c3 * wx4.w;
            base0 += rc0 * wy.w;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 4) * 4 + 3]);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.w;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 3]);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.w;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 3]);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.w;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 3]);
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.w;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 3]);
        }
        {
            int x = x0 + 0;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi0 - lo0) * 0.125;
                vec3 rgb = clamp(base0, lo0 - margin, hi0 + margin) +
                    clamp(vec3(detail0), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 1;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi1 - lo1) * 0.125;
                vec3 rgb = clamp(base1, lo1 - margin, hi1 + margin) +
                    clamp(vec3(detail1), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 2;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi2 - lo2) * 0.125;
                vec3 rgb = clamp(base2, lo2 - margin, hi2 + margin) +
                    clamp(vec3(detail2), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 3;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi3 - lo3) * 0.125;
                vec3 rgb = clamp(base3, lo3 - margin, hi3 + margin) +
                    clamp(vec3(detail3), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 4;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi4 - lo4) * 0.125;
                vec3 rgb = clamp(base4, lo4 - margin, hi4 + margin) +
                    clamp(vec3(detail4), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
    }

}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int y = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (y >= size.y) return;
    cross12Cell5(cell, y, size, last);
}
#endif

#if CROSS12_PHASE == 6
vec4 cross12Weights6(int phase) {
    if (phase == 0) return vec4(-3.182870370e-03, 5.468750000e-02, 9.835069444e-01, -3.501157407e-02);
    if (phase == 1) return vec4(-2.343750000e-02, 2.265625000e-01, 8.671875000e-01, -7.031250000e-02);
    if (phase == 2) return vec4(-5.063657407e-02, 4.470486111e-01, 6.744791667e-01, -7.089120370e-02);
    if (phase == 3) return vec4(-7.089120370e-02, 6.744791667e-01, 4.470486111e-01, -5.063657407e-02);
    if (phase == 4) return vec4(-7.031250000e-02, 8.671875000e-01, 2.265625000e-01, -2.343750000e-02);
    return vec4(-3.501157407e-02, 9.835069444e-01, 5.468750000e-02, -3.182870370e-03);
}
void cross12Cell6(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = y / 6;
    int phaseY = y - cellY * 6;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights6(phaseY);
    const vec4 wx0 = vec4(-3.182870370e-03, 5.468750000e-02, 9.835069444e-01, -3.501157407e-02);
    const vec4 wx1 = vec4(-2.343750000e-02, 2.265625000e-01, 8.671875000e-01, -7.031250000e-02);
    const vec4 wx2 = vec4(-5.063657407e-02, 4.470486111e-01, 6.744791667e-01, -7.089120370e-02);
    const vec4 wx3 = vec4(-7.089120370e-02, 6.744791667e-01, 4.470486111e-01, -5.063657407e-02);
    const vec4 wx4 = vec4(-7.031250000e-02, 8.671875000e-01, 2.265625000e-01, -2.343750000e-02);
    const vec4 wx5 = vec4(-3.501157407e-02, 9.835069444e-01, 5.468750000e-02, -3.182870370e-03);
    int x0 = 6 * cell - 1;
    int sx0 = 5 * cell - 2;
    int phaseBase = phaseY * 6;

    { // output group 0
        vec3 base0 = vec3(0.0);
        float detail0 = 0.0;
        float center0 = 0.0;
        vec3 lo0 = vec3(0.0);
        vec3 hi0 = vec3(0.0);
        vec3 base1 = vec3(0.0);
        float detail1 = 0.0;
        float center1 = 0.0;
        vec3 lo1 = vec3(0.0);
        vec3 hi1 = vec3(0.0);
        vec3 base2 = vec3(0.0);
        float detail2 = 0.0;
        float center2 = 0.0;
        vec3 lo2 = vec3(0.0);
        vec3 hi2 = vec3(0.0);
        vec3 base3 = vec3(0.0);
        float detail3 = 0.0;
        float center3 = 0.0;
        vec3 lo3 = vec3(0.0);
        vec3 hi3 = vec3(0.0);
        vec3 base4 = vec3(0.0);
        float detail4 = 0.0;
        float center4 = 0.0;
        vec3 lo4 = vec3(0.0);
        vec3 hi4 = vec3(0.0);
        vec3 base5 = vec3(0.0);
        float detail5 = 0.0;
        float center5 = 0.0;
        vec3 lo5 = vec3(0.0);
        vec3 hi5 = vec3(0.0);
        { // source row 1
            int sy = by + (0);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            vec3 c7 = cross12Fetch(sx0 + 7, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            float l7 = cross12Luma(c7);
            vec3 rc0 = c0 * wx5.x + c1 * wx5.y + c2 * wx5.z + c3 * wx5.w;
            base0 += rc0 * wy.y;
            center0 = l1;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 5) * 4 + 1]);
            lo0 = min(c1, c2);
            hi0 = max(c1, c2);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.y;
            center1 = l1;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 1]);
            lo1 = min(c1, c2);
            hi1 = max(c1, c2);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.y;
            center2 = l2;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 1]);
            lo2 = min(c2, c3);
            hi2 = max(c2, c3);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.y;
            center3 = l3;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 1]);
            lo3 = min(c3, c4);
            hi3 = max(c3, c4);
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.y;
            center4 = l4;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 1]);
            lo4 = min(c4, c5);
            hi4 = max(c4, c5);
            vec3 rc5 = c4 * wx4.x + c5 * wx4.y + c6 * wx4.z + c7 * wx4.w;
            base5 += rc5 * wy.y;
            center5 = l5;
            detail5 += dot(vec4(l4, l5, l6, l7) - vec4(center5), cross12PhaseWeights[(phaseBase + 4) * 4 + 1]);
            lo5 = min(c5, c6);
            hi5 = max(c5, c6);
        }
        { // source row 2
            int sy = by + (1);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            vec3 c7 = cross12Fetch(sx0 + 7, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            float l7 = cross12Luma(c7);
            vec3 rc0 = c0 * wx5.x + c1 * wx5.y + c2 * wx5.z + c3 * wx5.w;
            base0 += rc0 * wy.z;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 5) * 4 + 2]);
            lo0 = min(lo0, min(c1, c2));
            hi0 = max(hi0, max(c1, c2));
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.z;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 2]);
            lo1 = min(lo1, min(c1, c2));
            hi1 = max(hi1, max(c1, c2));
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.z;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 2]);
            lo2 = min(lo2, min(c2, c3));
            hi2 = max(hi2, max(c2, c3));
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.z;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 2]);
            lo3 = min(lo3, min(c3, c4));
            hi3 = max(hi3, max(c3, c4));
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.z;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 2]);
            lo4 = min(lo4, min(c4, c5));
            hi4 = max(hi4, max(c4, c5));
            vec3 rc5 = c4 * wx4.x + c5 * wx4.y + c6 * wx4.z + c7 * wx4.w;
            base5 += rc5 * wy.z;
            detail5 += dot(vec4(l4, l5, l6, l7) - vec4(center5), cross12PhaseWeights[(phaseBase + 4) * 4 + 2]);
            lo5 = min(lo5, min(c5, c6));
            hi5 = max(hi5, max(c5, c6));
        }
        { // source row 0
            int sy = by + (-1);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            vec3 c7 = cross12Fetch(sx0 + 7, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            float l7 = cross12Luma(c7);
            vec3 rc0 = c0 * wx5.x + c1 * wx5.y + c2 * wx5.z + c3 * wx5.w;
            base0 += rc0 * wy.x;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 5) * 4 + 0]);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.x;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 0]);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.x;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 0]);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.x;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 0]);
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.x;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 0]);
            vec3 rc5 = c4 * wx4.x + c5 * wx4.y + c6 * wx4.z + c7 * wx4.w;
            base5 += rc5 * wy.x;
            detail5 += dot(vec4(l4, l5, l6, l7) - vec4(center5), cross12PhaseWeights[(phaseBase + 4) * 4 + 0]);
        }
        { // source row 3
            int sy = by + (2);
            vec3 c0 = cross12Fetch(sx0 + 0, sy, last);
            vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
            vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
            vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
            vec3 c4 = cross12Fetch(sx0 + 4, sy, last);
            vec3 c5 = cross12Fetch(sx0 + 5, sy, last);
            vec3 c6 = cross12Fetch(sx0 + 6, sy, last);
            vec3 c7 = cross12Fetch(sx0 + 7, sy, last);
            float l0 = cross12Luma(c0);
            float l1 = cross12Luma(c1);
            float l2 = cross12Luma(c2);
            float l3 = cross12Luma(c3);
            float l4 = cross12Luma(c4);
            float l5 = cross12Luma(c5);
            float l6 = cross12Luma(c6);
            float l7 = cross12Luma(c7);
            vec3 rc0 = c0 * wx5.x + c1 * wx5.y + c2 * wx5.z + c3 * wx5.w;
            base0 += rc0 * wy.w;
            detail0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), cross12PhaseWeights[(phaseBase + 5) * 4 + 3]);
            vec3 rc1 = c0 * wx0.x + c1 * wx0.y + c2 * wx0.z + c3 * wx0.w;
            base1 += rc1 * wy.w;
            detail1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), cross12PhaseWeights[(phaseBase + 0) * 4 + 3]);
            vec3 rc2 = c1 * wx1.x + c2 * wx1.y + c3 * wx1.z + c4 * wx1.w;
            base2 += rc2 * wy.w;
            detail2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), cross12PhaseWeights[(phaseBase + 1) * 4 + 3]);
            vec3 rc3 = c2 * wx2.x + c3 * wx2.y + c4 * wx2.z + c5 * wx2.w;
            base3 += rc3 * wy.w;
            detail3 += dot(vec4(l2, l3, l4, l5) - vec4(center3), cross12PhaseWeights[(phaseBase + 2) * 4 + 3]);
            vec3 rc4 = c3 * wx3.x + c4 * wx3.y + c5 * wx3.z + c6 * wx3.w;
            base4 += rc4 * wy.w;
            detail4 += dot(vec4(l3, l4, l5, l6) - vec4(center4), cross12PhaseWeights[(phaseBase + 3) * 4 + 3]);
            vec3 rc5 = c4 * wx4.x + c5 * wx4.y + c6 * wx4.z + c7 * wx4.w;
            base5 += rc5 * wy.w;
            detail5 += dot(vec4(l4, l5, l6, l7) - vec4(center5), cross12PhaseWeights[(phaseBase + 4) * 4 + 3]);
        }
        {
            int x = x0 + 0;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi0 - lo0) * 0.125;
                vec3 rgb = clamp(base0, lo0 - margin, hi0 + margin) +
                    clamp(vec3(detail0), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 1;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi1 - lo1) * 0.125;
                vec3 rgb = clamp(base1, lo1 - margin, hi1 + margin) +
                    clamp(vec3(detail1), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 2;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi2 - lo2) * 0.125;
                vec3 rgb = clamp(base2, lo2 - margin, hi2 + margin) +
                    clamp(vec3(detail2), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 3;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi3 - lo3) * 0.125;
                vec3 rgb = clamp(base3, lo3 - margin, hi3 + margin) +
                    clamp(vec3(detail3), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 4;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi4 - lo4) * 0.125;
                vec3 rgb = clamp(base4, lo4 - margin, hi4 + margin) +
                    clamp(vec3(detail4), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
        {
            int x = x0 + 5;
            if (x >= 0 && x < size.x) {
                vec3 margin = (hi5 - lo5) * 0.125;
                vec3 rgb = clamp(base5, lo5 - margin, hi5 + margin) +
                    clamp(vec3(detail5), vec3(-0.05), vec3(0.05));
                imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
            }
        }
    }

}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int y = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (y >= size.y) return;
    cross12Cell6(cell, y, size, last);
}
#endif

