#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(binding=0) uniform sampler2D src;
layout(push_constant) uniform Settings { float gain; int linearSrc; int srgbDst; };

vec3 encode(vec3 x) {
    x = clamp(x, 0.0, 1.0);
    return mix(1.055 * pow(x, vec3(1.0/2.4)) - 0.055, 12.92*x, lessThanEqual(x, vec3(0.0031308)));
}
vec3 decode(vec3 x) {
    return mix(pow((x+0.055)/1.055, vec3(2.4)), x/12.92, lessThanEqual(x, vec3(0.04045)));
}
float luma(vec3 x) { return dot(x, vec3(0.2126, 0.7152, 0.0722)); }
void main() {
    vec2 stepUV = 1.0 / vec2(textureSize(src, 0));
    vec4 center = textureLod(src, uv, 0);
    vec3 c = linearSrc != 0 ? encode(center.rgb) : center.rgb;
    vec3 lo = c, hi = c;
    float y = luma(c), low = y, high = y, sum = 0;
    const vec2 dir[4] = vec2[4](vec2(-1,0),vec2(1,0),vec2(0,-1),vec2(0,1));
    for (int i=0; i<4; ++i) {
        vec3 p = textureLod(src, uv + dir[i]*stepUV, 0).rgb;
        if (linearSrc != 0) p = encode(p);
        lo = min(lo,p); hi = max(hi,p);
        float v = luma(p);
        sum += v; low = min(low,v); high = max(high,v);
    }
    float span = high-low;
    float weight = smoothstep(0.008,0.04,span) * (1.0-smoothstep(0.20,0.55,span));
    // Giao của ba khoảng cho phép giữ nguyên chênh lệch giữa các kênh.
    vec3 a = lo-c, b = hi-c;
    float delta = clamp(gain*weight*(y-0.25*sum), max(a.r,max(a.g,a.b)), min(b.r,min(b.g,b.b)));
    vec3 rgb = c+delta;
    color = vec4(srgbDst != 0 ? decode(rgb) : rgb, center.a);
}
