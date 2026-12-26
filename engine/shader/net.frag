#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(binding=0) uniform sampler2D src;
layout(push_constant) uniform Settings { float gain; int linearSrc; int srgbDst; int optics; };

vec3 encode(vec3 x) {
    x = clamp(x, 0.0, 1.0);
    return mix(1.055 * pow(x, vec3(1.0/2.4)) - 0.055, 12.92*x, lessThanEqual(x, vec3(0.0031308)));
}
vec3 decode(vec3 x) {
    return mix(pow((x+0.055)/1.055, vec3(2.4)), x/12.92, lessThanEqual(x, vec3(0.04045)));
}
float luma(vec3 x) { return dot(x, vec3(0.2126, 0.7152, 0.0722)); }
// Đổi pha nhẹ, giữ trọng số song tuyến trong [0,1] để không vượt bốn texel gần nhất.
vec2 lightUV(vec2 size) {
    vec2 p = uv*size - 0.5;
    vec2 f = fract(p);
    vec2 phase = mix(f, f*f*(3.0-2.0*f), 0.35);
    return uv+(phase-f)/size;
}
vec3 readColor(vec2 coord) {
    vec3 p = textureLod(src, coord, 0).rgb;
    return linearSrc != 0 ? encode(p) : p;
}
void main() {
    vec2 size = vec2(textureSize(src, 0));
    vec2 stepUV = 1.0 / size;
    vec2 at = optics == 3 ? lightUV(size) : uv;
    vec4 center = textureLod(src, at, 0);
    vec3 c = linearSrc != 0 ? encode(center.rgb) : center.rgb;
    vec3 lo = c, hi = c;
    float y = luma(c), low = y, high = y, sum = 0;
    const vec2 dir[4] = vec2[4](vec2(1,0),vec2(0,1),vec2(1,1),vec2(1,-1));
    vec3 along = vec3(0);
    float weights = 0, weakest = 1, strongest = 0;
    // Hai phía cùng pha với tâm. RCAS dùng lại hai trục đầu.
    int axes = optics == 5 ? 4 : (gain > 0 || optics == 4 ? 2 : 0);
    for (int i=0; i<axes; ++i) {
        vec3 p = readColor(at-dir[i]*stepUV);
        vec3 q = readColor(at+dir[i]*stepUV);
        lo = min(lo,min(p,q)); hi = max(hi,max(p,q));
        float u = luma(p), v = luma(q);
        if (i < 2) {
            sum += u; sum += v;
            low = min(low,min(u,v)); high = max(high,max(u,v));
        }
        if (optics >= 4) {
            float edge = abs(u-y)+abs(v-y);
            float w = 1.0/(0.015+edge);
            weakest = min(weakest,edge); strongest = max(strongest,edge);
            along += (p+q)*(0.5*w*w);
            weights += w*w;
        }
    }
    if (optics >= 4) {
        float strength = 0.42*smoothstep(0.02,0.3,strongest-weakest);
        c = clamp(mix(c,along/weights,strength),lo,hi);
        y = luma(c);
    }
    if (gain > 0) {
        float span = high-low;
        float weight = smoothstep(0.008,0.04,span) * (1.0-smoothstep(0.20,0.55,span));
        vec3 a = lo-c, b = hi-c;
        float delta = gain*weight*(y-0.25*sum);
        if (optics >= 3) delta *= 0.75;
        c += clamp(delta, max(a.r,max(a.g,a.b)), min(b.r,min(b.g,b.b)));
    }
    color = vec4(srgbDst != 0 ? decode(c) : c, center.a);
}
