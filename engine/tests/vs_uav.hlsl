RWStructuredBuffer<uint> result: register(u3);void main(uint v:SV_VertexID, uint i:SV_InstanceID) {result[i*4+v]=v+i*10;}
