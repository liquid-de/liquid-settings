#version 440
// Liquid glass material for in-window toolbar pills.
// Ported from liquid-glass-kwin-effect/src/shaders/glass.frag (GPLv3): same squircle SDF,
// lens bezel refraction, chromatic aberration, saturation, tint and specular rim. Extended
// with up to eight shapes per draw, a soft "scroll edge" fade of the content under the
// toolbar strip, a contact shadow, and the rounded window corner mask.
// All lengths are device pixels; y grows downwards and texture v grows downwards too (QRhi).

layout(location = 0) in vec2 vertex;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform Buf {
    mat4 mvp;
    vec4 texSizeDpr;
    vec4 winRect;
    vec4 params0;
    vec4 params1;
    vec4 tint;
    vec4 windowBg;
    vec4 edge;
    vec4 boxes[8];
    vec4 boxParams[8];
} ubuf;

layout(binding = 1) uniform sampler2D texUnit;

float sdSquircleBox(vec2 p, vec2 halfSize, float r, float n)
{
    vec2 q = abs(p) - halfSize + vec2(r);
    vec2 m = max(q, 0.0) / max(r, 1e-3);
    float corner = r * pow(pow(m.x, n) + pow(m.y, n), 1.0 / n);
    return corner + min(max(q.x, q.y), 0.0) - r;
}

