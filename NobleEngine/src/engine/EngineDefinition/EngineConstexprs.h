#pragma once
#include <cstdint>

namespace Constexprs
{
	static constexpr uint32_t kFrameCount = 2; // ダブルバッファリング


	static constexpr uint32_t kRenderWidth = 1920;
	static constexpr uint32_t kRenderHeight = 1080;

	static constexpr float eps = 1e-6f;
}