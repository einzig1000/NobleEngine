#include "../3.0.0/Block.hlsli"
#include "../4.4.1/BlockChunkInfo.hlsli"
#include "../../Utilities/Utilities.hlsli"

struct MSOutput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

static const float2 kQuadUVs[4] =
{
    float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 1)
};

struct Payload
{
    // 描画表の何行目か
    uint drawIndex;
    uint groupIndices[32];
};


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
    // ブロック情報テーブルのヒープスロット
    uint blockInfoTableHeapSlot;
    // 露出面リストのヒープスロット
    uint bakedFaceListHeapSlot;
    // グループごとの露出面数(全部の描く物で共有)のヒープスロット
    uint bakedFaceCountPerGroupHeapSlot;
    // グループごとの露出面オフセット(全部の描く物で共有)のヒープスロット
    uint bakedFaceGroupOffsetHeapSlot;
};

cbuffer DrawInfo : register(b1)
{
    // 描画表のヒープスロット
    uint drawTableHeapSlot;
    // 描く物全部のページ番号一覧のヒープスロット
    uint pageListHeapSlot;
    // 1ページの面数(48面)
    uint pageSize;
    // パディング
    uint _pad0;
};

cbuffer WVP : register(b2)
{
    float4x4 wvp;
}

[outputtopology("triangle")]
[numthreads(48, 1, 1)]
void main(
    in payload Payload payload,
    uint threadID : SV_GroupIndex,
    uint3 groupID : SV_GroupID,
    out indices uint3 tris[96],
    out vertices MSOutput verts[192]
)
{
    // ブロック情報テーブル
    // x: 16進数color                  BlockInfo::color
    // y: 透過ブロックかどうか         BlockInfo::isTransparent
    // z, w: きっといつか使う
    StructuredBuffer<uint4> blockInfoTable = ResourceDescriptorHeap[blockInfoTableHeapSlot];
    
    // 露出面リスト
    StructuredBuffer<BakedFace> bakedFaces = ResourceDescriptorHeap[bakedFaceListHeapSlot];
    
    // グループごとの露出面数
    StructuredBuffer<uint> faceCountPerGroup = ResourceDescriptorHeap[bakedFaceCountPerGroupHeapSlot];
    
    // 自グループの面リストはどこから始まるかのオフセット
    StructuredBuffer<uint> faceGroupOffset = ResourceDescriptorHeap[bakedFaceGroupOffsetHeapSlot];
    
    // 描く物全部のページ番号一覧
    StructuredBuffer<uint> pageList = ResourceDescriptorHeap[pageListHeapSlot];
    
    // 描画表
    StructuredBuffer<DrawRow> drawTable = ResourceDescriptorHeap[drawTableHeapSlot];
    
    // この行が描く物の情報
    DrawRow row = drawTable[payload.drawIndex];
    
    uint groupIndex = payload.groupIndices[groupID.x];
    
    // このグループの露出面数取得
    uint faceCount = faceCountPerGroup[row.regionBase + groupIndex];
    
    // 面数頂点数セット
    SetMeshOutputCounts(faceCount * 4, faceCount * 2);
    
    // 露出面0なら帰宅
    if (threadID >= faceCount) return;
    
    // ページ番号とページ内スロットを計算
    uint localIndex = faceGroupOffset[row.regionBase + groupIndex] + threadID;
    uint pageLocalIndex = localIndex / pageSize;
    uint slotInPage = localIndex % pageSize;
    
    // ページ範囲を逸脱した
    if (pageLocalIndex >= row.pageCount) return;
    
    // リスト全体で見た時のページ番号とページ内スロットを取得
    uint globalPage = pageList[row.pageListOffset + pageLocalIndex];
    uint globalSlot = globalPage * pageSize + slotInPage;
    
    // このスレッドの面情報を取得
    BakedFace face = bakedFaces[globalSlot];
    
	// このブロックがチャンク内のどこにあるかを計算
    int3 voxelPos = int3(
        face.packedVoxelPos & 0xFF,
        (face.packedVoxelPos >> 8) & 0xFF,
        (face.packedVoxelPos >> 16) & 0xFF);
	// このブロックがワールド内のどこにあるかを計算
    int3 blockPos = row.originBlockWorldIndex + voxelPos;
    // このブロックの色を取得
    float4 color = UnpackColor(blockInfoTable[face.blockId].x);
    // ブロックごとの色のばらつき
    color.rgb += rand3dTo1d(voxelPos) * 0.1f;
    // 面の向きによる陰影
    color.rgb *= kFaceShade[face.faceIndex];
    
    // 頂点配列のユニークなインデックスを計算
    uint vBase = threadID * 4;
    // 三角形配列のユニークなインデックスを計算
    uint pBase = threadID * 2;
    // この面の4頂点のインデックスを取得(立方体の8頂点を通し番号で見た時のインデックス)
    uint4 corners = kFaceInfos[face.faceIndex].faceCorners;
    
    [unroll]
    for (uint c = 0; c < 4; c++)
    {
        MSOutput vOut;
        // 頂点座標を計算
        float3 worldPos = BlockToWorld(blockPos + int3(kCubeCorners[corners[c]]), row.blockSize);
        vOut.position = mul(float4(worldPos, 1.0f), wvp);
        // 法線をセット
        vOut.normal = kFaceInfos[face.faceIndex].faceNormal;
        // 色をセット
        vOut.color = color;
        // ローカルUVをセット(枠描画用)
        vOut.uv = kQuadUVs[c];
        // 頂点配列に書き込み
        verts[vBase + c] = vOut;
    }
    
    // 三角形配列に書き込み
    tris[pBase + 0] = uint3(vBase, vBase + 2, vBase + 1);
    tris[pBase + 1] = uint3(vBase, vBase + 3, vBase + 2);
}
