#version 330

// Whole-frame filter: harmonize the colors, then quantize them.
//
// 1. Grade: shadows lean toward the game's deep violet, highlights toward
//    the warm cream of the UI, a gentle S-curve for contrast and a little
//    more saturation, so art, code-drawn backdrop and effects sit in one
//    palette.
// 2. Quantize: each channel snaps to `levels` steps, with a 4x4 ordered
//    (Bayer) dither so gradients break into a pixel-art pattern instead of
//    bands. `cell` is the size of one dither pixel on screen, so the
//    pattern stays the size of a canvas pixel at any window size.

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform float strength;   // 0 = off, 1 = full filter
uniform float levels;     // steps per channel, e.g. 7
uniform float cell;       // dither pixel size in screen pixels
uniform float gray;       // 0 = color, 1 = drained to gray (a draw, a timeout)

out vec4 finalColor;

const vec3 LUMA = vec3(0.299, 0.587, 0.114);
const vec3 SHADOW_TINT = vec3(0.050, 0.020, 0.115);   // deep violet
const vec3 HIGHLIGHT_TINT = vec3(1.00, 0.96, 0.90);   // cream

float bayer4(vec2 p)
{
    const float m[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0,
                                  3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
    ivec2 i = ivec2(mod(p, 4.0));
    return (m[i.x + i.y * 4] + 0.5) / 16.0 - 0.5;   // -0.5 .. 0.5
}

void main()
{
    vec3 src = texture(texture0, fragTexCoord).rgb;
    vec3 c = src;

    float l = dot(c, LUMA);
    c += SHADOW_TINT * (1.0 - smoothstep(0.0, 0.45, l));            // lift shadows to violet
    c = mix(c, c * HIGHLIGHT_TINT, smoothstep(0.55, 1.0, l) * 0.5);  // warm the highlights
    c = mix(c, c * c * (3.0 - 2.0 * c), 0.20);                       // S-curve
    l = dot(c, LUMA);
    c = clamp(mix(vec3(l), c, 1.06), 0.0, 1.0);                      // saturation

    float d = bayer4(floor(gl_FragCoord.xy / cell));
    vec3 q = clamp(floor(c * (levels - 1.0) + 0.5 + d) / (levels - 1.0), 0.0, 1.0);

    vec3 f = mix(src, q, strength);
    float lf = dot(f, LUMA);
    f = mix(f, vec3(lf * 0.9) + vec3(0.0, 0.0, 0.02), gray);   // a cold, flat gray
    finalColor = vec4(f, 1.0);
}
