// The runner in plain Win32 + GDI: King David's run (VLLoadingScreen.cpp's SVLLoadingScreen, step for step), drawn by
// hand into a 32-bit DIB, the words by GDI. No engine types: it is shared by the launcher (Tools/windows/launcher, its
// own exe, no engine) and the game's loading overlay (VLRunnerOverlay.cpp, a window on a thread of its own), so the
// runner a player sees before the engine is up and while a map loads is the one same code.
//
// The includer brings <windows.h> (and <wincodec.h> for the PNGs), <cmath>, <vector>, and a type int32. Everything is
// in the namespace VLRunnerGdi (FImage, FCanvas... are also engine names).
#pragma once
#include "VLLoadingArt.inl"

namespace VLRunnerGdi
{
	using namespace VLLoadingArt;

	// ---- the runner's numbers: VLLoadingScreen.cpp's (u: the ground's pixels; 640 u across the screen at 1080p)
	constexpr float BaseSpeed = 140.f, TopSpeed = 320.f, SpeedGain = 4.5f;
	constexpr float JumpSpeed = 365.f, Gravity = 1110.f;
	constexpr float DiveGravity = 3.f;
	constexpr float JumpBuffer = 0.12f;
	constexpr float StumbleSeconds = 1.f;
	constexpr float CrowHeight = 56.f, ArrowHeight = 9.f;
	constexpr float CrowSpeed = 45.f, ArrowSpeed = 120.f;
	constexpr float SimStep = 1.f / 120.f;

	inline float Clampf(float V, float Lo, float Hi) { return V < Lo ? Lo : V > Hi ? Hi : V; }
	inline int Clampi(int V, int Lo, int Hi) { return V < Lo ? Lo : V > Hi ? Hi : V; }
	inline float Roundf(float V) { return std::floor(V + 0.5f); }
	inline float Maxf(float A, float B) { return A > B ? A : B; }
	inline float Minf(float A, float B) { return A < B ? A : B; }

	inline uint32_t Hash(uint32_t X)
	{
		X ^= X >> 16; X *= 0x7feb352dU; X ^= X >> 15; X *= 0x846ca68bU; X ^= X >> 16;
		return X;
	}

	/** FRandomStream's generator, near enough: a seeded LCG. */
	struct FRandom
	{
		uint32_t Seed = 1;
		float FRand() { Seed = Seed * 196314165U + 907633515U; return float(Seed >> 8) / 16777216.f; }
		float Range(float A, float B) { return A + (B - A) * FRand(); }
	};

	struct FColorB { uint8_t B, G, R, A; };

	/** An image, BGRA, straight alpha. */
	struct FImage
	{
		int W = 0, H = 0;
		std::vector<FColorB> Px;
	};

