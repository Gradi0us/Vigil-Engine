#version 450
// Dispatch emits position and optional attribute, instance-major.
layout(set=1,binding=32,std430) readonly buffer Positions { vec4 pos[]; };
#ifdef INDIRECT
layout(set=1,binding=33,std430) readonly buffer Args { uint vertices; };
#else
layout(push_constant) uniform Draw { uint vertices; };
#endif
// glslc -O -mfmt=c -DATTR_COUNT=N [-DINDIRECT] d3d_vs_replay.vert
#ifdef ATTRIBUTE
#define ATTR_COUNT 1
#endif
#ifndef ATTR_COUNT
#define ATTR_COUNT 0
#endif
#if ATTR_COUNT > 0
layout(location=1) out vec4 attr;
#endif
#if ATTR_COUNT > 1
layout(location=2) out vec4 attr2;
#endif
#if ATTR_COUNT > 2
layout(location=3) out vec4 attr3;
#endif
#if ATTR_COUNT > 3
layout(location=4) out vec4 attr4;
#endif
#if ATTR_COUNT > 4
layout(location=5) out vec4 attr5;
#endif
#if ATTR_COUNT > 5
layout(location=6) out vec4 attr6;
#endif
#if ATTR_COUNT > 6
layout(location=7) out vec4 attr7;
#endif
// SM5 arrayed stages consume the position register at location zero.
layout(location=0) out vec4 positionRegister;
void main() {
    uint id = uint(gl_InstanceIndex) * vertices + uint(gl_VertexIndex);
    uint base = id * (1u + ATTR_COUNT);
    gl_Position = pos[base];
    positionRegister = gl_Position;
#if ATTR_COUNT > 0
    attr = pos[base+1u];
#endif
#if ATTR_COUNT > 1
    attr2 = pos[base+2u];
#endif
#if ATTR_COUNT > 2
    attr3 = pos[base+3u];
#endif
#if ATTR_COUNT > 3
    attr4 = pos[base+4u];
#endif
#if ATTR_COUNT > 4
    attr5 = pos[base+5u];
#endif
#if ATTR_COUNT > 5
    attr6 = pos[base+6u];
#endif
#if ATTR_COUNT > 6
    attr7 = pos[base+7u];
#endif
    gl_PointSize = 1.0;
}
