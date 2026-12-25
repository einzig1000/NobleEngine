#include "FontManager.h"
#include <Engine.h>
#include <d3d12.h>
#include <DirectX/DeviceManager/DeviceManager.h>
#include <DirectX/ResourceUtilities/ResourceUtilities.h>
#include <DirectX/RenderTarget/RenderTextureManager/RenderTextureManager.h>
#include <DirectX/RenderTarget/SwapChainManager/SwapChainManager.h>
#include <DirectX/CommandContextManager/CommandContextManager.h>
#include <DirectX/RootBinding/RootBindingManager.h>
#include <DrawSystem/RenderObject/RenderObject.h>
#include <AssetManager/AssetManager.h>
#include <Utilities/Logger/Logger.h>
#include <fstream>

#define STB_TRUETYPE_IMPLEMENTATION
#include <externals/stb/stb_truetype.h>

namespace
{
    // 簡易UTF-8デコーダ。日本語(3バイト)まで含めて対応
    size_t Utf8Decode(const std::string& text, size_t pos, char32_t& outCodepoint)
    {
        uint8_t c0 = static_cast<uint8_t>(text[pos]);
        if (c0 < 0x80) { outCodepoint = c0; return 1; }
        if ((c0 & 0xE0) == 0xC0 && pos + 1 < text.size())
        {
            outCodepoint = (c0 & 0x1Fu) << 6 | (static_cast<uint8_t>(text[pos + 1]) & 0x3Fu);
            return 2;
        }
        if ((c0 & 0xF0) == 0xE0 && pos + 2 < text.size())
        {
            outCodepoint = (c0 & 0x0Fu) << 12
                | (static_cast<uint8_t>(text[pos + 1]) & 0x3Fu) << 6
                | (static_cast<uint8_t>(text[pos + 2]) & 0x3Fu);
            return 3;
        }
        if ((c0 & 0xF8) == 0xF0 && pos + 3 < text.size())
        {
            outCodepoint = (c0 & 0x07u) << 18
                | (static_cast<uint8_t>(text[pos + 1]) & 0x3Fu) << 12
                | (static_cast<uint8_t>(text[pos + 2]) & 0x3Fu) << 6
                | (static_cast<uint8_t>(text[pos + 3]) & 0x3Fu);
            return 4;
        }
        outCodepoint = U'?';
        return 1;
    }

    // フォントの単位からpxへの倍率(横と縦)
    Vector2 GetFontScale(const stbtt_fontinfo* fontInfo, const Vector2int& charSize)
    {
        return Vector2{
            stbtt_ScaleForPixelHeight(fontInfo, static_cast<float>(charSize.x)),
            stbtt_ScaleForPixelHeight(fontInfo, static_cast<float>(charSize.y)) };
    }

    static constexpr int32_t kAtlasSize = 1024;
}

FontManager::FontManager(DirectXManager* dxManager, ModelManager* modelManager)
    : dxManager_(dxManager)
{
    renderObject_.psoConfig_.vs = "assets/shaders/Text/Text.VS.hlsl";
    renderObject_.psoConfig_.ps = "assets/shaders/Text/Text.PS.hlsl";
    renderObject_.psoConfig_.rasterizerID = RasterizerID::Solid_BackCull;
    renderObject_.psoConfig_.depthStencilID = DepthStencilID::Disable;
    renderObject_.modelID_ = modelManager->GetModelLoader()->LoadModel("assets/engine/model/plane/plane.obj");
    renderObject_.SetupFromShaders();
}

FontManager::~FontManager()
{
    pendingUploadResources_.clear();
}

bool FontManager::Load(const std::string& filePath)
{
    Logger::Info("フォント読み込み開始:%s", filePath.c_str());

    auto* device = dxManager_->GetDevice();
    auto* srvManager = dxManager_->GetDescriptorHeapManager()->GetSRV_UAVManager();
    auto backBufferIndex = dxManager_->GetSwapChainManager()->GetCurrentBackBufferIndex();
    auto* cmdList = dxManager_->GetCommandContextManager()->GetCommandList(backBufferIndex);

    std::ifstream file(filePath, std::ios::binary | std::ios::ate);
    if (!file)
    {
		Logger::Error("ファイルが見つかりませんでした: %s", filePath.c_str());
        return false;
    }

    size_t size = static_cast<size_t>(file.tellg());
    fontFileBuffer_.resize(size);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(fontFileBuffer_.data()), size);

    DirectX::TexMetadata meta{};
    meta.width = kAtlasSize;
    meta.height = kAtlasSize;
    meta.depth = 1;
    meta.arraySize = 1;
    meta.mipLevels = 1;
    meta.format = DXGI_FORMAT_R8_UNORM;
    meta.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;

    atlasResource_ = Dx12ResourceFactory::CreateTextureResource(device, meta);

    Dx12ResourceTransition::Transition(cmdList, atlasResource_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_GENERIC_READ);

    std::vector<uint8_t> clearPixels(static_cast<size_t>(kAtlasSize) * kAtlasSize, 0);
    UpdateAtlasRegion(0, 0, kAtlasSize, kAtlasSize, clearPixels.data());

    fontInfo_ = std::make_unique<stbtt_fontinfo>();
    if (!stbtt_InitFont(fontInfo_.get(), fontFileBuffer_.data(), 0))
    {
        Logger::Error("FontManager: フォント初期化に失敗しました: %s", filePath.c_str());
        return false;
    }

    atlasSrvIndex_ = srvManager->CreateSRVforTexture(atlasResource_.Get(), meta).index;
    Logger::Info("成功 ID:%d", atlasSrvIndex_);

    return true;
}