	/** A PNG (or any WIC format) in memory, decoded. (The two GUIDs are spelled out: no windowscodecs.lib needed.) */
	inline bool DecodeImage(const void* Bytes, size_t Size, FImage& Out)
	{
		static const GUID ClsidFactory = { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };      // CLSID_WICImagingFactory
		static const GUID Bgra32 = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f } };             // GUID_WICPixelFormat32bppBGRA
		if (!Bytes || Size == 0)
		{
			return false;
		}
		IWICImagingFactory* Factory = nullptr;
		if (FAILED(CoCreateInstance(ClsidFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), reinterpret_cast<void**>(&Factory))) || !Factory)
		{
			return false;
		}
		IWICStream* Stream = nullptr;
		IWICBitmapDecoder* Decoder = nullptr;
		IWICBitmapFrameDecode* Frame = nullptr;
		IWICFormatConverter* Converter = nullptr;
		bool bOk = SUCCEEDED(Factory->CreateStream(&Stream)) && SUCCEEDED(Stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(Bytes)), DWORD(Size)))
			&& SUCCEEDED(Factory->CreateDecoderFromStream(Stream, nullptr, WICDecodeMetadataCacheOnDemand, &Decoder))
			&& SUCCEEDED(Decoder->GetFrame(0, &Frame)) && SUCCEEDED(Factory->CreateFormatConverter(&Converter))
			&& SUCCEEDED(Converter->Initialize(Frame, Bgra32, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
		if (bOk)
		{
			UINT IW = 0, IH = 0;
			Converter->GetSize(&IW, &IH);
			Out.W = int(IW);
			Out.H = int(IH);
			Out.Px.resize(size_t(IW) * IH);
			bOk = SUCCEEDED(Converter->CopyPixels(nullptr, IW * 4, IW * IH * 4, reinterpret_cast<BYTE*>(Out.Px.data())));
		}
		if (Converter) { Converter->Release(); }
		if (Frame) { Frame->Release(); }
		if (Decoder) { Decoder->Release(); }
		if (Stream) { Stream->Release(); }
		Factory->Release();
		return bOk;
	}

	/** An RCDATA resource of Module (nullptr: this exe). */
	inline bool Resource(HMODULE Module, int Id, const void*& Bytes, size_t& Size)
	{
		HRSRC Res = FindResourceW(Module, MAKEINTRESOURCEW(Id), MAKEINTRESOURCEW(10));      // (RT_RCDATA)
		HGLOBAL Data = Res ? LoadResource(Module, Res) : nullptr;
		Bytes = Data ? LockResource(Data) : nullptr;
		Size = Res ? size_t(SizeofResource(Module, Res)) : 0;
		return Bytes && Size > 0;
	}

	// ---- the frame: a top-down 32-bit DIB the size of the window, drawn into by hand, the words by GDI
	struct FCanvas
	{
		int W = 0, H = 0;
		uint32_t* Bits = nullptr;
		HDC Dc = nullptr;
		HBITMAP Bitmap = nullptr;
		HGDIOBJ Old = nullptr;

		void Create(HDC Screen, int InW, int InH)
		{
			W = InW;
			H = InH;
			BITMAPINFO Info = {};
			Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			Info.bmiHeader.biWidth = W;
			Info.bmiHeader.biHeight = -H;
			Info.bmiHeader.biPlanes = 1;
			Info.bmiHeader.biBitCount = 32;
			Info.bmiHeader.biCompression = BI_RGB;
			Dc = CreateCompatibleDC(Screen);
			Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, reinterpret_cast<void**>(&Bits), nullptr, 0);
			Old = SelectObject(Dc, Bitmap);
			SetBkMode(Dc, TRANSPARENT);
		}

		void Destroy()
		{
			if (Dc)
			{
				SelectObject(Dc, Old);
				DeleteObject(Bitmap);
				DeleteDC(Dc);
			}
			*this = FCanvas();
		}

		static uint32_t Pack(int R, int G, int B) { return uint32_t(B) | uint32_t(G) << 8 | uint32_t(R) << 16; }

		/** A box in whole pixels (x, y rounded), blended with Alpha. */
		void Box(float X, float Y, float BW, float BH, int R, int G, int B, float Alpha = 1.f)
		{
			const int X0 = Clampi(int(Roundf(X)), 0, W), Y0 = Clampi(int(Roundf(Y)), 0, H);
			const int X1 = Clampi(int(Roundf(X + BW)), 0, W), Y1 = Clampi(int(Roundf(Y + BH)), 0, H);
			if (Alpha >= 1.f)
			{
				const uint32_t C = Pack(R, G, B);
				for (int y = Y0; y < Y1; ++y)
				{
					uint32_t* Row = Bits + size_t(y) * W;
					for (int x = X0; x < X1; ++x) { Row[x] = C; }
				}
				return;
			}
			const int A = int(Alpha * 256.f);
			for (int y = Y0; y < Y1; ++y)
			{
				uint32_t* Row = Bits + size_t(y) * W;
				for (int x = X0; x < X1; ++x)
				{
					const uint32_t D = Row[x];
					const int DB = D & 255, DG = D >> 8 & 255, DR = D >> 16 & 255;
					Row[x] = Pack(DR + ((R - DR) * A >> 8), DG + ((G - DG) * A >> 8), DB + ((B - DB) * A >> 8));
				}
			}
		}

		/** A cell of a sheet (binary alpha), Scale screen pixels a pixel of it, nearest; tinted. */
		void Sprite(const FImage& Img, int SX, int SY, int SW, int SH, float X, float Y, float Scale, float TR = 1.f, float TG = 1.f, float TB = 1.f)
		{
			const int X0 = int(Roundf(X)), Y0 = int(Roundf(Y));
			const int DW = int(Roundf(SW * Scale)), DH = int(Roundf(SH * Scale));
			for (int dy = 0; dy < DH; ++dy)
			{
				const int y = Y0 + dy;
				if (y < 0 || y >= H) { continue; }
				const int sy = SY + Clampi(int((dy + 0.5f) / Scale), 0, SH - 1);
				uint32_t* Row = Bits + size_t(y) * W;
				for (int dx = 0; dx < DW; ++dx)
				{
					const int x = X0 + dx;
					if (x < 0 || x >= W) { continue; }
					const FColorB& C = Img.Px[size_t(sy) * Img.W + SX + Clampi(int((dx + 0.5f) / Scale), 0, SW - 1)];
					if (C.A >= 128)
					{
						Row[x] = Pack(int(C.R * TR), int(C.G * TG), int(C.B * TB));
					}
				}
			}
		}

		/** An image already at its size, alpha blended (the emblem). */
		void Blend(const FImage& Img, int X0, int Y0)
		{
			for (int y = 0; y < Img.H; ++y)
			{
				if (Y0 + y < 0 || Y0 + y >= H) { continue; }
				uint32_t* Row = Bits + size_t(Y0 + y) * W;
				for (int x = 0; x < Img.W; ++x)
				{
					if (X0 + x < 0 || X0 + x >= W) { continue; }
					const FColorB& C = Img.Px[size_t(y) * Img.W + x];
					if (C.A == 0) { continue; }
					const uint32_t D = Row[X0 + x];
					const int A = C.A, DB = D & 255, DG = D >> 8 & 255, DR = D >> 16 & 255;
					Row[X0 + x] = Pack(DR + ((C.R - DR) * A / 255), DG + ((C.G - DG) * A / 255), DB + ((C.B - DB) * A / 255));
				}
			}
		}
	};

	/** The emblem at Size x Size: an area average of the 256 px source (premultiplied, so its edge stays clean). */
	inline FImage Resample(const FImage& Src, int Size)
	{
		FImage Out;
		Out.W = Out.H = Size;
		Out.Px.resize(size_t(Size) * Size);
		const float K = float(Src.W) / Size;
		for (int y = 0; y < Size; ++y)
		{
			for (int x = 0; x < Size; ++x)
			{
				const int SX0 = int(x * K), SY0 = int(y * K);
				const int SX1 = SX0 + 1 > int((x + 1) * K) ? SX0 + 1 : int((x + 1) * K);
				const int SY1 = SY0 + 1 > int((y + 1) * K) ? SY0 + 1 : int((y + 1) * K);
				double R = 0, G = 0, B = 0, A = 0;
				int N = 0;
				for (int sy = SY0; sy < SY1 && sy < Src.H; ++sy)
				{
					for (int sx = SX0; sx < SX1 && sx < Src.W; ++sx)
					{
						const FColorB& C = Src.Px[size_t(sy) * Src.W + sx];
						const double a = C.A / 255.0;
						R += C.R * a; G += C.G * a; B += C.B * a; A += a;
						++N;
					}
				}
				FColorB& O = Out.Px[size_t(y) * Size + x];
				O.A = uint8_t(N ? Roundf(float(A / N * 255.0)) : 0);
				O.R = uint8_t(A > 0 ? Clampf(float(R / A), 0.f, 255.f) : 0);
				O.G = uint8_t(A > 0 ? Clampf(float(G / A), 0.f, 255.f) : 0);
				O.B = uint8_t(A > 0 ? Clampf(float(B / A), 0.f, 255.f) : 0);
			}
		}
		return Out;
	}

	// ---- the runner: VLLoadingScreen.cpp's SVLLoadingScreen::Advance / Step / Spawn, the keys always live
	struct FObstacle
	{
		int32 Kind = Rock;
		float X = 0.f, Y = 0.f, Speed = 0.f;
	};

	struct FRunner
	{
		FRandom Random;
		std::vector<FObstacle> Obstacles;
		double LastNow = -1.;
		double Scroll = 0.;
		float RunTime = 0.f, RunPhase = 0.f, Score = 0.f, SpawnIn = 0.f;
		float KingY = 0.f, KingVy = 0.f, JumpAsked = 0.f, Stumble = 0.f;
		int32 Best = 0, Waiting = -1;
		bool bPlayer = false, bDucking = false;
		float KingK = 2.f / 3.f, PropK = 5.f / 6.f;

		float PW(int32 Kind) const { return Props[Kind].W * PropK; }
		float PH(int32 Kind) const { return Props[Kind].H * PropK; }
		int32 Frame() const { return KingY > 0.f ? AirFrame : int32(RunPhase) % RunFrames; }

		void Advance(double Now, int Jumps, bool bDown, float WidthU, float KingX)
		{
			if (LastNow < 0.)
			{
				LastNow = Now;
				SpawnIn = WidthU * 0.45f;
			}
			double Left = Now - LastNow;
			Left = Left < 0. ? 0. : Left > 0.25 ? 0.25 : Left;
			LastNow = Now;
			if (Jumps > 0)
			{
				if (!bPlayer)
				{
					bPlayer = true;      // the first key takes him over
					Score = 0.f;
				}
				JumpAsked = JumpBuffer;
			}
			const bool bAuto = !bPlayer;
			while (Left > 0.)
			{
				const float Dt = float(Left < double(SimStep) ? Left : double(SimStep));
				Left -= SimStep;
				Step(Dt, bAuto ? false : bDown, bAuto, WidthU, KingX);
			}
		}

		void Step(float Dt, bool bDown, bool bAuto, float WidthU, float KingX)
		{
			RunTime += Dt;
			const float Speed = Minf(BaseSpeed + SpeedGain * RunTime, TopSpeed);
			Scroll += Speed * Dt;
			Score += Speed * Dt * 0.1f;
			RunPhase = std::fmod(RunPhase + Dt * RunFps * std::sqrt(Speed / BaseSpeed), float(RunFrames));
			Stumble = Maxf(Stumble - Dt, 0.f);
			JumpAsked = Maxf(JumpAsked - Dt, 0.f);

			for (int i = int(Obstacles.size()) - 1; i >= 0; --i)
			{
				FObstacle& Moving = Obstacles[i];
				Moving.X -= (Speed + Moving.Speed) * Dt;
				if (Moving.X + PW(Moving.Kind) < -8.f)
				{
					Obstacles.erase(Obstacles.begin() + i);
				}
			}
			SpawnIn -= Speed * Dt;
			if (SpawnIn <= 0.f)
			{
				Spawn(Speed, WidthU);
			}

			bool bDuckNow = bDown;
			if (bAuto)
			{
				bDuckNow = false;
				for (const FObstacle& Ahead : Obstacles)
				{
					const float Gap = Ahead.X + PW(Ahead.Kind) * 0.5f - (KingX - 3.f);
					if (Ahead.Kind == CrowA)
					{
						bDuckNow |= Ahead.X < KingX + 40.f && Ahead.X + PW(Ahead.Kind) > KingX - 35.f;
					}
					else if (KingY <= 0.f && Gap > -4.f && Gap <= (Speed + Ahead.Speed) * (JumpSpeed / Gravity) + 2.f)
					{
						JumpAsked = JumpBuffer;
					}
				}
			}

			bDucking = bDuckNow && KingY <= 0.f && JumpAsked <= 0.f;
			if (KingY <= 0.f && JumpAsked > 0.f)
			{
				JumpAsked = 0.f;
				KingVy = JumpSpeed;
				KingY = 0.01f;
			}
			if (KingY > 0.f)
			{
				KingVy -= Gravity * (bDuckNow ? DiveGravity : 1.f) * Dt;
				KingY += KingVy * Dt;
				if (KingY <= 0.f)
				{
					KingY = 0.f;
					KingVy = 0.f;
				}
			}

			if (Stumble <= 0.f)
			{
				const FHit& Me = bDucking ? CrouchHit[Frame()] : Hit[Frame()];
				const float Head = Me.Head * KingK;
				for (const FObstacle& Near : Obstacles)
				{
					if (Near.X + 2.f < KingX + Me.Front * KingK && Near.X + PW(Near.Kind) - 2.f > KingX - Me.Back * KingK && Near.Y + 2.f < KingY + Head && Near.Y + PH(Near.Kind) - 2.f > KingY + Me.Foot * KingK)
					{
						Stumble = StumbleSeconds;
						if (bPlayer && int32(Score) > Best) { Best = int32(Score); }
						Score = 0.f;
						RunTime = 0.f;
						break;
					}
				}
			}
			else if (bPlayer)
			{
				Score = 0.f;
			}
			if (bPlayer && int32(Score) > Best)
			{
				Best = int32(Score);
			}
		}

		void Spawn(float Speed, float WidthU)
		{
			FObstacle O;
			O.X = WidthU + 8.f;
			if (Waiting != -1)
			{
				O.Kind = Waiting;
				Waiting = -1;
			}
			else
			{
				const float Roll = Random.FRand();
				O.Kind = Roll < 0.30f ? Rock : Roll < 0.56f ? Barrel : Roll < 0.76f ? Stakes : Roll < 0.89f ? Arrow : CrowA;
			}
			if (O.Kind == Arrow || O.Kind == CrowA)
			{
				O.Speed = O.Kind == Arrow ? ArrowSpeed : CrowSpeed;
				O.Y = O.Kind == Arrow ? ArrowHeight : CrowHeight + Random.Range(0.f, 6.f);
				float Room = 1.e9f;
				for (const FObstacle& Other : Obstacles)
				{
					Room = Minf(Room, O.X - (Other.X + PW(Other.Kind)) - (O.Speed - Other.Speed) * WidthU / (Speed + O.Speed));
				}
				if (Room < Speed * 0.9f)
				{
					Waiting = O.Kind;
					SpawnIn = Speed * 0.9f - Room + 1.f;
					return;
				}
			}
			Obstacles.push_back(O);
			float Width = PW(O.Kind);
			if (O.Kind == Barrel && Random.FRand() < 0.3f)
			{
				FObstacle Second = O;
				Second.X += PW(Barrel) + 1.f;
				Obstacles.push_back(Second);
				Width += PW(Barrel) + 1.f;
			}
			SpawnIn = Width + Speed * Random.Range(0.9f, 2.0f);
		}
	};

	/** The sheets (Run and Props are needed; no crouch sheet: he ducks in his run's frames). */
	struct FArt
	{
		FImage Run, Crouch, PropSheet, EmblemSrc, Emblem;
		bool Ok() const { return Run.W > 0 && PropSheet.W > 0; }
	};

	/** What the words say under the run. */
	enum class EWords { Loading, PressEnter, Starting };

	/** Paints a frame of the runner: VLLoadingScreen.cpp's OnPaint, in the window's pixels. */
	struct FPainter
	{
		HFONT Fonts[4] = {};         // bold and regular at the sizes of the frame (rebuilt with it)
		int FontPx[4] = {};

		~FPainter()
		{
			for (HFONT& F : Fonts)
			{
				if (F) { DeleteObject(F); F = nullptr; }
			}
		}

		HFONT Font(int Slot, int Px, bool bBold)
		{
			if (FontPx[Slot] != Px || !Fonts[Slot])
			{
				if (Fonts[Slot]) { DeleteObject(Fonts[Slot]); }
				Fonts[Slot] = CreateFontW(-Px, 0, 0, 0, bBold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Roboto");
				FontPx[Slot] = Px;
			}
			return Fonts[Slot];
		}

		/** Words at (X, Y: their top), Align 0 left, 1 centred, 2 right; MeasureAs: what is measured for the place. */
		void Text(FCanvas& C, const wchar_t* String, int Slot, float Px, bool bBold, float X, float Y, int Align, COLORREF Color, const wchar_t* MeasureAs = nullptr)
		{
			SelectObject(C.Dc, Font(Slot, int(Maxf(5.f, Roundf(Px))), bBold));
			SIZE Extent = {};
			const wchar_t* M = MeasureAs ? MeasureAs : String;
			GetTextExtentPoint32W(C.Dc, M, int(wcslen(M)), &Extent);
			SetTextColor(C.Dc, Color);
			TextOutW(C.Dc, int(Roundf(X - Extent.cx * 0.5f * Align)), int(Roundf(Y)), String, int(wcslen(String)));
		}

		/** Steps the runner to T (seconds) with the keys given, and paints it into C. WordsT: when the words last changed. */
		void Paint(FCanvas& C, FArt& Art, FRunner& Runner, double T, int Jumps, bool bDown, EWords Words, double WordsT)
		{
			const int W = C.W, H = C.H;
			if (W <= 0 || H <= 0) { return; }
			GdiFlush();
			const float S = float(Clampi(int(Roundf(H / 360.f)), 1, 8));
			const float KS = float(Clampi(int(Roundf(H / 540.f)), 1, 8));
			const float PS = float(Clampi(int(Roundf(H / 216.f)), 1, 20));
			Runner.KingK = KS / S;
			Runner.PropK = PS * 0.5f / S;
			const float WidthU = W / S;
			const float GroundY = Roundf(H * 0.72f);
			const float KingX = Roundf(Maxf(WidthU * 0.25f, 110.f));
			Runner.Advance(T, Jumps, bDown, WidthU, KingX);

			C.Box(0.f, 0.f, float(W), float(H), 11, 18, 32);
			const float BandTop = Roundf(H * 0.30f);
			C.Box(0.f, BandTop, float(W), GroundY - BandTop, 14, 23, 40);
			for (int i = 0; i < 40; ++i)
			{
				const uint32_t Hh = Hash(uint32_t(i) * 2654435761u + 17u);
				const float X = std::floor(float(Hh & 1023u) / 1023.f * WidthU * 0.5f) * 2.f * S;
				const float Y = BandTop + std::floor(float(Hh >> 10 & 255u) / 255.f * (GroundY - BandTop - 60.f * S) / (2.f * S)) * 2.f * S;
				const bool bTwinkle = ((Hh >> 20) + uint32_t(T * 1.5)) % 7u == 0;
				C.Box(X, Y, 2.f * S, 2.f * S, 120, 140, 180, bTwinkle ? 0.55f : 0.22f);
			}

			if (Art.EmblemSrc.W > 0)
			{
				const int E = int(Roundf(H * 0.21f));
				if (Art.Emblem.W != E) { Art.Emblem = Resample(Art.EmblemSrc, E); }
				C.Blend(Art.Emblem, int(Roundf((W - E) * 0.5f)), int(Roundf(H * 0.055f)));
			}

			// the ground
			const float Z = 2.f * S;
			C.Box(0.f, GroundY, float(W), Z, 79, 110, 31);
			C.Box(0.f, GroundY + Z, float(W), Z, 64, 36, 15);
			C.Box(0.f, GroundY + 2.f * Z, float(W), Z, 38, 24, 14);
			{
				const int64_t ScrollU = int64_t(std::floor(Runner.Scroll));
				const int64_t First = ScrollU / 2;
				const float Shift = float(ScrollU % 2) * S;
				for (int i = 0; i <= int(std::ceil(W / Z)) + 1; ++i)
				{
					const uint32_t Hh = Hash(uint32_t(First + i) + 7919u);
					const float X = i * Z - Shift;
					if ((Hh & 7u) == 0) { C.Box(X, GroundY, Z, Z, 107, 143, 46); }
					if ((Hh >> 3 & 15u) == 0) { if (Hh >> 20 & 1u) { C.Box(X, GroundY - Z, Z, Z, 107, 143, 46); } else { C.Box(X, GroundY - Z, Z, Z, 79, 110, 31); } }
					if ((Hh >> 7 & 7u) == 0) { C.Box(X, GroundY + Z, Z, Z, 38, 24, 14); }
					if ((Hh >> 10 & 7u) == 0) { C.Box(X, GroundY + 2.f * Z, Z, Z, 64, 36, 15); }
				}
			}

			if (Art.Ok())
			{
				for (const FObstacle& O : Runner.Obstacles)
				{
					int32 Cell = O.Kind;
					if (Cell == CrowA && std::fmod(T * 6., 2.) >= 1.) { Cell = CrowB; }
					const FProp& P = Props[Cell];
					const float PX = std::floor(O.X * S / (PS * 0.5f)) * PS * 0.5f;
					C.Sprite(Art.PropSheet, int(P.X), 0, int(P.W), int(P.H), PX, GroundY - Roundf(O.Y * S) - P.H * PS * 0.5f, PS * 0.5f);
				}
				const bool bHidden = Runner.Stumble > 0.f && Runner.Stumble < StumbleSeconds - 0.15f && std::fmod(Runner.Stumble, 0.16f) < 0.07f;
				if (!bHidden)
				{
					const bool bRed = Runner.Stumble > StumbleSeconds - 0.15f;
					const FImage& Sheet = Runner.bDucking && Art.Crouch.W > 0 ? Art.Crouch : Art.Run;
					C.Sprite(Sheet, Runner.Frame() * int(CellW), 0, int(CellW), int(CellH), Roundf(KingX * S) - PivotX * KS, GroundY - Roundf(Runner.KingY * S) - PivotY * KS, KS,
						1.f, bRed ? 0.35f : 1.f, bRed ? 0.3f : 1.f);
				}
			}

			// the words (VLStyle's Gold, Parchment, Dim)
			GdiFlush();
			const COLORREF Gold = RGB(219, 168, 66), Parchment = RGB(237, 227, 199), Dim = RGB(153, 156, 158);
			const float Line = Maxf(Roundf(H * 0.030f), 10.f);
			const float WordsY = GroundY + Z * 3.f + H * 0.045f;
			const wchar_t* Hint = Runner.bPlayer ? L"Space / Up: jump      Down: duck" : L"Space or Up: take the reins. Jump what is on the ground, duck the crows.";
			if (Words == EWords::PressEnter)
			{
				const float Pulse = 0.55f + 0.45f * std::fabs(std::sin(float(T - WordsT) * 2.6f));
				const COLORREF Pulsed = RGB(int(11 + (219 - 11) * Pulse), int(18 + (168 - 18) * Pulse), int(32 + (66 - 32) * Pulse));
				Text(C, L"PRESS ENTER TO PLAY", 0, Line * 1.15f, true, W * 0.5f, WordsY, 1, Pulsed);
			}
			else if (Words == EWords::Starting)
			{
				Text(C, L"PRESS ENTER TO PLAY", 0, Line * 1.15f, true, W * 0.5f, WordsY, 1, Gold);      // (pressed: lit, as the map comes in)
			}
			else
			{
				wchar_t Word[16];
				swprintf(Word, 16, L"LOADING%.*s", int(T * 2.5) % 4, L"...");
				Text(C, Word, 0, Line, true, W * 0.5f, WordsY, 1, Gold, L"LOADING");
			}
			Text(C, Hint, 1, Line * 0.62f, false, W * 0.5f, WordsY + Line * 1.9f, 1, Dim);
			{
				const float Right = W - H * 0.045f, Top = BandTop + H * 0.022f;
				wchar_t Num[32];
				swprintf(Num, 32, L"%05d", int(Runner.Score));
				Text(C, Num, 2, Line * 1.1f, true, Right, Top, 2, Runner.bPlayer ? Parchment : Dim);
				if (Runner.Best > 0)
				{
					swprintf(Num, 32, L"BEST %05d", Runner.Best);
					Text(C, Num, 3, Line * 0.62f, false, Right, Top + Line * 1.5f, 2, Dim);
				}
			}
		}
	};
}
