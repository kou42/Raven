RWByteAddressBuffer dataValues : register(u0);
RWByteAddressBuffer parameters : register(u1);
groupshared float2 sharedValues[256];
[numthreads(128,1,1)]
void CSMain(uint3 group : SV_GroupID,uint3 thread : SV_GroupThreadID)
{
    uint count=parameters.Load(0);
    uint levels=parameters.Load(4);
    uint inverseTransform=parameters.Load(8);
    uint offset=(parameters.Load(12)+group.x)*count;
    uint lane=thread.x;
    for(uint i=lane;i<count;i+=128)
    {
        uint reversed=levels==0?0:reversebits(i)>>(32-levels);
        sharedValues[reversed]=asfloat(dataValues.Load2((offset+i)*8));
    }
    GroupMemoryBarrierWithGroupSync();
    float direction=inverseTransform==0?-1.:1.;
    for(uint width=2;width<=count;width*=2)
    {
        if(lane<count/2)
        {
            uint halfWidth=width/2;
            uint j=lane%halfWidth;
            uint even=(lane/halfWidth)*width+j;
            uint odd=even+halfWidth;
            float angle=direction*6.28318530718*(float(j)/float(width));
            float2 w=float2(cos(angle),sin(angle));
            float2 a=sharedValues[even];
            float2 b=sharedValues[odd];
            float2 product=float2(b.x*w.x-b.y*w.y,b.x*w.y+b.y*w.x);
            sharedValues[even]=a+product;
            sharedValues[odd]=a-product;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    float scale=inverseTransform==0?1.:1./float(count);
    for(uint i=lane;i<count;i+=128)
    {
        dataValues.Store2((offset+i)*8,asuint(sharedValues[i]*scale));
    }
}
