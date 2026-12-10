// The launcher: the packaged game's SovereignRealms.exe (in place of the engine's bootstrap that only starts
// SovereignRealms\Binaries\Win64\SovereignRealms.exe). A plain Win32 program, GDI only, no engine: its window is up
// and the runner playable within a few hundred milliseconds of the double click, while it starts the game behind it.
//
// It is the loading screen's runner, the same code as the game's overlay (Source/SovereignRealms/VLRunnerGdi.inl, and
// VLLoadingScreen.cpp: the same King David, ground, obstacles, numbers and words; the sprites' cells from
// VLLoadingArt.inl, the art itself bundled in this exe, where the game's overlay reads it too: the
// SourceArt/UI PNGs and the engine's Roboto, as resources, VLLauncher.rc). Keys are live from the first frame (read
// with GetAsyncKeyState, so they work while the game's window has the focus too).
//
// The hand-over: the game signals the named event below once its title screen is up and warmed up (VLLoadingScreen.cpp,
// OverlayTick; Finished without the overlay).
// If King David is the computer's (no key pressed) the launcher goes at once and the title is there; if he is
// being played, "PRESS ENTER TO PLAY" (Enter, Esc) first. The best score goes over through Saved\RunnerBest.txt
// (the game reads it with its own [VLRunner] Best, and writes it).
//
// Built by Tools/windows/build_launcher.ps1 (MSVC, called from package.ps1). Started with arguments that a tool
// passes (-unattended, -VLNoRunner) it only starts the game.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

typedef int32_t int32;
#include "../../../Source/SovereignRealms/VLRunnerGdi.inl"
#include "resource.h"

namespace
{
using namespace VLRunnerGdi;

const wchar_t* const ReadyEvent = L"Local\\SovereignRealmsTitleReady";
const wchar_t* const WindowClass = L"SovereignRealmsRunner";

bool LoadPng(int Id, FImage& Out)
{
	const void* Bytes = nullptr;
	size_t Size = 0;
	return Resource(nullptr, Id, Bytes, Size) && DecodeImage(Bytes, Size, Out);
}

void AddFont(int Id)
{
	const void* Bytes = nullptr;
	size_t Size = 0;
	if (Resource(nullptr, Id, Bytes, Size))
	{
		DWORD Count = 0;
		AddFontMemResourceEx(const_cast<void*>(Bytes), DWORD(Size), nullptr, &Count);
	}
}

// ---- the app
struct FApp
{
	HWND Window = nullptr;
	FCanvas Canvas;
	FArt Art;
	FPainter Painter;
	FRunner Runner;
	LARGE_INTEGER Freq = {}, Start = {};
	double ReadyAt = -1.;
	HANDLE Ready = nullptr;
	PROCESS_INFORMATION Game = {};
	DWORD GamePid = 0;
	bool bQuit = false;
	bool KeyWas[256] = {};
	int SavedBest = 0;
	std::wstring BestFile, SettingsIni;

	double Now() const
	{
		LARGE_INTEGER T;
		QueryPerformanceCounter(&T);
		return double(T.QuadPart - Start.QuadPart) / double(Freq.QuadPart);
	}

	bool KeyPressed(int Vk, bool bDown)
	{
		const bool bWas = KeyWas[Vk];
		KeyWas[Vk] = bDown;
		return bDown && !bWas;
	}

	/** The keys, whichever of the two windows (this one, the game's) has the focus. */
	void ReadKeys(int& Jumps, bool& bDown, bool& bEnter, bool& bEscape)
	{
		HWND Fg = GetForegroundWindow();
		DWORD Pid = 0;
		GetWindowThreadProcessId(Fg, &Pid);
		const bool bOurs = Fg == Window || (GamePid && Pid == GamePid);
		auto Held = [&](int Vk) { return bOurs && (GetAsyncKeyState(Vk) & 0x8000) != 0; };
		Jumps = 0;
		for (int Vk : { VK_SPACE, VK_UP, int('W') })
		{
			Jumps += KeyPressed(Vk, Held(Vk)) ? 1 : 0;
		}
		bDown = Held(VK_DOWN) || Held('S');
		bEnter = KeyPressed(VK_RETURN, Held(VK_RETURN));
		bEscape = KeyPressed(VK_ESCAPE, Held(VK_ESCAPE));
	}

