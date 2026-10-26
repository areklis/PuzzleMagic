#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"

class FRunnableThread;
struct FPuzzleFrameSink;
class FPuzzleFrameWriter;

// -capturevideo=<file>: every rendered frame of the window, UI included, is streamed raw into one ffmpeg process, which
// encodes it near-losslessly on its own threads. It replaces -captureframes for recordings: that one saved a PNG per frame,
// and compressing it on the game thread took about 90% of the frame time.
// The frame is the same one -captureframes saved (the engine's UI screenshot, requested every frame), but it is handed over
// through UGameViewportClient::OnScreenshotCaptured instead of being written to disk. (Reading the window's back buffer
// directly, as the engine's FFrameGrabber does, gave stray coloured specks on this AMD card under DirectX 12.)
// One frame per engine frame, in order; none are dropped (the game waits for ffmpeg instead).
// -capturecodec="<ffmpeg output options>" overrides the encoder (default: x264, CRF 6, 4:4:4, a keyframe every 30 frames
// so the video maker can seek quickly); -ffmpeg=<path> if ffmpeg is not on PATH.
class FPuzzleVideoCapture
{
public:
	static TSharedPtr<FPuzzleVideoCapture> Start(const FString& OutFile);
	~FPuzzleVideoCapture();

	// Once per engine frame, on the game thread: asks for this frame's picture.
	void CaptureThisFrame();
	// Writes the last frames and closes the file; also run by the destructor.
	void Finish();

private:
	FPuzzleVideoCapture() = default;
	void OnShot(int32 Width, int32 Height, const TArray<FColor>& Bitmap);
	bool StartEncoder(int32 Width, int32 Height);

	FString OutFile;
	FDelegateHandle ShotHandle;
	TSharedPtr<FPuzzleFrameSink, ESPMode::ThreadSafe> Sink;
	FPuzzleFrameWriter* Writer = nullptr;
	FRunnableThread* WriterThread = nullptr;
	void* ReadPipe = nullptr;
	void* WritePipe = nullptr;
	FProcHandle Proc;
	FIntPoint FrameSize = FIntPoint::ZeroValue;
	int32 Requested = 0;
	int32 Received = 0;
	int32 WrongSize = 0;
	bool bFinished = false;
};
