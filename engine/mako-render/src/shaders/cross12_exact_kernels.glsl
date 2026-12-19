// Generated direct-fetch exact-ratio Cross12 kernels.
// 2x: 4x2 output block per lane with compile-time table literals.
// 4:3/5:4/6:5: vertical-first rolling four-column window.
#if CROSS12_PHASE == 2
void cross12P2Block(int cell, int cellY, ivec2 size, ivec2 last) {
    int x0 = 4 * cell - 1;
    int sx0 = 2 * cell - 2;
    int y0 = 2 * cellY - 1;
    int sy0 = cellY - 2;
    if (x0 >= size.x)
        return;
    vec3 base0_0 = vec3(0.0);
    float detail0_0 = 0.0;
    float lap0_0 = 0.0;
    vec3 base0_1 = vec3(0.0);
    float detail0_1 = 0.0;
    float lap0_1 = 0.0;
    vec3 base0_2 = vec3(0.0);
    float detail0_2 = 0.0;
    float lap0_2 = 0.0;
    vec3 base0_3 = vec3(0.0);
    float detail0_3 = 0.0;
    float lap0_3 = 0.0;
    vec3 base1_0 = vec3(0.0);
    float detail1_0 = 0.0;
    float lap1_0 = 0.0;
    vec3 base1_1 = vec3(0.0);
    float detail1_1 = 0.0;
    float lap1_1 = 0.0;
    vec3 base1_2 = vec3(0.0);
    float detail1_2 = 0.0;
    float lap1_2 = 0.0;
    vec3 base1_3 = vec3(0.0);
    float detail1_3 = 0.0;
    float lap1_3 = 0.0;
    vec3 lo0 = vec3(0.0);
    vec3 hi0 = vec3(0.0);
    float center0 = 0.0;
    vec3 lo1 = vec3(0.0);
    vec3 hi1 = vec3(0.0);
    float center1 = 0.0;
    vec3 lo2 = vec3(0.0);
    vec3 hi2 = vec3(0.0);
    float center2 = 0.0;
    vec3 lo3 = vec3(0.0);
    vec3 hi3 = vec3(0.0);
    float center3 = 0.0;
    { // source row 1
        int sy = sy0 + 1;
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
        vec3 rc0 = c0 * -7.031250000e-02 + c1 * 8.671875000e-01 + c2 * 2.265625000e-01 + c3 * -2.343750000e-02;
        center0 = l1;
        base0_0 += rc0 * 8.671875000e-01;
        detail0_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-1.124291271e-01, 0.000000000e+00, 1.414814312e-02, -1.887940615e-02));
        lap0_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-1.406250000e-01, 4.687500000e-01, 3.125000000e-02, -4.687500000e-02));
        base1_0 += rc0 * 2.265625000e-01;
        detail1_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-1.309246290e-02, 0.000000000e+00, 2.907669172e-02, -8.169324137e-03));
        lap1_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-4.687500000e-02, 3.125000000e-02, -3.125000000e-02, -1.562500000e-02));
        lo0 = min(c1, c2);
        hi0 = max(c1, c2);
        vec3 rc1 = c0 * -2.343750000e-02 + c1 * 2.265625000e-01 + c2 * 8.671875000e-01 + c3 * -7.031250000e-02;
        center1 = l1;
        base0_1 += rc1 * 8.671875000e-01;
        detail0_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-2.775727585e-02, 0.000000000e+00, 2.494436502e-01, -9.954220057e-02));
        lap0_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-4.687500000e-02, 3.125000000e-02, 4.687500000e-01, -1.406250000e-01));
        base1_1 += rc1 * 2.265625000e-01;
        detail1_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-8.424780332e-03, 0.000000000e+00, 2.551680198e-03, -3.303274047e-03));
        lap1_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-1.562500000e-02, -3.125000000e-02, 3.125000000e-02, -4.687500000e-02));
        lo1 = min(c1, c2);
        hi1 = max(c1, c2);
        vec3 rc2 = c1 * -7.031250000e-02 + c2 * 8.671875000e-01 + c3 * 2.265625000e-01 + c4 * -2.343750000e-02;
        center2 = l2;
        base0_2 += rc2 * 8.671875000e-01;
        detail0_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-1.124291271e-01, 0.000000000e+00, 1.414814312e-02, -1.887940615e-02));
        lap0_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-1.406250000e-01, 4.687500000e-01, 3.125000000e-02, -4.687500000e-02));
        base1_2 += rc2 * 2.265625000e-01;
        detail1_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-1.309246290e-02, 0.000000000e+00, 2.907669172e-02, -8.169324137e-03));
        lap1_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-4.687500000e-02, 3.125000000e-02, -3.125000000e-02, -1.562500000e-02));
        lo2 = min(c2, c3);
        hi2 = max(c2, c3);
        vec3 rc3 = c1 * -2.343750000e-02 + c2 * 2.265625000e-01 + c3 * 8.671875000e-01 + c4 * -7.031250000e-02;
        center3 = l2;
        base0_3 += rc3 * 8.671875000e-01;
        detail0_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-2.775727585e-02, 0.000000000e+00, 2.494436502e-01, -9.954220057e-02));
        lap0_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-4.687500000e-02, 3.125000000e-02, 4.687500000e-01, -1.406250000e-01));
        base1_3 += rc3 * 2.265625000e-01;
        detail1_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-8.424780332e-03, 0.000000000e+00, 2.551680198e-03, -3.303274047e-03));
        lap1_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-1.562500000e-02, -3.125000000e-02, 3.125000000e-02, -4.687500000e-02));
        lo3 = min(c2, c3);
        hi3 = max(c2, c3);
    }
    { // source row 2
        int sy = sy0 + 2;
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
        vec3 rc0 = c0 * -7.031250000e-02 + c1 * 8.671875000e-01 + c2 * 2.265625000e-01 + c3 * -2.343750000e-02;
        base0_0 += rc0 * 2.265625000e-01;
        detail0_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-7.088074926e-03, 6.513602100e-03, -1.090279501e-02, -7.704041898e-03));
        lap0_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-4.687500000e-02, 3.125000000e-02, -3.125000000e-02, -1.562500000e-02));
        base1_0 += rc0 * 8.671875000e-01;
        detail1_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-9.641685337e-02, 2.532124221e-01, -1.890481636e-02, -2.514576539e-02));
        lap1_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-1.406250000e-01, 4.687500000e-01, 3.125000000e-02, -4.687500000e-02));
        lo0 = min(lo0, min(c1, c2));
        hi0 = max(hi0, max(c1, c2));
        vec3 rc1 = c0 * -2.343750000e-02 + c1 * 2.265625000e-01 + c2 * 8.671875000e-01 + c3 * -7.031250000e-02;
        base0_1 += rc1 * 2.265625000e-01;
        detail0_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-4.943225998e-03, 2.418750525e-02, -2.135844901e-02, -8.223582059e-03));
        lap0_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-1.562500000e-02, -3.125000000e-02, 3.125000000e-02, -4.687500000e-02));
        base1_1 += rc1 * 8.671875000e-01;
        detail1_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-2.011183277e-02, 1.676198840e-02, 2.298972756e-01, -1.113971546e-01));
        lap1_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-4.687500000e-02, 3.125000000e-02, 4.687500000e-01, -1.406250000e-01));
        lo1 = min(lo1, min(c1, c2));
        hi1 = max(hi1, max(c1, c2));
        vec3 rc2 = c1 * -7.031250000e-02 + c2 * 8.671875000e-01 + c3 * 2.265625000e-01 + c4 * -2.343750000e-02;
        base0_2 += rc2 * 2.265625000e-01;
        detail0_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-7.088074926e-03, 6.513602100e-03, -1.090279501e-02, -7.704041898e-03));
        lap0_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-4.687500000e-02, 3.125000000e-02, -3.125000000e-02, -1.562500000e-02));
        base1_2 += rc2 * 8.671875000e-01;
        detail1_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-9.641685337e-02, 2.532124221e-01, -1.890481636e-02, -2.514576539e-02));
        lap1_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-1.406250000e-01, 4.687500000e-01, 3.125000000e-02, -4.687500000e-02));
        lo2 = min(lo2, min(c2, c3));
        hi2 = max(hi2, max(c2, c3));
        vec3 rc3 = c1 * -2.343750000e-02 + c2 * 2.265625000e-01 + c3 * 8.671875000e-01 + c4 * -7.031250000e-02;
        base0_3 += rc3 * 2.265625000e-01;
        detail0_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-4.943225998e-03, 2.418750525e-02, -2.135844901e-02, -8.223582059e-03));
        lap0_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-1.562500000e-02, -3.125000000e-02, 3.125000000e-02, -4.687500000e-02));
        base1_3 += rc3 * 8.671875000e-01;
        detail1_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-2.011183277e-02, 1.676198840e-02, 2.298972756e-01, -1.113971546e-01));
        lap1_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-4.687500000e-02, 3.125000000e-02, 4.687500000e-01, -1.406250000e-01));
        lo3 = min(lo3, min(c2, c3));
        hi3 = max(hi3, max(c2, c3));
    }
    { // source row 0
        int sy = sy0 + 0;
        vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
        vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
        vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
        float l1 = cross12Luma(c1);
        float l2 = cross12Luma(c2);
        float l3 = cross12Luma(c3);
        vec3 rc0 = c1 * 7.968750000e-01 + c2 * 2.031250000e-01;
        base0_0 += rc0 * -7.031250000e-02;
        detail0_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-6.736429036e-02, -1.196212322e-02));
        lap0_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-1.406250000e-01, -4.687500000e-02));
        base1_0 += rc0 * -2.343750000e-02;
        detail1_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-8.638451807e-03, -8.541828021e-03));
        lap1_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-4.687500000e-02, -1.562500000e-02));
        vec3 rc1 = c1 * 2.031250000e-01 + c2 * 7.968750000e-01;
        base0_1 += rc1 * -7.031250000e-02;
        detail0_1 += dot(vec2(l1, l2) - vec2(center1), vec2(3.184099682e-03, -8.133026958e-02));
        lap0_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-4.687500000e-02, -1.406250000e-01));
        base1_1 += rc1 * -2.343750000e-02;
        detail1_1 += dot(vec2(l1, l2) - vec2(center1), vec2(1.738314051e-03, -1.859466359e-02));
        lap1_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-1.562500000e-02, -4.687500000e-02));
        vec3 rc2 = c2 * 7.968750000e-01 + c3 * 2.031250000e-01;
        base0_2 += rc2 * -7.031250000e-02;
        detail0_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-6.736429036e-02, -1.196212322e-02));
        lap0_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-1.406250000e-01, -4.687500000e-02));
        base1_2 += rc2 * -2.343750000e-02;
        detail1_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-8.638451807e-03, -8.541828021e-03));
        lap1_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-4.687500000e-02, -1.562500000e-02));
        vec3 rc3 = c2 * 2.031250000e-01 + c3 * 7.968750000e-01;
        base0_3 += rc3 * -7.031250000e-02;
        detail0_3 += dot(vec2(l2, l3) - vec2(center3), vec2(3.184099682e-03, -8.133026958e-02));
        lap0_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-4.687500000e-02, -1.406250000e-01));
        base1_3 += rc3 * -2.343750000e-02;
        detail1_3 += dot(vec2(l2, l3) - vec2(center3), vec2(1.738314051e-03, -1.859466359e-02));
        lap1_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-1.562500000e-02, -4.687500000e-02));
    }
    { // source row 3
        int sy = sy0 + 3;
        vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
        vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
        vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
        float l1 = cross12Luma(c1);
        float l2 = cross12Luma(c2);
        float l3 = cross12Luma(c3);
        vec3 rc0 = c1 * 7.968750000e-01 + c2 * 2.031250000e-01;
        base0_0 += rc0 * -2.343750000e-02;
        detail0_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-1.808466390e-02, 3.576844931e-03));
        lap0_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-4.687500000e-02, -1.562500000e-02));
        base1_0 += rc0 * -7.031250000e-02;
        detail1_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-8.285842836e-02, 3.602670040e-03));
        lap1_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-1.406250000e-01, -4.687500000e-02));
        vec3 rc1 = c1 * 2.031250000e-01 + c2 * 7.968750000e-01;
        base0_1 += rc1 * -2.343750000e-02;
        detail0_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-8.266348392e-03, -1.066053286e-02));
        lap0_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-1.562500000e-02, -4.687500000e-02));
        base1_1 += rc1 * -7.031250000e-02;
        detail1_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-1.153862476e-02, -6.851199269e-02));
        lap1_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-4.687500000e-02, -1.406250000e-01));
        vec3 rc2 = c2 * 7.968750000e-01 + c3 * 2.031250000e-01;
        base0_2 += rc2 * -2.343750000e-02;
        detail0_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-1.808466390e-02, 3.576844931e-03));
        lap0_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-4.687500000e-02, -1.562500000e-02));
        base1_2 += rc2 * -7.031250000e-02;
        detail1_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-8.285842836e-02, 3.602670040e-03));
        lap1_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-1.406250000e-01, -4.687500000e-02));
        vec3 rc3 = c2 * 2.031250000e-01 + c3 * 7.968750000e-01;
        base0_3 += rc3 * -2.343750000e-02;
        detail0_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-8.266348392e-03, -1.066053286e-02));
        lap0_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-1.562500000e-02, -4.687500000e-02));
        base1_3 += rc3 * -7.031250000e-02;
        detail1_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-1.153862476e-02, -6.851199269e-02));
        lap1_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-4.687500000e-02, -1.406250000e-01));
    }
    {
        int y = y0 + 0;
        if (y >= 0 && y < size.y) {
            {
                int x = x0 + 0;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi0 - lo0) * 0.125;
                    vec3 baseValue = clamp(base0_0, lo0 - margin, hi0 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_0 + cross12Sharpness * lap0_0), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo0 - halo, hi0 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 1;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi1 - lo1) * 0.125;
                    vec3 baseValue = clamp(base0_1, lo1 - margin, hi1 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_1 + cross12Sharpness * lap0_1), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo1 - halo, hi1 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 2;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi2 - lo2) * 0.125;
                    vec3 baseValue = clamp(base0_2, lo2 - margin, hi2 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_2 + cross12Sharpness * lap0_2), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo2 - halo, hi2 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 3;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi3 - lo3) * 0.125;
                    vec3 baseValue = clamp(base0_3, lo3 - margin, hi3 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_3 + cross12Sharpness * lap0_3), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo3 - halo, hi3 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
        }
    }
    {
        int y = y0 + 1;
        if (y >= 0 && y < size.y) {
            {
                int x = x0 + 0;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi0 - lo0) * 0.125;
                    vec3 baseValue = clamp(base1_0, lo0 - margin, hi0 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_0 + cross12Sharpness * lap1_0), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo0 - halo, hi0 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 1;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi1 - lo1) * 0.125;
                    vec3 baseValue = clamp(base1_1, lo1 - margin, hi1 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_1 + cross12Sharpness * lap1_1), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo1 - halo, hi1 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 2;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi2 - lo2) * 0.125;
                    vec3 baseValue = clamp(base1_2, lo2 - margin, hi2 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_2 + cross12Sharpness * lap1_2), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo2 - halo, hi2 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 3;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi3 - lo3) * 0.125;
                    vec3 baseValue = clamp(base1_3, lo3 - margin, hi3 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_3 + cross12Sharpness * lap1_3), vec3(-0.10), vec3(0.10));
                    vec3 halo = margin + vec3(0.02);
                    rgb = clamp(rgb, lo3 - halo, hi3 + halo);
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
        }
    }
}
void cross12P2BlockPlain(int cell, int cellY, ivec2 size, ivec2 last) {
    int x0 = 4 * cell - 1;
    int sx0 = 2 * cell - 2;
    int y0 = 2 * cellY - 1;
    int sy0 = cellY - 2;
    if (x0 >= size.x)
        return;
    vec3 base0_0 = vec3(0.0);
    float detail0_0 = 0.0;
    vec3 base0_1 = vec3(0.0);
    float detail0_1 = 0.0;
    vec3 base0_2 = vec3(0.0);
    float detail0_2 = 0.0;
    vec3 base0_3 = vec3(0.0);
    float detail0_3 = 0.0;
    vec3 base1_0 = vec3(0.0);
    float detail1_0 = 0.0;
    vec3 base1_1 = vec3(0.0);
    float detail1_1 = 0.0;
    vec3 base1_2 = vec3(0.0);
    float detail1_2 = 0.0;
    vec3 base1_3 = vec3(0.0);
    float detail1_3 = 0.0;
    vec3 lo0 = vec3(0.0);
    vec3 hi0 = vec3(0.0);
    float center0 = 0.0;
    vec3 lo1 = vec3(0.0);
    vec3 hi1 = vec3(0.0);
    float center1 = 0.0;
    vec3 lo2 = vec3(0.0);
    vec3 hi2 = vec3(0.0);
    float center2 = 0.0;
    vec3 lo3 = vec3(0.0);
    vec3 hi3 = vec3(0.0);
    float center3 = 0.0;
    { // source row 1
        int sy = sy0 + 1;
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
        vec3 rc0 = c0 * -7.031250000e-02 + c1 * 8.671875000e-01 + c2 * 2.265625000e-01 + c3 * -2.343750000e-02;
        center0 = l1;
        base0_0 += rc0 * 8.671875000e-01;
        detail0_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-1.124291271e-01, 0.000000000e+00, 1.414814312e-02, -1.887940615e-02));
        base1_0 += rc0 * 2.265625000e-01;
        detail1_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-1.309246290e-02, 0.000000000e+00, 2.907669172e-02, -8.169324137e-03));
        lo0 = min(c1, c2);
        hi0 = max(c1, c2);
        vec3 rc1 = c0 * -2.343750000e-02 + c1 * 2.265625000e-01 + c2 * 8.671875000e-01 + c3 * -7.031250000e-02;
        center1 = l1;
        base0_1 += rc1 * 8.671875000e-01;
        detail0_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-2.775727585e-02, 0.000000000e+00, 2.494436502e-01, -9.954220057e-02));
        base1_1 += rc1 * 2.265625000e-01;
        detail1_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-8.424780332e-03, 0.000000000e+00, 2.551680198e-03, -3.303274047e-03));
        lo1 = min(c1, c2);
        hi1 = max(c1, c2);
        vec3 rc2 = c1 * -7.031250000e-02 + c2 * 8.671875000e-01 + c3 * 2.265625000e-01 + c4 * -2.343750000e-02;
        center2 = l2;
        base0_2 += rc2 * 8.671875000e-01;
        detail0_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-1.124291271e-01, 0.000000000e+00, 1.414814312e-02, -1.887940615e-02));
        base1_2 += rc2 * 2.265625000e-01;
        detail1_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-1.309246290e-02, 0.000000000e+00, 2.907669172e-02, -8.169324137e-03));
        lo2 = min(c2, c3);
        hi2 = max(c2, c3);
        vec3 rc3 = c1 * -2.343750000e-02 + c2 * 2.265625000e-01 + c3 * 8.671875000e-01 + c4 * -7.031250000e-02;
        center3 = l2;
        base0_3 += rc3 * 8.671875000e-01;
        detail0_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-2.775727585e-02, 0.000000000e+00, 2.494436502e-01, -9.954220057e-02));
        base1_3 += rc3 * 2.265625000e-01;
        detail1_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-8.424780332e-03, 0.000000000e+00, 2.551680198e-03, -3.303274047e-03));
        lo3 = min(c2, c3);
        hi3 = max(c2, c3);
    }
    { // source row 2
        int sy = sy0 + 2;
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
        vec3 rc0 = c0 * -7.031250000e-02 + c1 * 8.671875000e-01 + c2 * 2.265625000e-01 + c3 * -2.343750000e-02;
        base0_0 += rc0 * 2.265625000e-01;
        detail0_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-7.088074926e-03, 6.513602100e-03, -1.090279501e-02, -7.704041898e-03));
        base1_0 += rc0 * 8.671875000e-01;
        detail1_0 += dot(vec4(l0, l1, l2, l3) - vec4(center0), vec4(-9.641685337e-02, 2.532124221e-01, -1.890481636e-02, -2.514576539e-02));
        lo0 = min(lo0, min(c1, c2));
        hi0 = max(hi0, max(c1, c2));
        vec3 rc1 = c0 * -2.343750000e-02 + c1 * 2.265625000e-01 + c2 * 8.671875000e-01 + c3 * -7.031250000e-02;
        base0_1 += rc1 * 2.265625000e-01;
        detail0_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-4.943225998e-03, 2.418750525e-02, -2.135844901e-02, -8.223582059e-03));
        base1_1 += rc1 * 8.671875000e-01;
        detail1_1 += dot(vec4(l0, l1, l2, l3) - vec4(center1), vec4(-2.011183277e-02, 1.676198840e-02, 2.298972756e-01, -1.113971546e-01));
        lo1 = min(lo1, min(c1, c2));
        hi1 = max(hi1, max(c1, c2));
        vec3 rc2 = c1 * -7.031250000e-02 + c2 * 8.671875000e-01 + c3 * 2.265625000e-01 + c4 * -2.343750000e-02;
        base0_2 += rc2 * 2.265625000e-01;
        detail0_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-7.088074926e-03, 6.513602100e-03, -1.090279501e-02, -7.704041898e-03));
        base1_2 += rc2 * 8.671875000e-01;
        detail1_2 += dot(vec4(l1, l2, l3, l4) - vec4(center2), vec4(-9.641685337e-02, 2.532124221e-01, -1.890481636e-02, -2.514576539e-02));
        lo2 = min(lo2, min(c2, c3));
        hi2 = max(hi2, max(c2, c3));
        vec3 rc3 = c1 * -2.343750000e-02 + c2 * 2.265625000e-01 + c3 * 8.671875000e-01 + c4 * -7.031250000e-02;
        base0_3 += rc3 * 2.265625000e-01;
        detail0_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-4.943225998e-03, 2.418750525e-02, -2.135844901e-02, -8.223582059e-03));
        base1_3 += rc3 * 8.671875000e-01;
        detail1_3 += dot(vec4(l1, l2, l3, l4) - vec4(center3), vec4(-2.011183277e-02, 1.676198840e-02, 2.298972756e-01, -1.113971546e-01));
        lo3 = min(lo3, min(c2, c3));
        hi3 = max(hi3, max(c2, c3));
    }
    { // source row 0
        int sy = sy0 + 0;
        vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
        vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
        vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
        float l1 = cross12Luma(c1);
        float l2 = cross12Luma(c2);
        float l3 = cross12Luma(c3);
        vec3 rc0 = c1 * 7.968750000e-01 + c2 * 2.031250000e-01;
        base0_0 += rc0 * -7.031250000e-02;
        detail0_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-6.736429036e-02, -1.196212322e-02));
        base1_0 += rc0 * -2.343750000e-02;
        detail1_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-8.638451807e-03, -8.541828021e-03));
        vec3 rc1 = c1 * 2.031250000e-01 + c2 * 7.968750000e-01;
        base0_1 += rc1 * -7.031250000e-02;
        detail0_1 += dot(vec2(l1, l2) - vec2(center1), vec2(3.184099682e-03, -8.133026958e-02));
        base1_1 += rc1 * -2.343750000e-02;
        detail1_1 += dot(vec2(l1, l2) - vec2(center1), vec2(1.738314051e-03, -1.859466359e-02));
        vec3 rc2 = c2 * 7.968750000e-01 + c3 * 2.031250000e-01;
        base0_2 += rc2 * -7.031250000e-02;
        detail0_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-6.736429036e-02, -1.196212322e-02));
        base1_2 += rc2 * -2.343750000e-02;
        detail1_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-8.638451807e-03, -8.541828021e-03));
        vec3 rc3 = c2 * 2.031250000e-01 + c3 * 7.968750000e-01;
        base0_3 += rc3 * -7.031250000e-02;
        detail0_3 += dot(vec2(l2, l3) - vec2(center3), vec2(3.184099682e-03, -8.133026958e-02));
        base1_3 += rc3 * -2.343750000e-02;
        detail1_3 += dot(vec2(l2, l3) - vec2(center3), vec2(1.738314051e-03, -1.859466359e-02));
    }
    { // source row 3
        int sy = sy0 + 3;
        vec3 c1 = cross12Fetch(sx0 + 1, sy, last);
        vec3 c2 = cross12Fetch(sx0 + 2, sy, last);
        vec3 c3 = cross12Fetch(sx0 + 3, sy, last);
        float l1 = cross12Luma(c1);
        float l2 = cross12Luma(c2);
        float l3 = cross12Luma(c3);
        vec3 rc0 = c1 * 7.968750000e-01 + c2 * 2.031250000e-01;
        base0_0 += rc0 * -2.343750000e-02;
        detail0_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-1.808466390e-02, 3.576844931e-03));
        base1_0 += rc0 * -7.031250000e-02;
        detail1_0 += dot(vec2(l1, l2) - vec2(center0), vec2(-8.285842836e-02, 3.602670040e-03));
        vec3 rc1 = c1 * 2.031250000e-01 + c2 * 7.968750000e-01;
        base0_1 += rc1 * -2.343750000e-02;
        detail0_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-8.266348392e-03, -1.066053286e-02));
        base1_1 += rc1 * -7.031250000e-02;
        detail1_1 += dot(vec2(l1, l2) - vec2(center1), vec2(-1.153862476e-02, -6.851199269e-02));
        vec3 rc2 = c2 * 7.968750000e-01 + c3 * 2.031250000e-01;
        base0_2 += rc2 * -2.343750000e-02;
        detail0_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-1.808466390e-02, 3.576844931e-03));
        base1_2 += rc2 * -7.031250000e-02;
        detail1_2 += dot(vec2(l2, l3) - vec2(center2), vec2(-8.285842836e-02, 3.602670040e-03));
        vec3 rc3 = c2 * 2.031250000e-01 + c3 * 7.968750000e-01;
        base0_3 += rc3 * -2.343750000e-02;
        detail0_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-8.266348392e-03, -1.066053286e-02));
        base1_3 += rc3 * -7.031250000e-02;
        detail1_3 += dot(vec2(l2, l3) - vec2(center3), vec2(-1.153862476e-02, -6.851199269e-02));
    }
    {
        int y = y0 + 0;
        if (y >= 0 && y < size.y) {
            {
                int x = x0 + 0;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi0 - lo0) * 0.125;
                    vec3 baseValue = clamp(base0_0, lo0 - margin, hi0 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_0), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 1;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi1 - lo1) * 0.125;
                    vec3 baseValue = clamp(base0_1, lo1 - margin, hi1 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_1), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 2;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi2 - lo2) * 0.125;
                    vec3 baseValue = clamp(base0_2, lo2 - margin, hi2 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_2), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 3;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi3 - lo3) * 0.125;
                    vec3 baseValue = clamp(base0_3, lo3 - margin, hi3 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail0_3), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
        }
    }
    {
        int y = y0 + 1;
        if (y >= 0 && y < size.y) {
            {
                int x = x0 + 0;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi0 - lo0) * 0.125;
                    vec3 baseValue = clamp(base1_0, lo0 - margin, hi0 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_0), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 1;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi1 - lo1) * 0.125;
                    vec3 baseValue = clamp(base1_1, lo1 - margin, hi1 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_1), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 2;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi2 - lo2) * 0.125;
                    vec3 baseValue = clamp(base1_2, lo2 - margin, hi2 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_2), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
            {
                int x = x0 + 3;
                if (x >= 0 && x < size.x) {
                    vec3 margin = (hi3 - lo3) * 0.125;
                    vec3 baseValue = clamp(base1_3, lo3 - margin, hi3 + margin);
                    vec3 rgb = baseValue + clamp(vec3(detail1_3), vec3(-0.05), vec3(0.05));
                    imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
                }
            }
        }
    }
}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int cellY = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (cross12Sharpness > 0.0) cross12P2Block(cell, cellY, size, last);
    else cross12P2BlockPlain(cell, cellY, size, last);
}
#endif

