#include "../3.0.0/Block.hlsli"
#include "BlockChunkInfo.hlsli"

cbuffer HeapSlot : register(b0)
{
    // グループごとの露出面数のヒープスロット
    uint bakedFaceCountPerGroupHeapSlot;
};

cbuffer ChunkInfo : register(b1)
{
	// このチャンクの左下奥(x-,y-,z-)のブロックがワールドで言うと何個目にあるか
    int3 chunkOriginBlockWorldIndex;
	// ブロックサイズ (Constexprs::kBlockSize)
    float blockSize;
	// 各軸のブロック数 (Constexprs::kChunkBlockCount)
    uint3 chunkDim;
    // パディング
    uint _pad0;
};

cbuffer WVP : register(b2)
{
    float4x4 wvp;
}

struct Payload
{
    uint groupIndices[32];
};

groupshared Payload gPayload;
groupshared uint gVisibleCount;

// AABBの8頂点をwvpでクリップ空間に変換し、6平面すべてに対して「8頂点全部が外側」なら不可視と判定
bool AABBInFrustum(float3 localMin, float3 localMax)
{
    float3 corners[8] =
    {
        float3(localMin.x, localMin.y, localMin.z),
        float3(localMax.x, localMin.y, localMin.z),
        float3(localMin.x, localMax.y, localMin.z),
        float3(localMax.x, localMax.y, localMin.z),
        float3(localMin.x, localMin.y, localMax.z),
        float3(localMax.x, localMin.y, localMax.z),
        float3(localMin.x, localMax.y, localMax.z),
        float3(localMax.x, localMax.y, localMax.z),
    };

    int outLeft = 0, outRight = 0, outBottom = 0, outTop = 0, outNear = 0, outFar = 0;

    [unroll]
    for (int i = 0; i < 8; i++)
    {
        float4 clip = mul(float4(corners[i], 1.0f), wvp);
        if (clip.x < -clip.w)
            outLeft++;
        if (clip.x > clip.w)
            outRight++;
        if (clip.y < -clip.w)
            outBottom++;
        if (clip.y > clip.w)
            outTop++;
        if (clip.z < 0)
            outNear++;
        if (clip.z > clip.w)
            outFar++;
    }

    return !(outLeft == 8 || outRight == 8 || outBottom == 8 || outTop == 8 || outNear == 8 || outFar == 8);
}

[numthreads(32, 1, 1)]
void main(uint gtid : SV_GroupIndex, uint3 gid : SV_GroupID)
{
    if (gtid == 0)
    {
        gVisibleCount = 0;
    }
    GroupMemoryBarrierWithGroupSync();
    
    // このスレッドが担当するグループのインデックスを計算
    uint groupIndex = gid.x * 32 + gtid;

    // グループごとの露出面数リストを取得
    StructuredBuffer<uint> faceCountPerGroup = ResourceDescriptorHeap[bakedFaceCountPerGroupHeapSlot];
    // このグループに露出面があるかどうかを判定
    bool hasFaces = faceCountPerGroup[groupIndex] > 0;

    bool visible = false;
    // 露出しているなら
    if (hasFaces)
    {
        // 各軸のグループ数を計算
        uint3 groupDim = chunkDim / 2;
	    // このグループの左下奥(x-,y-,z-)のブロックがチャンク内のどこにあるかを計算
        uint3 groupOriginBlockChunkIndex;
        groupOriginBlockChunkIndex.x = (groupIndex % groupDim.x) * 2;
        groupOriginBlockChunkIndex.y = ((groupIndex / groupDim.x) % groupDim.y) * 2;
        groupOriginBlockChunkIndex.z = (groupIndex / (groupDim.x * groupDim.y)) * 2;
	    // このグループの左下奥(x-,y-,z-)のブロックがワールド内のどこにあるかを計算
        int3 groupOriginBlockWorldIndex = chunkOriginBlockWorldIndex + int3(groupOriginBlockChunkIndex);

        // 2x2x2ぶんの箱をワールド座標にする
        float3 groupMin = BlockToWorld(groupOriginBlockWorldIndex, blockSize);
        float3 groupMax = BlockToWorld(groupOriginBlockWorldIndex + 2, blockSize);

        // AABB判定
        visible = AABBInFrustum(groupMin, groupMax);
    }
    
    // 視界内なら
    if (visible)
    {
        uint slot;
        InterlockedAdd(gVisibleCount, 1, slot);
        gPayload.groupIndices[slot] = groupIndex;
    }
    GroupMemoryBarrierWithGroupSync();

    // 可視なグループ数だけメッシュをディスパッチ
    DispatchMesh(gVisibleCount, 1, 1, gPayload);
}
