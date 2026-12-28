RWBuffer<uint> dst : register(u0);
void store(uint id) {
    if (id >= 251) return;
    dst[id] = (id * 997u + 17u) ^ 0x51234567u;
    InterlockedOr(dst[251 + (id >> 5)], 1u << (id & 31));
}
float4 vs(uint id : SV_VertexID) : SV_Position {
    store(id);
    return float4(0,0,0,1);
}
[numthreads(64,1,1)]
void cs(uint3 id : SV_DispatchThreadID) {
    store(id.x);
}
