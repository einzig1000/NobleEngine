#include "../3.0.0/Block.hlsli"
#include "../4.4.1/BlockChunkInfo.hlsli"

// 描く物1個分の情報(VoxelDrawList::Rowと同じ並び)
struct DrawRow
{
    // 描く物の左下奥(x-,y-,z-)のボクセルがワールドで言うと何個目にあるか
    int3 originBlockWorldIndex;
    // 1ボクセルの大きさ
    float blockSize;
    // 面数・オフセットの表のうち、自分の区画の先頭
    uint regionBase;
    // ページ番号一覧のうち、自分の分の先頭
    uint pageListOffset;
    // 保有ページ数
    uint pageCount;
    // パディング
    uint _pad0;
};

cbuffer HeapSlot : register(b0)
{
    // 描画表のヒープスロット
    uint drawTableHeapSlot;
    // グループごとの面数とオフセット(全部の描く物で共有)のヒープスロット
    uint bakedFaceGroupInfoHeapSlot;
};

cbuffer ChunkInfo : register(b1)
{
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
    // 描画表の何行目か
    uint drawIndex;
    uint groupIndices[32];
};

// 面数に使うビット数(1グループは最大48面)
static const uint kFaceCountBits = 6;

groupshared Payload gPayload;
groupshared uint gVisibleCount;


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
        // 描画表の何行目かをMSに渡す
        gPayload.drawIndex = gid.y;
    }
    GroupMemoryBarrierWithGroupSync();
    
    // この行の描く物の情報を取得
    StructuredBuffer<DrawRow> drawTable = ResourceDescriptorHeap[drawTableHeapSlot];
    DrawRow row = drawTable[gid.y];
    
    // このスレッドが担当するグループのインデックスを計算
    uint groupIndex = gid.x * 32 + gtid;
    
    // グループごとの面数とオフセットを取得
    StructuredBuffer<uint> groupInfo = ResourceDescriptorHeap[bakedFaceGroupInfoHeapSlot];
    // このグループに露出面があるかどうかを判定(下位ビットの面数だけ見る)
    bool hasFaces = (groupInfo[row.regionBase + groupIndex] & ((1u << kFaceCountBits) - 1)) > 0;
    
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
        int3 groupOriginBlockWorldIndex = row.originBlockWorldIndex + int3(groupOriginBlockChunkIndex);

        // 2x2x2ぶんの箱をワールド座標にする
        float3 groupMin = BlockToWorld(groupOriginBlockWorldIndex, row.blockSize);
        float3 groupMax = BlockToWorld(groupOriginBlockWorldIndex + 2, row.blockSize);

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
