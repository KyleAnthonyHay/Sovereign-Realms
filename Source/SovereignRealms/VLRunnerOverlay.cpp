#include "VLRunnerOverlay.h"
#include "SovereignRealms.h"

#if PLATFORM_WINDOWS

#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string>
#include <vector>
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/WindowsHWrapper.h"
#include <wincodec.h>
#include "VLRunnerGdi.inl"

namespace VLRunnerOverlayImpl
{
	namespace G = VLRunnerGdi;

	// the launcher's resource ids (Tools/windows/launcher/resource.h): the art is read from its exe when there is one
	constexpr int IdKingRun = 101, IdKingCrouch = 102, IdProps = 103, IdEmblem = 104, IdRobotoBold = 105, IdRobotoRegular = 106;
	constexpr double FadeSeconds = 0.25;
	constexpr double EnterGrace = 0.25;         // an Enter counts this long after "PRESS ENTER TO PLAY" came up
	const wchar_t* const WindowClass = L"SovereignRealmsLoadOverlay";      // (not the launcher's SovereignRealmsRunner: VLLoadingScreen looks for that one)

	/** What the game thread and the overlay's thread share. */
	struct FShared
	{
		std::atomic<uint32> ShowGen{ 0 };       // bumped by each Show
		std::atomic<bool> bFade{ false };
		std::atomic<bool> bShown{ false };      // up or fading (set by Show at once, cleared when the fade is done)
		std::atomic<uintptr_t> GameWindow{ 0 };
		std::atomic<int32> Phase{ 0 }, Words{ 0 }, Enters{ 0 }, PadJumps{ 0 }, Best{ 0 };
		std::atomic<bool> bPadDown{ false };
		std::atomic<bool> bQuit{ false };
	};
	FShared S;

	std::wstring LauncherExe, ArtDir, FontDir;
	HANDLE Wake = nullptr, Ready = nullptr;
	std::atomic<bool> bAvailable{ false };
	bool bAnyFocus = false;     // -VLOverlayAnyFocus: the keys whatever window has the focus (a test driving it with injected keys)

