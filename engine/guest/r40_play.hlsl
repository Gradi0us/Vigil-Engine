struct V { float4 clip:SV_Position; float4 tint:COLOR; };
V vs(float2 p:POSITION,float4 color:COLOR) {
    V v;
    v.clip=float4(p*float2(2.0/960,-2.0/540)+float2(-1,1),0,1);
    v.tint=color;
    return v;
}
float4 ps(V v):SV_Target { return v.tint; }
