// 32^3 page table followed by 16^3 RGBA8 cells per populated page.
// An empty instance has no atlas. The historical stroke list is never traversed here.
if (StrokeCount <= 0.0) return float4(0,0,0,0);
float3 p = (Pos - GridOrigin) * StrokeCount;
int3 lo = (int3)floor(p);
float3 t = frac(p);
float4 value = 0;
[unroll] for (int i = 0; i < 8; ++i)
{
    int3 corner = int3(i & 1,(i >> 1) & 1,(i >> 2) & 1);
    int3 v = lo + corner;
    if (all(v >= 0) && all(v < 512))
    {
        int3 b = v >> 4;
        int idx = b.x + 32*b.y + 1024*b.z;
        int2 entry = (int2)round(StrokeData.Load(int3(idx&1023,idx>>10,0)).rg*255);
        int page = entry.x + 256*entry.y;
        if(page != 0)
        {
            int3 q = v & 15;
            int a = q.x + 16*q.y + 256*q.z;
            float3 w = lerp(1-t,t,(float3)corner);
            value += w.x*w.y*w.z * StrokeData.Load(int3(a&1023,32+4*(page-1)+(a>>10),0));
        }
    }
}
return value;
