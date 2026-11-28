


float3 BlockToWorld(int3 blockPos, float blockSize)
{
    return float3(blockPos) * blockSize;
}