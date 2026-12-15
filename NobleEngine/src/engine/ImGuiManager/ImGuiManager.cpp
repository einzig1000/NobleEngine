#include <ImGuiManager/ImGuiManager.h>
#include <Window/WindowManager.h>
#include <DirectX/DirectXManager.h>
#include <DirectX/DeviceManager/DeviceManager.h>
#include <DirectX/CommandContextManager/CommandContextManager.h>
#include <DirectX/RenderTarget/SwapChainManager/SwapChainManager.h>
#include <DirectX/SynchronizationManager/SynchronizationManager.h>
#include <filesystem>

ImGuiManager::ImGuiManager(DirectXManager* dxManager, WindowManager* windowManager)
	: dxManager_(dxManager), windowManager_(windowManager)
{
	// imguiのコンテキストを作成
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

	// 開発用の動き(最初から表示・窓を外に出せる・配置をimgui.iniに保存)にするか
	// Releaseはimgui.iniがある時だけ開発用にする。提出物にはimgui.iniが入らないので、遊ぶ人の環境では非表示のまま
#ifdef _RELEASE
	const bool isDevelopMode = std::filesystem::exists(io.IniFilename);
#else
	const bool isDevelopMode = true;
#endif

	if (isDevelopMode)
	{
		// 外に出す設定はImGui_ImplDX12_Initより前に決める必要がある
		io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
	}
	else
	{
		isDraw_ = false;

		// 保存先を無くしてimgui.iniを作らせない(作ると次の起動から開発用になってしまう)
		io.IniFilename = nullptr;
	}

#ifdef _RELEASE
	//isDraw_ = false;
#endif

	// imguiのスタイルを設定
	ImGui::StyleColorsDark();

	// Windowサイズ分をここで拡大する(125%のモニターなら1.25倍)
	const float dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(windowManager_->GetHwnd());
	ImGui::GetStyle().ScaleAllSizes(dpiScale);

	// フォント指定
	io.Fonts->AddFontFromFileTTF("assets/engine/fonts/Noto_Serif_JP/static/NotoSerifJP-Medium.ttf", 16.0f, nullptr, io.Fonts->GetGlyphRangesJapanese());


	// imguiのWin32初期化
	ImGui_ImplWin32_Init(windowManager_->GetHwnd());

	// imguiのDirectX12初期化
	uint32_t slot = dxManager_->GetDescriptorHeapManager()->GetSRV_UAVManager()->Allocate();
	ImGui_ImplDX12_Init(
		dxManager_->GetDevice(),
		dxManager_->GetSwapChainManager()->GetSwapChainDesc().BufferCount,
		dxManager_->GetSwapChainManager()->GetRtvDesc().Format,
		dxManager_->GetDescriptorHeapManager()->GetSRV_UAVManager()->GetSRVDescriptorHeap(),
		dxManager_->GetDescriptorHeapManager()->GetSRV_UAVManager()->GetCPUHandleAt(slot),                    // ImGuiフォントSRV用のCPUハンドル
		dxManager_->GetDescriptorHeapManager()->GetSRV_UAVManager()->GetGPUHandleAt(slot)                     // ImGuiフォントSRV用のGPUハンドル
	);
}

ImGuiManager::~ImGuiManager()
{}

void ImGuiManager::BeginFrame()
{
	ImGui_ImplDX12_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	ImGuizmo::BeginFrame();
	
	// 画面全体をドッキング可能なスペースにする
	ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
}

void ImGuiManager::EndFrame()
{
	ImGui::Render();
}

void ImGuiManager::Draw()
{
	if (!isDraw_) return;

	ImDrawData* draw_data = ImGui::GetDrawData();
	if (draw_data != nullptr && draw_data->CmdListsCount > 0)
	{
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), dxManager_->GetCommandContextManager()->GetCommandList(dxManager_->GetSwapChainManager()->GetCurrentBackBufferIndex()));
	}
}

void ImGuiManager::DrawPlatformWindows()
{
	// マルチビューポート関連の更新を行う
	ImGui::UpdatePlatformWindows();

	ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();

	const bool isSwitched = (isDraw_ != wasDraw_);
	wasDraw_ = isDraw_;

	// Viewports[0]はゲームのウィンドウ自身。 Viewports[1]以降をImGuiが占有する
	for (int i = 1; i < platformIO.Viewports.Size; i++)
	{
		HWND hwnd = static_cast<HWND>(platformIO.Viewports[i]->PlatformHandle);
		if (hwnd == nullptr) continue;

		if (isDraw_)
		{
			// 変更した瞬間だけShowWindowする
			if (isSwitched)
			{
				// フォーカスを奪わないようにSW_SHOWNAで出す
				ShowWindow(hwnd, SW_SHOWNA);
			}
		}
		else
		{
			// 隠すのは毎フレーム確かめる
			if (IsWindowVisible(hwnd) != FALSE)
			{
				ShowWindow(hwnd, SW_HIDE);
			}
		}
	}

	if (!isDraw_) return;

	// 外に出ている窓が無い
	if (platformIO.Viewports.Size <= 1) return;

	// 外の窓のキューとメインのキューをGPU上で待ち合わせる(CPUは止めない)
	// ・外の窓は、メインがこのフレームのRTを書き終わってから読む
	// ・メインの次のフレームは、外の窓がRTを読み終わってから書く
	ImGui_ImplDX12_RenderWindowArgs args = {};
	args.MainQueue = dxManager_->GetCommandContextManager()->GetCommandQueue();
	args.MainFence = dxManager_->GetSynchronizationManager()->GetFence();
	args.MainFenceValue = dxManager_->GetSynchronizationManager()->GetCurrentFenceValue();

	// 外に出た窓の描画とPresent
	ImGui::RenderPlatformWindowsDefault(nullptr, &args);
}

void ImGuiManager::Finalize()
{
	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
}