	void Frame()
	{
		RECT Client;
		GetClientRect(Window, &Client);
		const int W = Client.right, H = Client.bottom;
		if (W <= 0 || H <= 0) { return; }
		if (Canvas.W != W || Canvas.H != H)
		{
			HDC Screen = GetDC(Window);
			Canvas.Destroy();
			Canvas.Create(Screen, W, H);
			ReleaseDC(Window, Screen);
		}

		const double T = Now();
		int Jumps;
		bool bDown, bEnter, bEscape;
		ReadKeys(Jumps, bDown, bEnter, bEscape);

		// the game's title is up: the hand-over (at once, unless he is being played: then on Enter)
		if (ReadyAt < 0. && Ready && WaitForSingleObject(Ready, 0) == WAIT_OBJECT_0)
		{
			ReadyAt = T;
		}
		if (bEscape || (ReadyAt >= 0. && (!Runner.bPlayer || bEnter)))
		{
			bQuit = true;
			return;
		}

		Painter.Paint(Canvas, Art, Runner, T, Jumps, bDown, ReadyAt >= 0. ? EWords::PressEnter : EWords::Loading, ReadyAt);
		HDC Dc = GetDC(Window);
		BitBlt(Dc, 0, 0, W, H, Canvas.Dc, 0, 0, SRCCOPY);
		ReleaseDC(Window, Dc);
	}
	void LoadBest()
	{
		SavedBest = int(GetPrivateProfileIntW(L"VLRunner", L"Best", 0, SettingsIni.c_str()));
		if (FILE* F = _wfopen(BestFile.c_str(), L"rb"))
		{
			int V = 0;
			if (fscanf(F, "%d", &V) == 1) { SavedBest = std::max(SavedBest, V); }
			fclose(F);
		}
		Runner.Best = SavedBest;
	}

	void SaveBest()
	{
		if (Runner.Best > SavedBest)
		{
			if (FILE* F = _wfopen(BestFile.c_str(), L"wb"))
			{
				fprintf(F, "%d\n", Runner.Best);
				fclose(F);
			}
		}
	}

	/** The game's window, to hand the focus to. */
	HWND GameWindow() const
	{
		struct FFind { DWORD Pid; HWND Found; } Find = { GamePid, nullptr };
		EnumWindows([](HWND Hw, LPARAM L) -> BOOL
		{
			FFind* F = reinterpret_cast<FFind*>(L);
			DWORD Pid = 0;
			GetWindowThreadProcessId(Hw, &Pid);
			if (Pid == F->Pid && IsWindowVisible(Hw)) { F->Found = Hw; return FALSE; }
			return TRUE;
		}, reinterpret_cast<LPARAM>(&Find));
		return Find.Found;
	}
};

FApp* GApp = nullptr;

LRESULT CALLBACK WndProc(HWND Hw, UINT Msg, WPARAM W, LPARAM L)
{
	switch (Msg)
	{
	case WM_CLOSE: if (GApp) { GApp->bQuit = true; } return 0;
	case WM_ERASEBKGND: return 1;
	case WM_SETCURSOR: if (LOWORD(L) == HTCLIENT) { SetCursor(nullptr); return TRUE; } break;
	case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_CHAR: if (W != VK_F4) { return 0; } break;     // (read by GetAsyncKeyState; Alt+F4 still closes)
	}
	return DefWindowProcW(Hw, Msg, W, L);
}

std::wstring Dir(const std::wstring& Path) { return Path.substr(0, Path.find_last_of(L"\\/")); }
bool Exists(const std::wstring& Path) { return GetFileAttributesW(Path.c_str()) != INVALID_FILE_ATTRIBUTES; }

/** What came after the exe's own name on the command line. */
std::wstring Args()
{
	const wchar_t* C = GetCommandLineW();
	if (*C == L'"') { ++C; while (*C && *C != L'"') { ++C; } if (*C) { ++C; } }
	else { while (*C && *C != L' ' && *C != L'\t') { ++C; } }
	while (*C == L' ' || *C == L'\t') { ++C; }
	return C;
}
}

