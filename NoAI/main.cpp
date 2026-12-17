#include <windows.h>
#include <cstdio>
#include <cmath>	// sinf を使うため
#include <d3d11.h>	// DirectX11 本体
#include <wrl/client.h>	// ComPtr（Releaseを自動でやってくれる！）
#include <d3dcompiler.h>	// シェーダーのコンパイル用
#include <DirectXMath.h>	// XMFLOAT3などの数学の型
#include <string>		// std::string
#include <fstream>		// ファイル読み込み

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using namespace std;

ComPtr<ID3D11Device>		g_device;	// 工場：物を作る
ComPtr<ID3D11DeviceContext>	g_context;	// 職人：描く
ComPtr<IDXGISwapChain>		g_swapChain;// 紙芝居：表と裏を入れ替える（ダブルバッファ）
ComPtr<ID3D11RenderTargetView>	g_rtv;	// 描き先の紙

ComPtr<ID3D11Buffer>	g_vertexBuffer;	// 頂点データ（GPU側）
ComPtr<ID3D11VertexShader>	g_vertexShader;	// 頂点シェーダー
ComPtr<ID3D11PixelShader>	g_pixelShader;	// ピクセルシェーダー
ComPtr<ID3D11InputLayout>	g_inputLayout;	// 頂点の形の説明書

// 頂点1つ分のデータ
struct Vertex {
	XMFLOAT3 pos;	// 位置（x, y, z）
	XMFLOAT4 color;	// 色（赤, 緑, 青, 不透明度）
};


// メッセージが来た時に呼ばれる関数
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	switch (msg) {
	case WM_DESTROY:	// ウィンドウが閉じられた
		PostQuitMessage(0);	// アプリを終わらせて～ってお願いする
		return 0;
		
	case WM_KEYDOWN:		// キーが押された
		if (wParam == VK_ESCAPE) {	// そのキーがEscなら
			DestroyWindow(hwnd);	// ウィンドウ壊す
		}
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wParam, lParam);	// それ以外はWindowsに任せる
}

bool InitD3D(HWND hwnd) {
	// --- スワップチェーンの説明書 ---
	DXGI_SWAP_CHAIN_DESC sd = {};
	sd.BufferDesc.Width = 1280;                          // 紙の幅
	sd.BufferDesc.Height = 720;                          // 紙の高さ
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;   // 1ピクセル = 赤緑青透明 各8ビット
	sd.SampleDesc.Count = 1;                             // アンチエイリアスなし
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;    // 描き先として使う
	sd.BufferCount = 2;                                  // 紙は2枚（表と裏）
	sd.OutputWindow = hwnd;                              // どのウィンドウに出すか
	sd.Windowed = TRUE;                                  // ウィンドウモード
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;       // 入れ替え方（今の推奨）

	// --- デバッグレイヤー（Debug ビルドのときだけ）---
	UINT flags = 0;
#ifdef _DEBUG
	flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

	// --- デバイス・コンテキスト・スワップチェーンをまとめて作る ---
	HRESULT hr = D3D11CreateDeviceAndSwapChain(
		nullptr,                   // ① どの GPU を使うか
		D3D_DRIVER_TYPE_HARDWARE,  // ② GPU の種類
		nullptr,                   // ③ ソフトウェア描画用の DLL
		flags,                     // ④ オプション
		nullptr,                   // ⑤ 対応してほしい DirectX のバージョンの一覧
		0,                         // ⑥ その一覧の個数
		D3D11_SDK_VERSION,         // ⑦ お約束の値
		&sd,                       // ⑧ スワップチェーンの説明書
		&g_swapChain,              // ⑨ 受け取り：スワップチェーン
		&g_device,                 // ⑩ 受け取り：デバイス
		nullptr,                   // ⑪ 受け取り：実際に使われたバージョン
		&g_context);               // ⑫ 受け取り：デバイスコンテキスト

	// デバッグレイヤーが使えないPCもあるから、失敗したら外してもう一度
	if (FAILED(hr) && (flags & D3D11_CREATE_DEVICE_DEBUG)) {
		flags &= ~D3D11_CREATE_DEVICE_DEBUG;
		hr = D3D11CreateDeviceAndSwapChain(
			nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
			nullptr, 0, D3D11_SDK_VERSION,
			&sd, &g_swapChain, &g_device, nullptr, &g_context);
	}
	if (FAILED(hr)) return false;

	// --- 裏の紙を取り出して、「描き先」として登録する ---
	ComPtr<ID3D11Texture2D> backBuffer;
	hr = g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
	if (FAILED(hr)) return false;

	hr = g_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &g_rtv);
	if (FAILED(hr)) return false;

	// --- ビューポート：画面のどの範囲に描くか ---
	D3D11_VIEWPORT vp = {};
	vp.Width = 1280.0f;
	vp.Height = 720.0f;
	vp.MinDepth = 0.0f;
	vp.MaxDepth = 1.0f;
	g_context->RSSetViewports(1, &vp);

	return true;
}

