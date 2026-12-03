#version 450

/* The frame on the screen (vkr.c, Switch swapchain): one triangle over the
 * whole swapchain image (crt.vert). The frame fills `rect` (its aspect kept,
 * black around it), through the gamma ramp when there is one (the NV2A's
 * ramp, fb_gamma.c: 256 texels, R/G/B looked up separately -- what the CPU
 * presenter's blit did), then the FPS overlay's corner blended on top: its
 * alpha is the box's darkening (0.75) and 1 for the white text. */
layout(set = 0, binding = 0) uniform sampler2D frame;
layout(set = 0, binding = 1) uniform sampler2D ramp;
layout(set = 0, binding = 2) uniform sampler2D overlay;

layout(push_constant) uniform PC {
    vec4 rect;          /* x, y, w, h in swapchain pixels */
    vec2 ov_size;       /* the overlay image, from the top-left corner */
    float gamma_on;
    float ov_on;
    float sharp;        /* RECOMP_PRESENT_SHARPEN: 0 = plain bilinear */
    float inv_gamma;    /* 1 / RECOMP_PRESENT_GAMMA: 1 = neutral */
    float bright;       /* RECOMP_PRESENT_BRIGHTNESS: 1 = neutral */
    float sat;          /* RECOMP_PRESENT_SATURATION: 1 = neutral */
} pc;

layout(location = 0) out vec4 o;

void main()
{
    vec2 p = gl_FragCoord.xy;
    vec2 uv = (p - pc.rect.xy) / pc.rect.zw;
    vec3 c = vec3(0.0);
    if (uv.x >= 0.0 && uv.y >= 0.0 && uv.x < 1.0 && uv.y < 1.0) {
        c = texture(frame, uv).rgb;
        if (pc.sharp > 0.0) {
            /* The 853x480 frame stretched 1.5x onto the 1280x720 screen is
             * soft under bilinear filtering: a light unsharp mask from the
             * four neighbours one source texel away, clamped to their range
             * so edges get no halos. */
            vec2 t = 1.0 / vec2(textureSize(frame, 0));
            vec3 n = texture(frame, uv + vec2(0.0, -t.y)).rgb;
            vec3 s = texture(frame, uv + vec2(0.0, t.y)).rgb;
            vec3 e = texture(frame, uv + vec2(t.x, 0.0)).rgb;
            vec3 w = texture(frame, uv + vec2(-t.x, 0.0)).rgb;
            vec3 lo = min(min(min(n, s), min(e, w)), c);
            vec3 hi = max(max(max(n, s), max(e, w)), c);
            c = clamp(c + pc.sharp * (4.0 * c - n - s - e - w) * 0.25, lo, hi);
        }
        if (pc.gamma_on > 0.5) {
            vec3 i = (floor(c * 255.0 + 0.5) + 0.5) / 256.0;
            c = vec3(texture(ramp, vec2(i.r, 0.5)).r,
                     texture(ramp, vec2(i.g, 0.5)).g,
                     texture(ramp, vec2(i.b, 0.5)).b);
        }
        /* The output lift (after the title's own ramp, before the overlay
         * so the FPS box keeps its look): a linear brightness factor, the
         * clamp to [0, 1], then pow(c, 1 / gamma) -- gamma > 1 raises the
         * midtones and shadows while 0 and 1 stay where they are, so
         * highlights do not clip. Both 1: skipped. */
        if (pc.bright != 1.0 || pc.inv_gamma != 1.0)
            c = pow(clamp(c * pc.bright, 0.0, 1.0), vec3(pc.inv_gamma));
        /* Saturation: away from (sat > 1) or toward (< 1) the pixel's own
         * Rec. 709 luma, which stays where it is; clamped, so a strong
         * colour saturates to its channel limit rather than wrapping. */
        if (pc.sat != 1.0) {
            float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
            c = clamp(mix(vec3(l), c, pc.sat), 0.0, 1.0);
        }
    }
    if (pc.ov_on > 0.5 && p.x < pc.ov_size.x && p.y < pc.ov_size.y) {
        vec4 v = texelFetch(overlay, ivec2(p), 0);
        c = mix(c, v.rgb, v.a);
    }
    o = vec4(c, 1.0);
}