#if CROSS12_PHASE == 4
vec4 cross12Weights4(int phase) {
    if (phase == 0) return vec4(-6.835937500e-03, 9.082031250e-02, 9.638671875e-01, -4.785156250e-02);
    if (phase == 1) return vec4(-4.394531250e-02, 3.896484375e-01, 7.275390625e-01, -7.324218750e-02);
    if (phase == 2) return vec4(-7.324218750e-02, 7.275390625e-01, 3.896484375e-01, -4.394531250e-02);
    return vec4(-4.785156250e-02, 9.638671875e-01, 9.082031250e-02, -6.835937500e-03);
}
float cross12PhaseFrac4(int phase) {
    if (phase == 0) return 8.750000000e-01;
    if (phase == 1) return 6.250000000e-01;
    if (phase == 2) return 3.750000000e-01;
    return 1.250000000e-01;
}
void cross12Cell4(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = int(uint(y) / 4u);
    int phaseY = y - cellY * 4;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights4(phaseY);
    float ly = cross12PhaseFrac4(phaseY);
    const vec4 wx0 = vec4(-6.835937500e-03, 9.082031250e-02, 9.638671875e-01, -4.785156250e-02);
    const vec4 wx1 = vec4(-4.394531250e-02, 3.896484375e-01, 7.275390625e-01, -7.324218750e-02);
    const vec4 wx2 = vec4(-7.324218750e-02, 7.275390625e-01, 3.896484375e-01, -4.394531250e-02);
    const vec4 wx3 = vec4(-4.785156250e-02, 9.638671875e-01, 9.082031250e-02, -6.835937500e-03);
    int x0 = 4 * cell - 1;
    int sx0 = 3 * cell - 2;
    int phaseBase = phaseY * 4;
    vec3 v0 = vec3(0.0), v1 = vec3(0.0), v2 = vec3(0.0), v3 = vec3(0.0);
    vec4 l0 = vec4(0.0), l1 = vec4(0.0), l2 = vec4(0.0), l3 = vec4(0.0);
    vec3 mn0 = vec3(0.0), mn1 = vec3(0.0), mn2 = vec3(0.0), mn3 = vec3(0.0);
    vec3 mx0 = vec3(0.0), mx1 = vec3(0.0), mx2 = vec3(0.0), mx3 = vec3(0.0);
    { // column 0
        vec3 c0 = cross12Fetch(sx0 + 0, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 0, by, last);
        vec3 c2 = cross12Fetch(sx0 + 0, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 0, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 1
        vec3 c0 = cross12Fetch(sx0 + 1, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 1, by, last);
        vec3 c2 = cross12Fetch(sx0 + 1, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 1, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 2
        vec3 c0 = cross12Fetch(sx0 + 2, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 2, by, last);
        vec3 c2 = cross12Fetch(sx0 + 2, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 2, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 3
        vec3 c0 = cross12Fetch(sx0 + 3, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 3, by, last);
        vec3 c2 = cross12Fetch(sx0 + 3, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 3, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 0 phase 3
        int x = x0 + 0;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx3.x + v1 * wx3.y + v2 * wx3.z + v3 * wx3.w;
            float center = l1.y;
            int wi = (phaseBase + 3) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 1.250000000e-01), mix(d21, d22, 1.250000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    { // output 1 phase 0
        int x = x0 + 1;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx0.x + v1 * wx0.y + v2 * wx0.z + v3 * wx0.w;
            float center = l1.y;
            int wi = (phaseBase + 0) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 8.750000000e-01), mix(d21, d22, 8.750000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 4
        vec3 c0 = cross12Fetch(sx0 + 4, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 4, by, last);
        vec3 c2 = cross12Fetch(sx0 + 4, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 4, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 2 phase 1
        int x = x0 + 2;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx1.x + v1 * wx1.y + v2 * wx1.z + v3 * wx1.w;
            float center = l1.y;
            int wi = (phaseBase + 1) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 6.250000000e-01), mix(d21, d22, 6.250000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 5
        vec3 c0 = cross12Fetch(sx0 + 5, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 5, by, last);
        vec3 c2 = cross12Fetch(sx0 + 5, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 5, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 3 phase 2
        int x = x0 + 3;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx2.x + v1 * wx2.y + v2 * wx2.z + v3 * wx2.w;
            float center = l1.y;
            int wi = (phaseBase + 2) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 3.750000000e-01), mix(d21, d22, 3.750000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
}
void cross12Cell4Plain(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = int(uint(y) / 4u);
    int phaseY = y - cellY * 4;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights4(phaseY);
    float ly = cross12PhaseFrac4(phaseY);
    const vec4 wx0 = vec4(-6.835937500e-03, 9.082031250e-02, 9.638671875e-01, -4.785156250e-02);
    const vec4 wx1 = vec4(-4.394531250e-02, 3.896484375e-01, 7.275390625e-01, -7.324218750e-02);
    const vec4 wx2 = vec4(-7.324218750e-02, 7.275390625e-01, 3.896484375e-01, -4.394531250e-02);
    const vec4 wx3 = vec4(-4.785156250e-02, 9.638671875e-01, 9.082031250e-02, -6.835937500e-03);
    int x0 = 4 * cell - 1;
    int sx0 = 3 * cell - 2;
    int phaseBase = phaseY * 4;
    vec3 v0 = vec3(0.0), v1 = vec3(0.0), v2 = vec3(0.0), v3 = vec3(0.0);
    vec4 l0 = vec4(0.0), l1 = vec4(0.0), l2 = vec4(0.0), l3 = vec4(0.0);
    vec3 mn0 = vec3(0.0), mn1 = vec3(0.0), mn2 = vec3(0.0), mn3 = vec3(0.0);
    vec3 mx0 = vec3(0.0), mx1 = vec3(0.0), mx2 = vec3(0.0), mx3 = vec3(0.0);
    { // column 0
        vec3 c0 = cross12Fetch(sx0 + 0, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 0, by, last);
        vec3 c2 = cross12Fetch(sx0 + 0, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 0, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 1
        vec3 c0 = cross12Fetch(sx0 + 1, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 1, by, last);
        vec3 c2 = cross12Fetch(sx0 + 1, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 1, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 2
        vec3 c0 = cross12Fetch(sx0 + 2, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 2, by, last);
        vec3 c2 = cross12Fetch(sx0 + 2, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 2, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 3
        vec3 c0 = cross12Fetch(sx0 + 3, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 3, by, last);
        vec3 c2 = cross12Fetch(sx0 + 3, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 3, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 0 phase 3
        int x = x0 + 0;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx3.x + v1 * wx3.y + v2 * wx3.z + v3 * wx3.w;
            float center = l1.y;
            int wi = (phaseBase + 3) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    { // output 1 phase 0
        int x = x0 + 1;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx0.x + v1 * wx0.y + v2 * wx0.z + v3 * wx0.w;
            float center = l1.y;
            int wi = (phaseBase + 0) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 4
        vec3 c0 = cross12Fetch(sx0 + 4, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 4, by, last);
        vec3 c2 = cross12Fetch(sx0 + 4, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 4, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 2 phase 1
        int x = x0 + 2;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx1.x + v1 * wx1.y + v2 * wx1.z + v3 * wx1.w;
            float center = l1.y;
            int wi = (phaseBase + 1) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 5
        vec3 c0 = cross12Fetch(sx0 + 5, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 5, by, last);
        vec3 c2 = cross12Fetch(sx0 + 5, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 5, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 3 phase 2
        int x = x0 + 3;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx2.x + v1 * wx2.y + v2 * wx2.z + v3 * wx2.w;
            float center = l1.y;
            int wi = (phaseBase + 2) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int y = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (y >= size.y) return;
    if (cross12Sharpness > 0.0) cross12Cell4(cell, y, size, last);
    else cross12Cell4Plain(cell, y, size, last);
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
float cross12PhaseFrac5(int phase) {
    if (phase == 0) return 9.000000000e-01;
    if (phase == 1) return 7.000000000e-01;
    if (phase == 2) return 5.000000000e-01;
    if (phase == 3) return 3.000000000e-01;
    return 1.000000000e-01;
}
void cross12Cell5(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = int(uint(y) / 5u);
    int phaseY = y - cellY * 5;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights5(phaseY);
    float ly = cross12PhaseFrac5(phaseY);
    const vec4 wx0 = vec4(-4.500000000e-03, 6.850000000e-02, 9.765000000e-01, -4.050000000e-02);
    const vec4 wx1 = vec4(-3.150000000e-02, 2.895000000e-01, 8.155000000e-01, -7.350000000e-02);
    const vec4 wx2 = vec4(-6.250000000e-02, 5.625000000e-01, 5.625000000e-01, -6.250000000e-02);
    const vec4 wx3 = vec4(-7.350000000e-02, 8.155000000e-01, 2.895000000e-01, -3.150000000e-02);
    const vec4 wx4 = vec4(-4.050000000e-02, 9.765000000e-01, 6.850000000e-02, -4.500000000e-03);
    int x0 = 5 * cell - 1;
    int sx0 = 4 * cell - 2;
    int phaseBase = phaseY * 5;
    vec3 v0 = vec3(0.0), v1 = vec3(0.0), v2 = vec3(0.0), v3 = vec3(0.0);
    vec4 l0 = vec4(0.0), l1 = vec4(0.0), l2 = vec4(0.0), l3 = vec4(0.0);
    vec3 mn0 = vec3(0.0), mn1 = vec3(0.0), mn2 = vec3(0.0), mn3 = vec3(0.0);
    vec3 mx0 = vec3(0.0), mx1 = vec3(0.0), mx2 = vec3(0.0), mx3 = vec3(0.0);
    { // column 0
        vec3 c0 = cross12Fetch(sx0 + 0, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 0, by, last);
        vec3 c2 = cross12Fetch(sx0 + 0, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 0, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 1
        vec3 c0 = cross12Fetch(sx0 + 1, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 1, by, last);
        vec3 c2 = cross12Fetch(sx0 + 1, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 1, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 2
        vec3 c0 = cross12Fetch(sx0 + 2, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 2, by, last);
        vec3 c2 = cross12Fetch(sx0 + 2, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 2, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 3
        vec3 c0 = cross12Fetch(sx0 + 3, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 3, by, last);
        vec3 c2 = cross12Fetch(sx0 + 3, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 3, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 0 phase 4
        int x = x0 + 0;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx4.x + v1 * wx4.y + v2 * wx4.z + v3 * wx4.w;
            float center = l1.y;
            int wi = (phaseBase + 4) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 1.000000000e-01), mix(d21, d22, 1.000000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    { // output 1 phase 0
        int x = x0 + 1;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx0.x + v1 * wx0.y + v2 * wx0.z + v3 * wx0.w;
            float center = l1.y;
            int wi = (phaseBase + 0) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 9.000000000e-01), mix(d21, d22, 9.000000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 4
        vec3 c0 = cross12Fetch(sx0 + 4, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 4, by, last);
        vec3 c2 = cross12Fetch(sx0 + 4, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 4, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 2 phase 1
        int x = x0 + 2;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx1.x + v1 * wx1.y + v2 * wx1.z + v3 * wx1.w;
            float center = l1.y;
            int wi = (phaseBase + 1) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 7.000000000e-01), mix(d21, d22, 7.000000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 5
        vec3 c0 = cross12Fetch(sx0 + 5, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 5, by, last);
        vec3 c2 = cross12Fetch(sx0 + 5, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 5, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 3 phase 2
        int x = x0 + 3;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx2.x + v1 * wx2.y + v2 * wx2.z + v3 * wx2.w;
            float center = l1.y;
            int wi = (phaseBase + 2) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 5.000000000e-01), mix(d21, d22, 5.000000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 6
        vec3 c0 = cross12Fetch(sx0 + 6, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 6, by, last);
        vec3 c2 = cross12Fetch(sx0 + 6, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 6, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 4 phase 3
        int x = x0 + 4;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx3.x + v1 * wx3.y + v2 * wx3.z + v3 * wx3.w;
            float center = l1.y;
            int wi = (phaseBase + 3) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 3.000000000e-01), mix(d21, d22, 3.000000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
}
void cross12Cell5Plain(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = int(uint(y) / 5u);
    int phaseY = y - cellY * 5;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights5(phaseY);
    float ly = cross12PhaseFrac5(phaseY);
    const vec4 wx0 = vec4(-4.500000000e-03, 6.850000000e-02, 9.765000000e-01, -4.050000000e-02);
    const vec4 wx1 = vec4(-3.150000000e-02, 2.895000000e-01, 8.155000000e-01, -7.350000000e-02);
    const vec4 wx2 = vec4(-6.250000000e-02, 5.625000000e-01, 5.625000000e-01, -6.250000000e-02);
    const vec4 wx3 = vec4(-7.350000000e-02, 8.155000000e-01, 2.895000000e-01, -3.150000000e-02);
    const vec4 wx4 = vec4(-4.050000000e-02, 9.765000000e-01, 6.850000000e-02, -4.500000000e-03);
    int x0 = 5 * cell - 1;
    int sx0 = 4 * cell - 2;
    int phaseBase = phaseY * 5;
    vec3 v0 = vec3(0.0), v1 = vec3(0.0), v2 = vec3(0.0), v3 = vec3(0.0);
    vec4 l0 = vec4(0.0), l1 = vec4(0.0), l2 = vec4(0.0), l3 = vec4(0.0);
    vec3 mn0 = vec3(0.0), mn1 = vec3(0.0), mn2 = vec3(0.0), mn3 = vec3(0.0);
    vec3 mx0 = vec3(0.0), mx1 = vec3(0.0), mx2 = vec3(0.0), mx3 = vec3(0.0);
    { // column 0
        vec3 c0 = cross12Fetch(sx0 + 0, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 0, by, last);
        vec3 c2 = cross12Fetch(sx0 + 0, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 0, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 1
        vec3 c0 = cross12Fetch(sx0 + 1, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 1, by, last);
        vec3 c2 = cross12Fetch(sx0 + 1, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 1, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 2
        vec3 c0 = cross12Fetch(sx0 + 2, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 2, by, last);
        vec3 c2 = cross12Fetch(sx0 + 2, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 2, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 3
        vec3 c0 = cross12Fetch(sx0 + 3, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 3, by, last);
        vec3 c2 = cross12Fetch(sx0 + 3, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 3, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 0 phase 4
        int x = x0 + 0;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx4.x + v1 * wx4.y + v2 * wx4.z + v3 * wx4.w;
            float center = l1.y;
            int wi = (phaseBase + 4) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    { // output 1 phase 0
        int x = x0 + 1;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx0.x + v1 * wx0.y + v2 * wx0.z + v3 * wx0.w;
            float center = l1.y;
            int wi = (phaseBase + 0) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 4
        vec3 c0 = cross12Fetch(sx0 + 4, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 4, by, last);
        vec3 c2 = cross12Fetch(sx0 + 4, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 4, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 2 phase 1
        int x = x0 + 2;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx1.x + v1 * wx1.y + v2 * wx1.z + v3 * wx1.w;
            float center = l1.y;
            int wi = (phaseBase + 1) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 5
        vec3 c0 = cross12Fetch(sx0 + 5, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 5, by, last);
        vec3 c2 = cross12Fetch(sx0 + 5, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 5, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 3 phase 2
        int x = x0 + 3;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx2.x + v1 * wx2.y + v2 * wx2.z + v3 * wx2.w;
            float center = l1.y;
            int wi = (phaseBase + 2) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 6
        vec3 c0 = cross12Fetch(sx0 + 6, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 6, by, last);
        vec3 c2 = cross12Fetch(sx0 + 6, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 6, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 4 phase 3
        int x = x0 + 4;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx3.x + v1 * wx3.y + v2 * wx3.z + v3 * wx3.w;
            float center = l1.y;
            int wi = (phaseBase + 3) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int y = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (y >= size.y) return;
    if (cross12Sharpness > 0.0) cross12Cell5(cell, y, size, last);
    else cross12Cell5Plain(cell, y, size, last);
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
float cross12PhaseFrac6(int phase) {
    if (phase == 0) return 9.166666667e-01;
    if (phase == 1) return 7.500000000e-01;
    if (phase == 2) return 5.833333333e-01;
    if (phase == 3) return 4.166666667e-01;
    if (phase == 4) return 2.500000000e-01;
    return 8.333333333e-02;
}
void cross12Cell6(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = int(uint(y) / 6u);
    int phaseY = y - cellY * 6;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights6(phaseY);
    float ly = cross12PhaseFrac6(phaseY);
    const vec4 wx0 = vec4(-3.182870370e-03, 5.468750000e-02, 9.835069444e-01, -3.501157407e-02);
    const vec4 wx1 = vec4(-2.343750000e-02, 2.265625000e-01, 8.671875000e-01, -7.031250000e-02);
    const vec4 wx2 = vec4(-5.063657407e-02, 4.470486111e-01, 6.744791667e-01, -7.089120370e-02);
    const vec4 wx3 = vec4(-7.089120370e-02, 6.744791667e-01, 4.470486111e-01, -5.063657407e-02);
    const vec4 wx4 = vec4(-7.031250000e-02, 8.671875000e-01, 2.265625000e-01, -2.343750000e-02);
    const vec4 wx5 = vec4(-3.501157407e-02, 9.835069444e-01, 5.468750000e-02, -3.182870370e-03);
    int x0 = 6 * cell - 1;
    int sx0 = 5 * cell - 2;
    int phaseBase = phaseY * 6;
    vec3 v0 = vec3(0.0), v1 = vec3(0.0), v2 = vec3(0.0), v3 = vec3(0.0);
    vec4 l0 = vec4(0.0), l1 = vec4(0.0), l2 = vec4(0.0), l3 = vec4(0.0);
    vec3 mn0 = vec3(0.0), mn1 = vec3(0.0), mn2 = vec3(0.0), mn3 = vec3(0.0);
    vec3 mx0 = vec3(0.0), mx1 = vec3(0.0), mx2 = vec3(0.0), mx3 = vec3(0.0);
    { // column 0
        vec3 c0 = cross12Fetch(sx0 + 0, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 0, by, last);
        vec3 c2 = cross12Fetch(sx0 + 0, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 0, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 1
        vec3 c0 = cross12Fetch(sx0 + 1, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 1, by, last);
        vec3 c2 = cross12Fetch(sx0 + 1, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 1, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 2
        vec3 c0 = cross12Fetch(sx0 + 2, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 2, by, last);
        vec3 c2 = cross12Fetch(sx0 + 2, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 2, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 3
        vec3 c0 = cross12Fetch(sx0 + 3, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 3, by, last);
        vec3 c2 = cross12Fetch(sx0 + 3, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 3, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 0 phase 5
        int x = x0 + 0;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx5.x + v1 * wx5.y + v2 * wx5.z + v3 * wx5.w;
            float center = l1.y;
            int wi = (phaseBase + 5) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 8.333333333e-02), mix(d21, d22, 8.333333333e-02), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    { // output 1 phase 0
        int x = x0 + 1;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx0.x + v1 * wx0.y + v2 * wx0.z + v3 * wx0.w;
            float center = l1.y;
            int wi = (phaseBase + 0) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 9.166666667e-01), mix(d21, d22, 9.166666667e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 4
        vec3 c0 = cross12Fetch(sx0 + 4, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 4, by, last);
        vec3 c2 = cross12Fetch(sx0 + 4, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 4, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 2 phase 1
        int x = x0 + 2;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx1.x + v1 * wx1.y + v2 * wx1.z + v3 * wx1.w;
            float center = l1.y;
            int wi = (phaseBase + 1) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 7.500000000e-01), mix(d21, d22, 7.500000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 5
        vec3 c0 = cross12Fetch(sx0 + 5, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 5, by, last);
        vec3 c2 = cross12Fetch(sx0 + 5, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 5, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 3 phase 2
        int x = x0 + 3;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx2.x + v1 * wx2.y + v2 * wx2.z + v3 * wx2.w;
            float center = l1.y;
            int wi = (phaseBase + 2) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 5.833333333e-01), mix(d21, d22, 5.833333333e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 6
        vec3 c0 = cross12Fetch(sx0 + 6, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 6, by, last);
        vec3 c2 = cross12Fetch(sx0 + 6, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 6, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 4 phase 3
        int x = x0 + 4;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx3.x + v1 * wx3.y + v2 * wx3.z + v3 * wx3.w;
            float center = l1.y;
            int wi = (phaseBase + 3) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 4.166666667e-01), mix(d21, d22, 4.166666667e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 7
        vec3 c0 = cross12Fetch(sx0 + 7, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 7, by, last);
        vec3 c2 = cross12Fetch(sx0 + 7, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 7, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 5 phase 4
        int x = x0 + 5;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx4.x + v1 * wx4.y + v2 * wx4.z + v3 * wx4.w;
            float center = l1.y;
            int wi = (phaseBase + 4) * 4;
            float lap = 0.0;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            float d11 = l1.y - 0.25 * (l1.x + l1.z + l0.y + l2.y);
            float d12 = l2.y - 0.25 * (l2.x + l2.z + l1.y + l3.y);
            float d21 = l1.z - 0.25 * (l1.y + l1.w + l0.z + l2.z);
            float d22 = l2.z - 0.25 * (l2.y + l2.w + l1.z + l3.z);
            lap = mix(mix(d11, d12, 2.500000000e-01), mix(d21, d22, 2.500000000e-01), ly);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail + cross12Sharpness * lap), vec3(-0.10), vec3(0.10));
            vec3 halo = margin + vec3(0.02);
            rgb = clamp(rgb, lo - halo, hi + halo);
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
}
void cross12Cell6Plain(int cell, int y, ivec2 size, ivec2 last) {
    int cellY = int(uint(y) / 6u);
    int phaseY = y - cellY * 6;
    int by = y - cellY - 1;
    vec4 wy = cross12Weights6(phaseY);
    float ly = cross12PhaseFrac6(phaseY);
    const vec4 wx0 = vec4(-3.182870370e-03, 5.468750000e-02, 9.835069444e-01, -3.501157407e-02);
    const vec4 wx1 = vec4(-2.343750000e-02, 2.265625000e-01, 8.671875000e-01, -7.031250000e-02);
    const vec4 wx2 = vec4(-5.063657407e-02, 4.470486111e-01, 6.744791667e-01, -7.089120370e-02);
    const vec4 wx3 = vec4(-7.089120370e-02, 6.744791667e-01, 4.470486111e-01, -5.063657407e-02);
    const vec4 wx4 = vec4(-7.031250000e-02, 8.671875000e-01, 2.265625000e-01, -2.343750000e-02);
    const vec4 wx5 = vec4(-3.501157407e-02, 9.835069444e-01, 5.468750000e-02, -3.182870370e-03);
    int x0 = 6 * cell - 1;
    int sx0 = 5 * cell - 2;
    int phaseBase = phaseY * 6;
    vec3 v0 = vec3(0.0), v1 = vec3(0.0), v2 = vec3(0.0), v3 = vec3(0.0);
    vec4 l0 = vec4(0.0), l1 = vec4(0.0), l2 = vec4(0.0), l3 = vec4(0.0);
    vec3 mn0 = vec3(0.0), mn1 = vec3(0.0), mn2 = vec3(0.0), mn3 = vec3(0.0);
    vec3 mx0 = vec3(0.0), mx1 = vec3(0.0), mx2 = vec3(0.0), mx3 = vec3(0.0);
    { // column 0
        vec3 c0 = cross12Fetch(sx0 + 0, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 0, by, last);
        vec3 c2 = cross12Fetch(sx0 + 0, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 0, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 1
        vec3 c0 = cross12Fetch(sx0 + 1, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 1, by, last);
        vec3 c2 = cross12Fetch(sx0 + 1, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 1, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 2
        vec3 c0 = cross12Fetch(sx0 + 2, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 2, by, last);
        vec3 c2 = cross12Fetch(sx0 + 2, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 2, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    }
    { // column 3
        vec3 c0 = cross12Fetch(sx0 + 3, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 3, by, last);
        vec3 c2 = cross12Fetch(sx0 + 3, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 3, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 0 phase 5
        int x = x0 + 0;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx5.x + v1 * wx5.y + v2 * wx5.z + v3 * wx5.w;
            float center = l1.y;
            int wi = (phaseBase + 5) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    { // output 1 phase 0
        int x = x0 + 1;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx0.x + v1 * wx0.y + v2 * wx0.z + v3 * wx0.w;
            float center = l1.y;
            int wi = (phaseBase + 0) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 4
        vec3 c0 = cross12Fetch(sx0 + 4, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 4, by, last);
        vec3 c2 = cross12Fetch(sx0 + 4, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 4, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 2 phase 1
        int x = x0 + 2;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx1.x + v1 * wx1.y + v2 * wx1.z + v3 * wx1.w;
            float center = l1.y;
            int wi = (phaseBase + 1) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 5
        vec3 c0 = cross12Fetch(sx0 + 5, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 5, by, last);
        vec3 c2 = cross12Fetch(sx0 + 5, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 5, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 3 phase 2
        int x = x0 + 3;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx2.x + v1 * wx2.y + v2 * wx2.z + v3 * wx2.w;
            float center = l1.y;
            int wi = (phaseBase + 2) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 6
        vec3 c0 = cross12Fetch(sx0 + 6, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 6, by, last);
        vec3 c2 = cross12Fetch(sx0 + 6, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 6, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 4 phase 3
        int x = x0 + 4;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx3.x + v1 * wx3.y + v2 * wx3.z + v3 * wx3.w;
            float center = l1.y;
            int wi = (phaseBase + 3) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
    { // column 7
        vec3 c0 = cross12Fetch(sx0 + 7, by - 1, last);
        vec3 c1 = cross12Fetch(sx0 + 7, by, last);
        vec3 c2 = cross12Fetch(sx0 + 7, by + 1, last);
        vec3 c3 = cross12Fetch(sx0 + 7, by + 2, last);
        vec4 nl = vec4(cross12Luma(c0), cross12Luma(c1), cross12Luma(c2), cross12Luma(c3));
        vec3 nv = c0 * wy.x + c1 * wy.y + c2 * wy.z + c3 * wy.w;
        vec3 nmn = min(c1, c2);
        vec3 nmx = max(c1, c2);
        v0 = v1; v1 = v2; v2 = v3; v3 = nv;
        l0 = l1; l1 = l2; l2 = l3; l3 = nl;
        mn0 = mn1; mn1 = mn2; mn2 = mn3; mn3 = nmn;
        mx0 = mx1; mx1 = mx2; mx2 = mx3; mx3 = nmx;
    { // output 5 phase 4
        int x = x0 + 5;
        if (x >= 0 && x < size.x) {
            vec3 base = v0 * wx4.x + v1 * wx4.y + v2 * wx4.z + v3 * wx4.w;
            float center = l1.y;
            int wi = (phaseBase + 4) * 4;
            float detail = dot(vec4(l0.x, l1.x, l2.x, l3.x) - vec4(center), cross12PhaseWeights[wi]);
            detail += dot(vec4(l0.y, l1.y, l2.y, l3.y) - vec4(center), cross12PhaseWeights[wi + 1]);
            detail += dot(vec4(l0.z, l1.z, l2.z, l3.z) - vec4(center), cross12PhaseWeights[wi + 2]);
            detail += dot(vec4(l0.w, l1.w, l2.w, l3.w) - vec4(center), cross12PhaseWeights[wi + 3]);
            vec3 lo = min(mn1, mn2);
            vec3 hi = max(mx1, mx2);
            vec3 margin = (hi - lo) * 0.125;
            vec3 baseValue = clamp(base, lo - margin, hi + margin);
            vec3 rgb = baseValue + clamp(vec3(detail), vec3(-0.05), vec3(0.05));
            imageStore(outputImage, ivec2(x, y), vec4(rgb, 1.0));
        }
    }
    }
}
void cross12ExactKernel(ivec2 size, ivec2 last) {
    int cell = int(gl_WorkGroupID.x) * 8 + int(gl_LocalInvocationIndex % 8u);
    int y = int(gl_WorkGroupID.y) * 8 + int(gl_LocalInvocationIndex / 8u);
    if (y >= size.y) return;
    if (cross12Sharpness > 0.0) cross12Cell6(cell, y, size, last);
    else cross12Cell6Plain(cell, y, size, last);
}
#endif