// シェーダーファイルを読み込んで、UTF-8の文字列にする
// （ファイルはShift-JISのままで大丈夫。UTF-8の爆弾付きでも読める
bool LoadShaderSource(const char* path, std::string& out) {
	// --- ファイルを丸ごと読む ---
	ifstream file(path, ios::binary);
	if (!file) return false;
	string bytes((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());

	// --- 先頭が爆弾（EF BB BF）なら、もうUTF-8だから爆弾だけ外して終わり ---
	if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB && (unsigned char)bytes[2] == 0xBF) {
		out = bytes.substr(3);
		return true;
	}

	// --- Shift-JIS -> ワイド文字（UTF-16） ---
	int wlen = MultiByteToWideChar(932, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
	wstring wide(wlen, L'\0');
	MultiByteToWideChar(932, 0, bytes.data(), (int)bytes.size(), wide.data(), wlen);

	// --- ワイド文字 -> UTF-8 ---
	int ulen = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, nullptr, 0, nullptr, nullptr);
	out.resize(ulen);
	WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, out.data(), ulen, nullptr, nullptr);
	return true;
}

// シェーダーをコンパイルする（失敗したらエラー内容を表示）

// 毎フレームの描画
void Render(float totalTime) {
	// 赤を 0.0 ~ 0.4 の間でゆっくり行き来させる
	float red = (sinf(totalTime * 3.0f) + 1.0f) * 0.5f * 0.4f;
	float clearColor[4] = { red, 0.0f, 0.0f, 1.0f };   // 赤, 緑, 青, 不透明度

	g_context->ClearRenderTargetView(g_rtv.Get(), clearColor);  // 裏の紙を塗りつぶす
	g_swapChain->Present(1, 0);                                  // 表と裏を入れ替える
}

// main関数的な
int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance,
	_In_ LPWSTR lpCmdLine, _In_ int nCmdShow) {
	// １．ウィンドウクラスを登録する
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(WNDCLASSEXW);
	wc.lpfnWndProc = WndProc;
	wc.hInstance = hInstance;
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.lpszClassName = L"NoAIWindow";
	RegisterClassExW(&wc);

	// ２．ウィンドウを作る
	RECT rc = { 0, 0, 1280, 720 };		// 欲しい中身の大きさ
	AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);		// 枠の分を足した大きさに直してもらう
	HWND hwnd = CreateWindowExW(0, L"NoAIWindow", L"NoAI", WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
		nullptr, nullptr, hInstance, nullptr);

	// ３．表示する
	ShowWindow(hwnd, nCmdShow);

	// DirectX の初期化
	if (!InitD3D(hwnd)) {
		MessageBoxW(hwnd, L"DirectX の初期化に失敗しました", L"NoAI", MB_OK | MB_ICONERROR);
		return -1;
	}

	// ４．ゲームループ
	LARGE_INTEGER freq, prev;
	QueryPerformanceFrequency(&freq);	// 1秒あたりのカウント数（起動中は変わらない）
	QueryPerformanceCounter(&prev);		// 開始時のカウント

	float totalTime = 0.0f;	// 起動してからの合計時間
	float fpsTimer = 0.0f;	// FPS 計測用：1秒たまったら表示する
	int fpsCount = 0;		// FPS 計測用：この1秒で何フレーム回ったか

	MSG msg = {};
	while (msg.message != WM_QUIT) {
		if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
			// メッセージが来ていたら処理する
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		} else {
			// --- 時間を測る ---
			LARGE_INTEGER now;
			QueryPerformanceCounter(&now);
			float dt = (float)(now.QuadPart - prev.QuadPart) / (float)freq.QuadPart;
			prev = now;

			if (dt > 0.1f) dt = 0.1f;   // 大きすぎる dt は切り詰める（理由は下）

			totalTime += dt;

			// --- 1秒ごとに FPS をタイトルに出す ---
			fpsTimer += dt;
			fpsCount++;
			if (fpsTimer >= 1.0f) {
				wchar_t title[128];
				swprintf_s(title, L"NoAI  FPS: %d  time: %.1f s", fpsCount, totalTime);
				SetWindowTextW(hwnd, title);
				fpsTimer -= 1.0f;
				fpsCount = 0;
			}
			Render(totalTime);
		}
	}
	return (int)msg.wParam;
}