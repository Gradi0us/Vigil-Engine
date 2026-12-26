#version 450
layout(binding=0) uniform sampler2D scene;
layout(binding=1) uniform sampler2D hud;
layout(location=0) out vec4 color;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 layer = texelFetch(hud,p,0);
    color = layer+texelFetch(scene,p,0)*(1.0-layer.a);
}
