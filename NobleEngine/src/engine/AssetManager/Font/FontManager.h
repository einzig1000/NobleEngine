#pragma once
#include <EngineDefinition/EngineDefinition.h>
#include <DrawSystem/RenderObject/RenderObject.h>
#include <array>
#include <unordered_map>
#include <string>
#include <memory>
#include <wrl.h>
#include <d3d12.h>


struct stbtt_fontinfo;
class DirectXManager;
class ModelManager;


struct GlyphKey
{
    char32_t codepoint;
    Vector2int pixelSize;
    bool operator==(const GlyphKey& rhs) const
    {
        return codepoint == rhs.codepoint && pixelSize == rhs.pixelSize;
    }
};
struct GlyphKeyHash
{
    size_t operator()(const GlyphKey& key) const
    {
        return (static_cast<size_t>(key.codepoint) << 32) ^ (static_cast<size_t>(key.pixelSize.x) << 16) ^ static_cast<size_t>(key.pixelSize.y);
    }
};

struct GlyphInfo
{
    Vector2 uvMin{};
    Vector2 uvMax{};
    Vector2 size{};     // ピクセルサイズ
    Vector2 bearing{};  // ペン位置から見た左上オフセット
    float advance = 0.0f;
};

// GPUに送るインスタンスデータ。Text.VS.hlslのGlyphInstanceとメモリレイアウトを揃えること
struct GlyphInstance
{
    Vector2 position{}; // 書き込み先RT内のピクセル座標(左上)
    Vector2 size{};
    Vector2 uvMin{};
    Vector2 uvMax{};
    Vector4 color{};
};

// Text.VS.hlslと揃える
inline constexpr uint32_t kMaxGlyphsPerDraw = 64;
struct GlyphBatch
{
    Vector2 targetSize{};
    Vector2 pad0{};
    std::array<GlyphInstance, kMaxGlyphsPerDraw> glyphs{};
};

class FontManager
{
public:
    FontManager(DirectXManager* dxManager, ModelManager* modelManager);
    ~FontManager();

    bool Load(const std::string& filePath);

    /// <summary>
    /// 指定したテクスチャに文字を書きこむ
    /// </summary>
    /// <param name="renderTextureID">レンダーテクスチャID</param>
    /// <param name="text">書き込む文字列</param>
    /// <param name="charSize">文字サイズ</param>
    /// <param name="startPos">開始位置</param>
    /// <param name="color">文字色</param>
    /// <param name="extraSpacing">文字間隔</param>
    void DrawString(int32_t renderTextureID, const std::string& text, const Vector2int& charSize,
        const Vector2& startPos, const Vector4& color, float extraSpacing);

    Vector2 MeasureJustTextureSize(const std::string& text, const Vector2int& charSize,
        const Vector2& startPos, float extraSpacing);

private:
    DirectXManager* dxManager_ = nullptr;


    const GlyphInfo* GetOrBakeGlyph(char32_t codepoint, const Vector2int& charSize);
    bool AllocateAtlasRect(int32_t width, int32_t height, Vector2int& outPos);
    void UpdateAtlasRegion(int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels);
    void DrawBatch(int32_t renderTextureID, const GlyphBatch& batch, uint32_t glyphCount);


    std::vector<uint8_t> fontFileBuffer_;
    Microsoft::WRL::ComPtr<ID3D12Resource> atlasResource_;
    int32_t atlasSrvIndex_ = -1;
    std::unique_ptr<stbtt_fontinfo> fontInfo_;


    std::unordered_map<GlyphKey, GlyphInfo, GlyphKeyHash> glyphCache_;

    // シェルフパッカーの状態
    int32_t packerCursorX_ = 0;
    int32_t packerCursorY_ = 0;
    int32_t packerRowHeight_ = 0;

    RenderObject renderObject_;

    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> pendingUploadResources_;
};