int WINAPI wWinMain(HINSTANCE Instance, HINSTANCE, PWSTR, int)
{
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	wchar_t Self[MAX_PATH];
	GetModuleFileNameW(nullptr, Self, MAX_PATH);
	const std::wstring Root = Dir(Self);
	std::wstring Exe = Root + L"\\SovereignRealms\\Binaries\\Win64\\SovereignRealms-Win64-Shipping.exe";
	if (!Exists(Exe)) { Exe = Root + L"\\SovereignRealms\\Binaries\\Win64\\SovereignRealms.exe"; }
	if (!Exists(Exe))
	{
		MessageBoxW(nullptr, (L"The game is missing: " + Exe).c_str(), L"Sovereign Realms", MB_ICONERROR);
		return 1;
	}
	const std::wstring Extra = Args();
	std::wstring Lower = Extra;
	for (wchar_t& Ch : Lower) { Ch = wchar_t(towlower(Ch)); }
	const bool bRunner = Lower.find(L"-unattended") == std::wstring::npos && Lower.find(L"-vlnorunner") == std::wstring::npos && Lower.find(L"-server") == std::wstring::npos;

	FApp App;
	GApp = &App;
	QueryPerformanceFrequency(&App.Freq);
	QueryPerformanceCounter(&App.Start);
	App.Runner.Random.Seed = uint32_t(App.Start.QuadPart) | 1u;
	App.BestFile = Root + L"\\SovereignRealms\\Saved\\RunnerBest.txt";
	App.SettingsIni = Root + L"\\SovereignRealms\\Saved\\Config\\Windows\\GameUserSettings.ini";

	if (bRunner)
	{
		// the window first (the runner on screen as soon as can be), then the game behind it
		WNDCLASSEXW Class = { sizeof(Class) };
		Class.lpfnWndProc = WndProc;
		Class.hInstance = Instance;
		Class.hIcon = LoadIconW(Instance, MAKEINTRESOURCEW(IDI_APP));
		Class.hIconSm = Class.hIcon;
		Class.lpszClassName = WindowClass;
		RegisterClassExW(&Class);
		HMONITOR Monitor = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
		MONITORINFO Info = { sizeof(Info) };
		GetMonitorInfoW(Monitor, &Info);
		const RECT& R = Info.rcMonitor;
		App.Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_APPWINDOW, WindowClass, L"Sovereign Realms", WS_POPUP | WS_VISIBLE, R.left, R.top, R.right - R.left, R.bottom - R.top,
			nullptr, nullptr, Instance, nullptr);
		SetForegroundWindow(App.Window);
		App.LoadBest();
		AddFont(IDR_ROBOTO_BOLD);
		AddFont(IDR_ROBOTO_REGULAR);
		App.Frame();      // (the night-blue, the ground and the words: before the art is even read)

		CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		LoadPng(IDR_KING_RUN, App.Art.Run);
		LoadPng(IDR_RUNNER_PROPS, App.Art.PropSheet);
		LoadPng(IDR_KING_CROUCH, App.Art.Crouch);
		LoadPng(IDR_EMBLEM, App.Art.EmblemSrc);
		App.Ready = CreateEventW(nullptr, TRUE, FALSE, ReadyEvent);
	}

	std::wstring Command = L"\"" + Exe + L"\" SovereignRealms";
	if (!Extra.empty()) { Command += L" " + Extra; }
	STARTUPINFOW Startup = { sizeof(Startup) };
	std::vector<wchar_t> Buffer(Command.begin(), Command.end());
	Buffer.push_back(0);
	if (!CreateProcessW(Exe.c_str(), Buffer.data(), nullptr, nullptr, FALSE, 0, nullptr, (Root + L"\\SovereignRealms\\Binaries\\Win64").c_str(), &Startup, &App.Game))
	{
		MessageBoxW(App.Window, L"The game could not be started.", L"Sovereign Realms", MB_ICONERROR);
		return 1;
	}
	App.GamePid = App.Game.dwProcessId;
	if (!bRunner)
	{
		// (as the engine's bootstrap: wait for the game and pass on its exit code)
		WaitForSingleObject(App.Game.hProcess, INFINITE);
		DWORD Code = 0;
		GetExitCodeProcess(App.Game.hProcess, &Code);
		return int(Code);
	}

	while (!App.bQuit)
	{
		MSG Msg;
		while (PeekMessageW(&Msg, nullptr, 0, 0, PM_REMOVE))
		{
			TranslateMessage(&Msg);
			DispatchMessageW(&Msg);
		}
		if (WaitForSingleObject(App.Game.hProcess, 0) == WAIT_OBJECT_0)
		{
			break;      // (the game is gone: so is this)
		}
		// (no word from the game in two minutes, with its window up: an older build, or no loading screen; hand over)
		if (App.Now() > 120. && App.ReadyAt < 0. && App.GameWindow())
		{
			break;
		}
		App.Frame();
		if (FAILED(DwmFlush()))
		{
			Sleep(8);
		}
	}

	App.SaveBest();
	if (HWND GameWin = App.GameWindow())
	{
		AllowSetForegroundWindow(App.GamePid);
		SetForegroundWindow(GameWin);
	}
	DestroyWindow(App.Window);
	return 0;
}
