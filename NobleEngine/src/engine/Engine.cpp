#include "Engine.h"
#include <Window/WindowManager.h>
#include <DirectX/DirectXManager.h>
#include <DirectX/SynchronizationManager/SynchronizationManager.h>
#include <DirectX/RenderTarget/SwapChainManager/SwapChainManager.h>
#include <DrawSystem/DrawSystem.h>
#include <ComputeSystem/ComputeSystem.h>
#include <IO/IOManager.h>
#include <Camera/CameraManager.h>
#include <imGuiManager/ImGuiManager.h>
#include <AssetManager/AssetManager.h>
#include <TimeManager/TimeManager.h>
#include <JobSystem/JobSystem.h>
#include <Editor/EngineEditor.h>

#include <windows.h>
#include <DbgHelp.h>
#include <strsafe.h>
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "Dbghelp.lib")

namespace
{
	// 1つのダンプファイルを書き出す。成功したらtrue
	bool WriteDumpFile(const wchar_t* filePath, MINIDUMP_TYPE dumpType, EXCEPTION_POINTERS* exception)
	{
		HANDLE dumpFileHandle = CreateFileW(filePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (dumpFileHandle == INVALID_HANDLE_VALUE)
		{
			return false;
		}

		// 例外の起きたスレッドと例外の情報
		MINIDUMP_EXCEPTION_INFORMATION minidumpInformation{};
		minidumpInformation.ThreadId = GetCurrentThreadId();
		minidumpInformation.ExceptionPointers = exception;
		minidumpInformation.ClientPointers = TRUE;

		const BOOL succeeded = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), dumpFileHandle, dumpType, &minidumpInformation, nullptr, nullptr);
		CloseHandle(dumpFileHandle);

		// 途中で失敗した書きかけのファイルは残さない
		if (!succeeded)
		{
			DeleteFileW(filePath);
		}
		return succeeded != FALSE;
	}
}

