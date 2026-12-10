#pragma once

#include "CoreMinimal.h"

/**
 * The loading runner in a window of its own (Windows): King David's run (VLRunnerGdi.inl, the launcher's own code)
 * painted with GDI by a thread of its own into a borderless window laid over the game's, its keys read with
 * GetAsyncKeyState. Nothing of it waits on the game thread, the render thread or the GPU: it runs on, at the screen's
 * rate, while the engine boots, a map loads (LoadMap blocks the game thread for seconds), levels stream in, PSOs
 * compile and the match sets itself up. The game renders behind it all the while, so when it fades out the world is
 * there, live.
 *
 * VLLoadingScreen drives it (when it comes up, what the words say, when it goes); this is only the window. On other
 * platforms, or when it cannot start (no art), Init() says false and the movie player's Slate runner is used instead.
 */
namespace VLRunnerOverlay
{
	/** What the game is doing behind it, for the frame times it logs (the runner's own smoothness, phase by phase). */
	enum class EPhase : int32 { Preload, Load, Warmup, Enter, Handoff, Count };
	/** What the words under the run say. */
	enum class EWords : int32 { Loading, PressEnter, Starting };

	/** Starts the thread and its (hidden) window and reads the art. Game thread; false: not available. */
	bool Init();
	void Shutdown();
	bool IsAvailable();

	/**
	 * Up over the game's window (GameWindow: its HWND, or null for the primary monitor). A new run if it was down; if
	 * it is still up (or fading) the same run goes on and the fade is called off. Best: the best score so far.
	 */
	void Show(void* GameWindow, int32 Best);
	/** It fades out (a quarter of a second) and goes. */
	void FadeOut();
	/** Up, or fading out. */
	bool IsShown();

	void SetPhase(EPhase Phase);
	void SetWords(EWords Words);
	/** Enter presses since the last call (only those made while "PRESS ENTER TO PLAY" is up). */
	int32 TakeEnters();
	/** A gamepad's jump and duck (the game thread reads the pad; the keyboard the overlay reads itself). */
	void AddJump();
	void SetDown(bool bDown);
	/** The best score the runner has seen (the one given to Show, or better). */
	int32 GetBest();
}
