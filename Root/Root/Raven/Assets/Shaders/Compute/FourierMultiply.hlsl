RWByteAddressBuffer dataValues : register(u0);
RWByteAddressBuffer kernelValues : register(u1);
RWByteAddressBuffer parameters : register(u2);
[numthreads(128,1,1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    uint i=parameters.Load(8)+thread.x;
    if(i>=parameters.Load(0)){return;}
    uint length=parameters.Load(4);
    float2 a=asfloat(dataValues.Load2(i*8));
    float2 b=asfloat(kernelValues.Load2((i%length)*8));
    dataValues.Store2(i*8,asuint(float2(a.x*b.x-a.y*b.y,a.x*b.y+a.y*b.x)));
}