LONG WINAPI ExportDump(EXCEPTION_POINTERS* exception)
{
	static volatile LONG isWriting = 0;
	if (InterlockedExchange(&isWriting, 1) != 0)
	{
		Sleep(INFINITE);
	}

	// 時刻を名前に入れる（同じ分に2回落ちても上書きしないよう秒まで）
	SYSTEMTIME time;
	GetLocalTime(&time);
	CreateDirectoryW(L"./Dumps", nullptr);

	// 数MBで必ず書ける。大きい方が書けなかったときの保険
	wchar_t smallPath[MAX_PATH] = {};
	StringCchPrintfW(smallPath, MAX_PATH, L"./Dumps/%04d-%02d%02d-%02d%02d%02d-mini.dmp",
		time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
	const MINIDUMP_TYPE smallType = static_cast<MINIDUMP_TYPE>(
		MiniDumpNormal |
		MiniDumpWithIndirectlyReferencedMemory |
		MiniDumpWithThreadInfo |
		MiniDumpWithUnloadedModules);
	WriteDumpFile(smallPath, smallType, exception);

	// newしたもの、グローバル変数、画面内ログの履歴まで見られる。大きさは使用メモリとほぼ同じ
	wchar_t fullPath[MAX_PATH] = {};
	StringCchPrintfW(fullPath, MAX_PATH, L"./Dumps/%04d-%02d%02d-%02d%02d%02d-full.dmp",
		time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
	const MINIDUMP_TYPE fullType = static_cast<MINIDUMP_TYPE>(
		MiniDumpWithPrivateReadWriteMemory |
		MiniDumpWithDataSegs |
		MiniDumpWithHandleData |
		MiniDumpWithFullMemoryInfo |
		MiniDumpWithThreadInfo |
		MiniDumpWithUnloadedModules);
	WriteDumpFile(fullPath, fullType, exception);

	// 他に関連づけられているSEH例外ハンドラがあれば実行。通常はプロセスを終了する
	return EXCEPTION_EXECUTE_HANDLER;
}


//LONG WINAPI ExportDump(EXCEPTION_POINTERS* exception)
//{
//	//時刻を取得して、時刻を名前に入れたファイルを作成。Dumpsディレクトリ以下に出力
//	SYSTEMTIME time;
//	GetLocalTime(&time);
//	wchar_t filePath[MAX_PATH] = { 0 };
//	CreateDirectory(L"./Dumps", nullptr);
//	StringCchPrintfW(filePath, MAX_PATH, L"./Dumps/%04d-%02d%02d-%02d%02d.dmp", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute);
//	HANDLE dumpFileHandle = CreateFile(filePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
//	// processId (このexeのId) とクラッシュ (例外)の発生したthreadIdを取得
//	DWORD processId = GetCurrentProcessId();
//	DWORD threadId = GetCurrentThreadId();
//	// 設定情報を入力
//	MINIDUMP_EXCEPTION_INFORMATION minidumpInformation{ 0 };
//	minidumpInformation.ThreadId = threadId;
//	minidumpInformation.ExceptionPointers = exception;
//	minidumpInformation.ClientPointers = TRUE;
//	// Dumpを出力。MiniDumpNormalは最低限の情報を出力するフラグ
//	MiniDumpWriteDump(GetCurrentProcess(), processId, dumpFileHandle, MiniDumpNormal, &minidumpInformation, nullptr, nullptr);
//	// 他に関連づけられているSEH例外ハンドラがあれば実行。通常はプロセスを終了する
//	return EXCEPTION_EXECUTE_HANDLER;
//}


Engine& Engine::Instance()
{
	static Engine instance; 
	return instance;
}

// 初期化用
void Engine::Initialize(int32_t width, int32_t height, const std::wstring& title)
{
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	// COM の初期化
	HRESULT hr = CoInitializeEx(0, COINIT_MULTITHREADED);
	assert(SUCCEEDED(hr));
	// 例外ハンドラの設定
	SetUnhandledExceptionFilter(ExportDump);

	jobSystem_ = std::make_unique<JobSystem>();

	windowManager_ = std::make_unique<WindowManager>(width, height, title);
	dxManager_ = std::make_unique<DirectXManager>(windowManager_->GetHwnd());

	// コマンドリストの開始
	dxManager_->BeginFrame();

	imguiManager_ = std::make_unique<ImGuiManager>(dxManager_.get(), windowManager_.get());
	assetManager_ = std::make_unique<AssetManager>(dxManager_.get());
	ioManager_ = std::make_unique<IOManager>(windowManager_->GetHwnd());
	cameraManager_ = std::make_unique<CameraManager>(ioManager_.get());
	drawSystem_ = std::make_unique<DrawSystem>(dxManager_.get(), assetManager_.get(), dxManager_->GetRootBindingManager());
	computeSystem_ = std::make_unique<ComputeSystem>(dxManager_.get(), dxManager_->GetRootBindingManager());
	timeManager_ = std::make_unique<TimeManager>();

	windowManager_->SetMouseController(ioManager_->GetMouseController());

//#ifdef _DEBUG
	engineEditor_ = std::make_unique<EngineEditor>(
		windowManager_.get(),
		dxManager_.get(),
		drawSystem_.get(),
		ioManager_.get(),
		cameraManager_.get(),
		assetManager_.get(),
		timeManager_.get(),
		jobSystem_.get());
//#endif

	// DirectX終了処理
	dxManager_->EndFrame();
}

// メインループ用
bool Engine::ProcessMessage()
{
	MSG msg = {};
	while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
	{
		if (msg.message == WM_QUIT)
		{
			return false;
		}
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}

	return true;
}
void Engine::BeginFrame()
{
	// 仕事のフレーム区切り
	jobSystem_->BeginFrame();

	// ウィンドウ更新
	windowManager_->Update();

	// imguiを更新
	imguiManager_->BeginFrame();

	// DirectXを更新
	dxManager_->BeginFrame();

	// GPU計算システム初期化
	computeSystem_->Reset();

	// 描画システム初期化
	drawSystem_->Reset();

	// 入出力系を更新
	ioManager_->Update();

	// オーディオの再生完了ボイスを回収
	assetManager_->Update();

	// デバッグモードの時のみ呼び出す
//#ifdef _DEBUG
	engineEditor_->Update();
//#endif
}

void Engine::EndFrame()
{
	// 入力終了処理
	ioManager_->EndFrame();

//#ifdef _DEBUG
	engineEditor_->Draw();
	engineEditor_->DrawImGui();
//#endif

	// カメラのImGui描画
	cameraManager_->DrawImGui();

	// gpu計算処理
	computeSystem_->Execute();

	// 描画処理
	drawSystem_->Execute();
	dxManager_->BeginRenderPass(dxManager_->GetSwapChainManager()->GetCurrentRenderTarget(), true);
	drawSystem_->ScreenDraw();
	imguiManager_->EndFrame();
	imguiManager_->Draw();
	dxManager_->EndRenderPass(dxManager_->GetSwapChainManager()->GetCurrentRenderTarget(), true, D3D12_RESOURCE_STATE_PRESENT);

	// DirectX終了処理
	dxManager_->EndFrame();

	// ゲームのウィンドウの外に出したImGuiの窓を更新・描画(メインのPresentの後)
	imguiManager_->DrawPlatformWindows();

	// FPS制限
	timeManager_->Update();
}
void Engine::Quit()
{
	windowManager_->Quit();
}

// 終了処理
void Engine::Finalize()
{
	// 仕事を止める
	jobSystem_->Shutdown();

	// GPUの終了処理が終わるまで待つ
	dxManager_->GetSynchronizationManager()->WaitForGPU();

	// ImGuiの終了処理
	imguiManager_->Finalize();

	// エディタ
	engineEditor_.reset();
	// 時間制御
	timeManager_.reset();
	// GPU計算関連
	computeSystem_.reset();
	// 描画関連
	drawSystem_.reset();
	// 入力関連
	ioManager_.reset();
	// カメラ
	cameraManager_.reset();
	// アセット管理
	assetManager_.reset();
	// ImGui
	imguiManager_.reset();
	// DirectX関連
	dxManager_.reset();
	// ウィンドウ関連
	windowManager_.reset();
	// マルチスレッド関連
	jobSystem_.reset();

	// COMの終了処理
	CoUninitialize();
}