bool FontManager::AllocateAtlasRect(int32_t width, int32_t height, Vector2int& outPos)
{
    constexpr int32_t kPadding = 1;
    if (packerCursorX_ + width + kPadding > kAtlasSize)
    {
        packerCursorX_ = 0;
        packerCursorY_ += packerRowHeight_ + kPadding;
        packerRowHeight_ = 0;
    }
    if (packerCursorY_ + height + kPadding > kAtlasSize) return false;

    outPos = { packerCursorX_, packerCursorY_ };
    packerCursorX_ += width + kPadding;
    packerRowHeight_ = (std::max)(packerRowHeight_, height);
    return true;
}

void FontManager::UpdateAtlasRegion(int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels)
{
    auto* device = dxManager_->GetDevice();
    auto backBufferIndex = dxManager_->GetSwapChainManager()->GetCurrentBackBufferIndex();
    auto* cmdList = dxManager_->GetCommandContextManager()->GetCommandList(backBufferIndex);

    // CopyTextureRegionの転送元バッファは行の先頭アドレスが256バイト境界である必要がある
    const UINT rowPitch = (width + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    const UINT uploadSize = rowPitch * height;

    Microsoft::WRL::ComPtr<ID3D12Resource> uploadBuffer = Dx12ResourceFactory::CreateBufferResource(device, uploadSize);

    uint8_t* mapped = nullptr;
    uploadBuffer->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (int32_t row = 0; row < height; ++row)
    {
        std::memcpy(mapped + row * rowPitch, pixels + row * width, width);
    }
    uploadBuffer->Unmap(0, nullptr);


    Dx12ResourceTransition::Transition(cmdList, atlasResource_.Get(), D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_COPY_DEST);


    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = atlasResource_.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = uploadBuffer.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8_UNORM;
    src.PlacedFootprint.Footprint.Width = width;
    src.PlacedFootprint.Footprint.Height = height;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = rowPitch;

    cmdList->CopyTextureRegion(&dst, x, y, 0, &src, nullptr);

    Dx12ResourceTransition::Transition(cmdList, atlasResource_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_GENERIC_READ);

    pendingUploadResources_.push_back(uploadBuffer);
}

const GlyphInfo* FontManager::GetOrBakeGlyph(char32_t codepoint, const Vector2int& charSize)
{
    GlyphKey key{ codepoint, charSize };
    auto it = glyphCache_.find(key);
    if (it != glyphCache_.end()) return &it->second;

    const Vector2 scale = GetFontScale(fontInfo_.get(), charSize);

    int width = 0, height = 0, xoff = 0, yoff = 0;
    uint8_t* bitmap = stbtt_GetCodepointBitmap(fontInfo_.get(), scale.x, scale.y,
        static_cast<int>(codepoint), &width, &height, &xoff, &yoff);

    Vector2int atlasPos{};
    if (width > 0 && height > 0)
    {
        if (!AllocateAtlasRect(width, height, atlasPos))
        {
            Logger::Error("FontManager: フォントアトラスの空きがありません");
            stbtt_FreeBitmap(bitmap, nullptr);
            return nullptr;
        }
        UpdateAtlasRegion(atlasPos.x, atlasPos.y, width, height, bitmap);
        stbtt_FreeBitmap(bitmap, nullptr);
    }

    int advanceWidth = 0, leftSideBearing = 0;
    stbtt_GetCodepointHMetrics(fontInfo_.get(), static_cast<int>(codepoint), &advanceWidth, &leftSideBearing);

    GlyphInfo info{};
    info.uvMin = { atlasPos.x / static_cast<float>(kAtlasSize), atlasPos.y / static_cast<float>(kAtlasSize) };
    info.uvMax = { (atlasPos.x + width) / static_cast<float>(kAtlasSize), (atlasPos.y + height) / static_cast<float>(kAtlasSize) };
    info.size = { static_cast<float>(width), static_cast<float>(height) };
    info.bearing = { static_cast<float>(xoff), static_cast<float>(yoff) };
    info.advance = advanceWidth * scale.x;

    auto [insertedIt, ok] = glyphCache_.emplace(key, info);
    return &insertedIt->second;
}

void FontManager::DrawString(int32_t renderTextureID, const std::string& text, const Vector2int& charSize,
    const Vector2& startPos, const Vector4& color, float extraSpacing)
{
    int rawAscent = 0, rawDescent = 0, rawLineGap = 0;
    stbtt_GetFontVMetrics(fontInfo_.get(), &rawAscent, &rawDescent, &rawLineGap);
    const Vector2 scale = GetFontScale(fontInfo_.get(), charSize);
    float lineHeight = (rawAscent - rawDescent + rawLineGap) * scale.y;

    const RenderTarget* target = dxManager_->GetRenderTextureManager()->Get(renderTextureID);

    GlyphBatch batch{};
    batch.targetSize = { static_cast<float>(target->width), static_cast<float>(target->height) };
    uint32_t glyphCount = 0;

    float cursorX = startPos.x;
    float cursorY = startPos.y + rawAscent * scale.y;

    size_t i = 0;
    while (i < text.size())
    {
        char32_t codepoint = 0;
        i += Utf8Decode(text, i, codepoint);

        if (codepoint == U'\n')
        {
            cursorX = startPos.x;
            cursorY += lineHeight;
            continue;
        }

        const GlyphInfo* glyph = GetOrBakeGlyph(codepoint, charSize);
        if (!glyph) continue;

        if (glyph->size.x > 0 && glyph->size.y > 0)
        {
            // 満杯なら一旦描いて先頭から詰め直す
            if (glyphCount == kMaxGlyphsPerDraw)
            {
                DrawBatch(renderTextureID, batch, glyphCount);
                glyphCount = 0;
            }

            GlyphInstance& inst = batch.glyphs[glyphCount++];
            inst.position = { cursorX + glyph->bearing.x, cursorY + glyph->bearing.y };
            inst.size = glyph->size;
            inst.uvMin = glyph->uvMin;
            inst.uvMax = glyph->uvMax;
            inst.color = color;
        }
        cursorX += glyph->advance + extraSpacing;
    }

    DrawBatch(renderTextureID, batch, glyphCount);
}

Vector2 FontManager::MeasureJustTextureSize(const std::string& text, const Vector2int& charSize, const Vector2& startPos, float extraSpacing)
{
    // DrawStringと同じ行送り計算(実測フォントメトリクス)
    int rawAscent = 0, rawDescent = 0, rawLineGap = 0;
    stbtt_GetFontVMetrics(fontInfo_.get(), &rawAscent, &rawDescent, &rawLineGap);
    const Vector2 scale = GetFontScale(fontInfo_.get(), charSize);
    float lineHeight = (rawAscent - rawDescent + rawLineGap) * scale.y;

    // 行ごとの幅(実グリフ送り幅の合計)
    std::vector<float> lineWidths;
    for (size_t i = 0; i < text.size();)
    {
        char32_t codepoint = 0;
        i += Utf8Decode(text, i, codepoint);

        if (codepoint == U'\n')
        {
            lineWidths.push_back(0.0f);
            continue;
        }
        if (lineWidths.empty()) lineWidths.push_back(0.0f);

        int advanceWidth = 0, leftSideBearing = 0;
        stbtt_GetCodepointHMetrics(fontInfo_.get(), static_cast<int>(codepoint), &advanceWidth, &leftSideBearing);

        if (lineWidths.back() > 0.0f) lineWidths.back() += extraSpacing;
        lineWidths.back() += advanceWidth * scale.x;
    }

    // 文字のみのサイズ(実測の送り幅・行送りに基づく)
    Vector2 textSize{};
    textSize.y = lineWidths.size() * lineHeight;
    for (float width : lineWidths)
    {
        if (width > textSize.x) textSize.x = width;
    }

    // 上下左右の余白を加えたサイズ
    Vector2 paddingSize{ startPos.x * 2.0f, startPos.y * 2.0f };

    return textSize + paddingSize;
}

void FontManager::DrawBatch(int32_t renderTextureID, const GlyphBatch& batch, uint32_t glyphCount)
{
    if (glyphCount == 0) return;

    struct { int32_t atlasTextureIndex; float pad0[3]; } psConstants{};
    psConstants.atlasTextureIndex = atlasSrvIndex_;

    renderObject_.instanceNum_ = glyphCount;
    renderObject_.SetBRegisterData(0, ShaderType::VertexShader, &batch);
    renderObject_.SetBRegisterData(0, ShaderType::PixelShader, &psConstants);
    renderObject_.Draw(renderTextureID);
}