float sdRoundBox(vec2 p, vec2 halfSize, float r)
{
    vec2 q = abs(p) - halfSize + vec2(r);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

vec2 texSize() { return ubuf.texSizeDpr.xy; }

vec3 sampleAt(vec2 p)
{
    vec2 c = clamp(p, vec2(0.5), texSize() - vec2(0.5));
    return texture(texUnit, c / texSize()).rgb;
}

vec3 sampleSoft(vec2 p, float r)
{
    if (r <= 0.01) {
        return sampleAt(p);
    }
    vec3 c = sampleAt(p) * 2.0;
    c += sampleAt(p + vec2( r,  r));
    c += sampleAt(p + vec2(-r,  r));
    c += sampleAt(p + vec2( r, -r));
    c += sampleAt(p + vec2(-r, -r));
    return c / 6.0;
}

vec3 sampleBlur9(vec2 p, float r)
{
    if (r <= 0.01) {
        return sampleAt(p);
    }
    vec3 c = sampleAt(p) * 4.0;
    c += sampleAt(p + vec2( r, 0.0)) * 2.0;
    c += sampleAt(p + vec2(-r, 0.0)) * 2.0;
    c += sampleAt(p + vec2(0.0,  r)) * 2.0;
    c += sampleAt(p + vec2(0.0, -r)) * 2.0;
    c += sampleAt(p + vec2( r,  r));
    c += sampleAt(p + vec2(-r,  r));
    c += sampleAt(p + vec2( r, -r));
    c += sampleAt(p + vec2(-r, -r));
    return c / 16.0;
}

float boxSdf(int i, vec2 p)
{
    return sdSquircleBox(p - ubuf.boxes[i].xy, ubuf.boxes[i].zw, ubuf.boxParams[i].x, ubuf.params0.y);
}

void main()
{
    vec2 p = vertex;
    float squircle = ubuf.params0.y;
    float bezel = ubuf.params0.z;
    float refraction = ubuf.params0.w;
    float aberration = ubuf.params1.x;
    float blurRadius = ubuf.params1.y;
    float saturation = ubuf.params1.z;
    float highlight = ubuf.params1.w;

    // Window corner mask (the strip touches the window's rounded top-right corner).
    vec2 wc = ubuf.winRect.xy + ubuf.winRect.zw * 0.5;
    float dWin = sdRoundBox(p - wc, ubuf.winRect.zw * 0.5, ubuf.params0.x);
    float winCoverage = clamp(0.5 - dWin, 0.0, 1.0);
    if (winCoverage <= 0.0) {
        fragColor = vec4(0.0);
        return;
    }

    // Scroll-edge effect: content under the strip is softly blurred and faded into the
    // window background towards the top edge.
    float stripH = max(ubuf.edge.z, 1.0);
    float fadeT = clamp(1.0 - p.y / stripH, 0.0, 1.0);
    float fade = ubuf.edge.x * smoothstep(0.0, 1.0, fadeT);
    vec3 base = sampleBlur9(p, ubuf.edge.y * (0.35 + 0.65 * fadeT));
    base = mix(base, ubuf.windowBg.rgb, fade);

    // Nearest glass shape.
    int count = int(ubuf.texSizeDpr.w);
    float d = 1e6;
    int idx = -1;
    for (int i = 0; i < 8; ++i) {
        if (i >= count) {
            break;
        }
        float di = boxSdf(i, p);
        if (di < d) {
            d = di;
            idx = i;
        }
    }

    vec3 col = base;
    if (idx >= 0) {
        // Soft contact shadow just outside the pill.
        float dark = ubuf.edge.w;
        float shadow = (d > 0.0) ? exp(-d / (3.0 * ubuf.texSizeDpr.z)) * (0.10 + 0.10 * dark) : 0.0;
        col *= 1.0 - shadow;

        float coverage = clamp(0.5 - d, 0.0, 1.0);
        if (coverage > 0.0) {
            const float e = 0.75;
            vec2 grad = vec2(boxSdf(idx, p + vec2(e, 0.0)) - boxSdf(idx, p - vec2(e, 0.0)),
                             boxSdf(idx, p + vec2(0.0, e)) - boxSdf(idx, p - vec2(0.0, e)));
            vec2 n = length(grad) > 1e-4 ? normalize(grad) : vec2(0.0);

            float t = max(-d, 0.0);
            float x = clamp(1.0 - t / max(bezel, 1.0), 0.0, 1.0);
            float lens = 1.0 - sqrt(max(1.0 - x * x, 0.0));
            float offset = refraction * lens;

            vec2 dir = -n;
            vec3 g;
            g.r = sampleSoft(p + dir * offset * (1.0 + aberration), blurRadius).r;
            g.g = sampleSoft(p + dir * offset, blurRadius).g;
            g.b = sampleSoft(p + dir * offset * (1.0 - aberration), blurRadius).b;

            float luma = dot(g, vec3(0.2126, 0.7152, 0.0722));
            g = mix(vec3(luma), g, saturation);
            float lift = ubuf.boxParams[idx].y;
            g = mix(g, ubuf.tint.rgb, clamp(ubuf.tint.a + lift, 0.0, 1.0));

            vec2 lightDir = normalize(vec2(-0.6, -1.0));
            float rimFalloff = exp(-t / max(bezel * 0.07, 0.5));
            float facing = 0.35 + 0.65 * pow(max(dot(n, lightDir), 0.0), 2.0)
                         + 0.3 * pow(max(dot(n, -lightDir), 0.0), 2.0);
            float stroke = 1.0 - smoothstep(0.0, 1.0, t);
            float rim = clamp(highlight * (facing * rimFalloff * 0.6 + stroke * 0.35), 0.0, 1.0);
            g = mix(g, vec3(1.0), rim);
            g = mix(g, vec3(1.0), highlight * 0.03 * lens);

            // Specular sheen across the upper half and a faint caustic glow along the
            // bottom inner edge, like light passing through a glass capsule.
            vec4 box = ubuf.boxes[idx];
            float ly = (p.y - box.y) / max(box.w, 1.0); // -1 top .. 1 bottom
            float sheen = (1.0 - smoothstep(-1.0, 0.15, ly)) * 0.08;
            float caustic = smoothstep(0.55, 0.95, ly) * x * 0.05;
            g = mix(g, vec3(1.0), clamp(highlight * (sheen + caustic), 0.0, 1.0));

            col = mix(col, clamp(g, 0.0, 1.0), coverage);
        }
    }

    fragColor = vec4(col * winCoverage, winCoverage);
}