	bool ReadFileBytes(const std::wstring& Path, std::vector<uint8_t>& Out)
	{
		HANDLE File = CreateFileW(Path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (File == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		LARGE_INTEGER Size = {};
		bool bOk = GetFileSizeEx(File, &Size) && Size.QuadPart > 0 && Size.QuadPart < (64ll << 20);
		if (bOk)
		{
			Out.resize(size_t(Size.QuadPart));
			DWORD Got = 0;
			bOk = ReadFile(File, Out.data(), DWORD(Out.size()), &Got, nullptr) && Got == Out.size();
		}
		CloseHandle(File);
		return bOk;
	}

	/** An image: from the launcher's exe if it has it, else the PNG of SourceArt/UI (a development checkout). */
	bool LoadImageFrom(HMODULE Launcher, int Id, const wchar_t* File, G::FImage& Out)
	{
		const void* Bytes = nullptr;
		size_t Size = 0;
		if (Launcher && G::Resource(Launcher, Id, Bytes, Size) && G::DecodeImage(Bytes, Size, Out))
		{
			return true;
		}
		std::vector<uint8_t> Data;
		return ReadFileBytes(ArtDir + L"\\" + File, Data) && G::DecodeImage(Data.data(), Data.size(), Out);
	}

	void AddFontFrom(HMODULE Launcher, int Id, const wchar_t* File)
	{
		const void* Bytes = nullptr;
		size_t Size = 0;
		DWORD Count = 0;
		if (Launcher && G::Resource(Launcher, Id, Bytes, Size))
		{
			AddFontMemResourceEx(const_cast<void*>(Bytes), DWORD(Size), nullptr, &Count);
			return;
		}
		std::vector<uint8_t> Data;
		if (ReadFileBytes(FontDir + L"\\" + File, Data))
		{
			AddFontMemResourceEx(Data.data(), DWORD(Data.size()), nullptr, &Count);       // (GDI keeps its own copy)
		}
	}

	LRESULT CALLBACK WndProc(HWND Hw, UINT Msg, WPARAM W, LPARAM L)
	{
		switch (Msg)
		{
		case WM_ERASEBKGND: return 1;
		case WM_MOUSEACTIVATE: return MA_NOACTIVATE;        // (a click never takes the focus from the game's window)
		case WM_SETCURSOR: if (LOWORD(L) == HTCLIENT) { SetCursor(nullptr); return TRUE; } break;
		case WM_CLOSE: return 0;
		}
		return DefWindowProcW(Hw, Msg, W, L);
	}

	class FOverlayThread : public FRunnable
	{
	public:
		virtual uint32 Run() override
		{
			CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
			using FSetDpi = void*(WINAPI*)(void*);
			if (FSetDpi SetDpi = reinterpret_cast<FSetDpi>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"))))
			{
				SetDpi(reinterpret_cast<void*>(intptr_t(-4)));      // (PER_MONITOR_AWARE_V2: the game's pixels, as its own window has them)
			}
			using FDwmFlush = HRESULT(WINAPI*)();
			HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
			FlushDwm = Dwm ? reinterpret_cast<FDwmFlush>(reinterpret_cast<void*>(GetProcAddress(Dwm, "DwmFlush"))) : nullptr;

			HMODULE Launcher = LauncherExe.empty() ? nullptr : LoadLibraryExW(LauncherExe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
			LoadImageFrom(Launcher, IdKingRun, L"T_UI_KingRun.png", Art.Run);
			LoadImageFrom(Launcher, IdProps, L"T_UI_RunnerProps.png", Art.PropSheet);
			LoadImageFrom(Launcher, IdKingCrouch, L"T_UI_KingCrouchRun.png", Art.Crouch);
			LoadImageFrom(Launcher, IdEmblem, L"T_UI_Emblem.png", Art.EmblemSrc);
			AddFontFrom(Launcher, IdRobotoBold, L"Roboto-Bold.ttf");
			AddFontFrom(Launcher, IdRobotoRegular, L"Roboto-Regular.ttf");
			const bool bFromLauncher = Launcher != nullptr;
			if (Launcher)
			{
				FreeLibrary(Launcher);
			}

			WNDCLASSEXW Class = { sizeof(Class) };
			Class.lpfnWndProc = WndProc;
			Class.hInstance = GetModuleHandleW(nullptr);
			Class.lpszClassName = WindowClass;
			RegisterClassExW(&Class);
			Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, WindowClass, L"Sovereign Realms", WS_POPUP,
				0, 0, 16, 16, nullptr, nullptr, Class.hInstance, nullptr);
			if (Window)
			{
				SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA);
			}
			const bool bOk = Window && Art.Ok();
			UE_LOG(LogSovereignRealms, Log, TEXT("runner overlay: %s (art from %s)"), bOk ? TEXT("ready") : TEXT("NOT available"),
				bFromLauncher ? TEXT("the launcher's exe") : *FString(ArtDir.c_str()));
			bAvailable = bOk;
			SetEvent(Ready);
			if (bOk)
			{
				Loop();
			}
			if (Window)
			{
				DestroyWindow(Window);
				Window = nullptr;
			}
			Canvas.Destroy();
			CoUninitialize();
			return 0;
		}

		virtual void Stop() override
		{
			S.bQuit = true;
			if (Wake)
			{
				SetEvent(Wake);
			}
		}

	private:
		HRESULT(WINAPI* FlushDwm)() = nullptr;
		HWND Window = nullptr;
		G::FArt Art;
		G::FCanvas Canvas;
		G::FPainter Painter;
		G::FRunner Runner;
		LARGE_INTEGER Freq = {}, Start = {};
		bool KeyWas[256] = {};

		// this run
		bool bActive = false, bVisible = false, bTopmost = false;
		RECT Placed = {};
		double RunStart = 0., FadeAt = -1., WordsT = 0., LastFrame = -1.;
		int32 SeenWords = 0;
		std::vector<float> Frames[int32(VLRunnerOverlay::EPhase::Count)];

		double Now() const
		{
			LARGE_INTEGER T;
			QueryPerformanceCounter(&T);
			return double(T.QuadPart - Start.QuadPart) / double(Freq.QuadPart);
		}

		static bool Held(int Vk) { return (GetAsyncKeyState(Vk) & 0x8000) != 0; }

		bool Pressed(int Vk, bool bDown)
		{
			const bool bWas = KeyWas[Vk];
			KeyWas[Vk] = bDown;
			return bDown && !bWas;
		}

		/** Where it goes: over the game window's client area (none yet: the primary monitor). False: nowhere (minimised). */
		static bool Target(HWND Game, RECT& R)
		{
			if (Game && IsWindow(Game))
			{
				if (IsIconic(Game))
				{
					return false;
				}
				RECT Client = {};
				POINT At = { 0, 0 };
				GetClientRect(Game, &Client);
				ClientToScreen(Game, &At);
				R = { At.x, At.y, At.x + Client.right, At.y + Client.bottom };
				return Client.right > 0 && Client.bottom > 0;
			}
			MONITORINFO Info = { sizeof(Info) };
			GetMonitorInfoW(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &Info);
			R = Info.rcMonitor;
			return true;
		}

		void NewRun()
		{
			Runner = G::FRunner();
			LARGE_INTEGER T;
			QueryPerformanceCounter(&T);
			Runner.Random.Seed = uint32_t(T.QuadPart) | 1u;
			Runner.Best = S.Best.load();
			RunStart = Now();
			LastFrame = -1.;
			SeenWords = S.Words.load();
			WordsT = 0.;
			for (int Vk = 0; Vk < 256; ++Vk)
			{
				KeyWas[Vk] = Held(Vk);      // (a key already down, the Enter that started the match, is not a press)
			}
			for (std::vector<float>& F : Frames)
			{
				F.clear();
			}
			bActive = true;
			S.bShown = true;
		}

		void LogFrames() const
		{
			static const TCHAR* const Names[] = { TEXT("preload"), TEXT("load"), TEXT("warm-up"), TEXT("enter"), TEXT("hand-off") };
			FString Line;
			int32 Total = 0, Over = 0;
			float Worst = 0.f;
			for (int32 p = 0; p < int32(VLRunnerOverlay::EPhase::Count); ++p)
			{
				const std::vector<float>& F = Frames[p];
				if (F.empty())
				{
					continue;
				}
				double Sum = 0.;
				float Max = 0.f;
				int32 Slow = 0;
				for (float Ms : F)
				{
					Sum += Ms;
					Max = FMath::Max(Max, Ms);
					Slow += Ms > 50.f ? 1 : 0;
				}
				Total += int32(F.size());
				Over += Slow;
				Worst = FMath::Max(Worst, Max);
				Line += FString::Printf(TEXT("; %s %d frames, mean %.1f ms, worst %.1f ms, over 50 ms %d"), Names[p], int32(F.size()), Sum / F.size(), Max, Slow);
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("runner overlay: down after %.1f s, %d frames, worst %.1f ms, %d over 50 ms%s"), Now() - RunStart, Total, Worst, Over, *Line);
		}

		void Loop()
		{
			QueryPerformanceFrequency(&Freq);
			QueryPerformanceCounter(&Start);
			uint32 SeenGen = S.ShowGen.load();
			while (!S.bQuit.load())
			{
				MSG Msg;
				while (PeekMessageW(&Msg, nullptr, 0, 0, PM_REMOVE))
				{
					TranslateMessage(&Msg);
					DispatchMessageW(&Msg);
				}
				const uint32 Gen = S.ShowGen.load();
				if (Gen != SeenGen)
				{
					SeenGen = Gen;
					if (!bActive)
					{
						NewRun();
					}
					FadeAt = -1.;
					SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA);
				}
				if (!bActive)
				{
					S.bFade = false;        // (nothing up to fade)
					if (bVisible)
					{
						ShowWindow(Window, SW_HIDE);
						bVisible = false;
					}
					WaitForSingleObject(Wake, 50);
					continue;
				}
				const double T = Now();
				if (S.bFade.load() && FadeAt < 0.)
				{
					FadeAt = T;
				}

				// over the game's window (minimised: hidden). While this game has the focus it is topmost; while another
				// window has it (alt-tabbed away, a system pop-up) it sits just above the game's window in the Z order, so
				// whatever is over the game stays over it, and the game's window itself never shows through.
				HWND Fg = GetForegroundWindow();
				DWORD FgPid = 0;
				GetWindowThreadProcessId(Fg, &FgPid);
				const bool bOursFg = Fg && FgPid == GetCurrentProcessId();
				const HWND Game = reinterpret_cast<HWND>(S.GameWindow.load());
				RECT R = {};
				const bool bWant = Target(Game, R);
				if (bWant)
				{
					const bool bMoved = !bVisible || !EqualRect(&R, &Placed);
					if (bOursFg && (bMoved || !bTopmost))
					{
						SetWindowPos(Window, HWND_TOPMOST, R.left, R.top, R.right - R.left, R.bottom - R.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
						bTopmost = true;
					}
					else if (!bOursFg && Game && IsWindow(Game) && (bMoved || bTopmost || GetWindow(Game, GW_HWNDPREV) != Window))
					{
						if (bTopmost)
						{
							SetWindowPos(Window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
							bTopmost = false;
						}
						HWND Above = GetWindow(Game, GW_HWNDPREV);
						if (!Above || (GetWindowLongW(Above, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
						{
							Above = HWND_TOP;
						}
						SetWindowPos(Window, Above, R.left, R.top, R.right - R.left, R.bottom - R.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
					}
					else if (bMoved)
					{
						SetWindowPos(Window, nullptr, R.left, R.top, R.right - R.left, R.bottom - R.top, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
					}
					Placed = R;
					bVisible = true;
				}
				else if (bVisible)
				{
					ShowWindow(Window, SW_HIDE);
					bVisible = false;
				}
				const bool bKeys = bOursFg || bAnyFocus;

				// the keys (only while this game has the focus: not what is typed elsewhere), and the pad's from the game thread
				int Jumps = S.PadJumps.exchange(0);
				bool bDown = S.bPadDown.load();
				for (int Vk : { VK_SPACE, VK_UP, int('W') })
				{
					Jumps += Pressed(Vk, bKeys && Held(Vk)) ? 1 : 0;
				}
				bDown |= bKeys && (Held(VK_DOWN) || Held('S'));
				const int32 Words = S.Words.load();
				if (Words != SeenWords)
				{
					SeenWords = Words;
					WordsT = T;
				}
				if (Pressed(VK_RETURN, bKeys && Held(VK_RETURN)) && Words == int32(VLRunnerOverlay::EWords::PressEnter) && T - WordsT >= EnterGrace)
				{
					++S.Enters;
				}

				// the frame
				const int W = R.right - R.left, H = R.bottom - R.top;
				if (W > 0 && H > 0 && (Canvas.W != W || Canvas.H != H))
				{
					HDC Screen = GetDC(Window);
					Canvas.Destroy();
					Canvas.Create(Screen, W, H);
					ReleaseDC(Window, Screen);
				}
				if (Canvas.W > 0)
				{
					Painter.Paint(Canvas, Art, Runner, T - RunStart, Jumps, bDown, G::EWords(Words), WordsT - RunStart);
					if (bVisible)
					{
						HDC Dc = GetDC(Window);
						BitBlt(Dc, 0, 0, Canvas.W, Canvas.H, Canvas.Dc, 0, 0, SRCCOPY);
						ReleaseDC(Window, Dc);
					}
				}
				if (Runner.Best > S.Best.load())
				{
					S.Best.store(Runner.Best);
				}
				if (LastFrame >= 0.)
				{
					Frames[FMath::Clamp(S.Phase.load(), 0, int32(VLRunnerOverlay::EPhase::Count) - 1)].push_back(float((T - LastFrame) * 1000.));
				}
				LastFrame = T;

				// the fade: the game's own frames come through it
				if (FadeAt >= 0.)
				{
					const double A = 1. - (T - FadeAt) / FadeSeconds;
					if (A <= 0.)
					{
						ShowWindow(Window, SW_HIDE);
						bVisible = false;
						bActive = false;
						LogFrames();
						S.bFade = false;
						S.bShown = false;
						continue;
					}
					SetLayeredWindowAttributes(Window, 0, BYTE(FMath::Clamp(int32(A * 255.), 0, 255)), LWA_ALPHA);
				}

				// paced by the desktop's compositor (the screen's rate), never by the game
				if (!(bVisible && FlushDwm && SUCCEEDED(FlushDwm())))
				{
					Sleep(8);
				}
			}
		}
	};

	FOverlayThread* Runnable = nullptr;
	FRunnableThread* Thread = nullptr;
}

#include "Windows/HideWindowsPlatformTypes.h"

bool VLRunnerOverlay::Init()
{
	using namespace VLRunnerOverlayImpl;
	if (Thread)
	{
		return bAvailable.load();
	}
	LauncherExe = *FPaths::ConvertRelativePathToFull(FPaths::RootDir() / TEXT("SovereignRealms.exe")).Replace(TEXT("/"), TEXT("\\"));
	ArtDir = *FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("SourceArt/UI")).Replace(TEXT("/"), TEXT("\\"));
	FontDir = *FPaths::ConvertRelativePathToFull(FPaths::EngineContentDir() / TEXT("Slate/Fonts")).Replace(TEXT("/"), TEXT("\\"));
	bAnyFocus = FParse::Param(FCommandLine::Get(), TEXT("VLOverlayAnyFocus"));
	if (!FPaths::FileExists(LauncherExe.c_str()))
	{
		LauncherExe.clear();
	}
	Wake = CreateEventW(nullptr, 0, 0, nullptr);
	Ready = CreateEventW(nullptr, 1, 0, nullptr);
	Runnable = new FOverlayThread();
	Thread = FRunnableThread::Create(Runnable, TEXT("VLRunnerOverlay"), 256 * 1024, TPri_Highest);
	if (!Thread)
	{
		delete Runnable;
		Runnable = nullptr;
		return false;
	}
	WaitForSingleObject(Ready, 3000);
	return bAvailable.load();
}

void VLRunnerOverlay::Shutdown()
{
	using namespace VLRunnerOverlayImpl;
	if (Thread)
	{
		Thread->Kill(true);      // (Stop, then waits)
		delete Thread;
		Thread = nullptr;
	}
	delete Runnable;
	Runnable = nullptr;
	bAvailable = false;
}

bool VLRunnerOverlay::IsAvailable() { return VLRunnerOverlayImpl::bAvailable.load(); }

void VLRunnerOverlay::Show(void* GameWindow, int32 Best)
{
	using namespace VLRunnerOverlayImpl;
	if (!bAvailable.load())
	{
		return;
	}
	S.GameWindow = reinterpret_cast<uintptr_t>(GameWindow);
	if (!S.bShown.load())
	{
		S.Best = Best;
		S.Words = int32(EWords::Loading);
		S.Enters = 0;
		S.PadJumps = 0;
		S.bPadDown = false;
	}
	S.bFade = false;
	S.bShown = true;
	++S.ShowGen;
	SetEvent(Wake);
}

void VLRunnerOverlay::FadeOut()
{
	VLRunnerOverlayImpl::S.bFade = true;
}

bool VLRunnerOverlay::IsShown() { return VLRunnerOverlayImpl::S.bShown.load(); }
void VLRunnerOverlay::SetPhase(EPhase Phase) { VLRunnerOverlayImpl::S.Phase = int32(Phase); }
void VLRunnerOverlay::SetWords(EWords Words) { VLRunnerOverlayImpl::S.Words = int32(Words); }
int32 VLRunnerOverlay::TakeEnters() { return VLRunnerOverlayImpl::S.Enters.exchange(0); }
void VLRunnerOverlay::AddJump() { ++VLRunnerOverlayImpl::S.PadJumps; }
void VLRunnerOverlay::SetDown(bool bDown) { VLRunnerOverlayImpl::S.bPadDown = bDown; }
int32 VLRunnerOverlay::GetBest() { return VLRunnerOverlayImpl::S.Best.load(); }

#else

bool VLRunnerOverlay::Init() { return false; }
void VLRunnerOverlay::Shutdown() {}
bool VLRunnerOverlay::IsAvailable() { return false; }
void VLRunnerOverlay::Show(void*, int32) {}
void VLRunnerOverlay::FadeOut() {}
bool VLRunnerOverlay::IsShown() { return false; }
void VLRunnerOverlay::SetPhase(EPhase) {}
void VLRunnerOverlay::SetWords(EWords) {}
int32 VLRunnerOverlay::TakeEnters() { return 0; }
void VLRunnerOverlay::AddJump() {}
void VLRunnerOverlay::SetDown(bool) {}
int32 VLRunnerOverlay::GetBest() { return 0; }

#endif
