#include "PuzzleVideoCapture.h"

#include "Containers/Queue.h"
#include "Engine/GameViewportClient.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

// Frames on their way from the game thread to the writer thread (ffmpeg's stdin).
struct FPuzzleFrameSink
{
	TQueue<TArray<FColor>, EQueueMode::Spsc> Frames;
	FEvent* Wake = nullptr;
	std::atomic<int32> InFlight{0};     // received but not yet written
	std::atomic<int32> Written{0};
	std::atomic<bool> bDone{false};
	std::atomic<bool> bFailed{false};

	FPuzzleFrameSink() { Wake = FPlatformProcess::GetSynchEventFromPool(false); }
	~FPuzzleFrameSink() { FPlatformProcess::ReturnSynchEventToPool(Wake); }
};

// Writes the frames, in order, into ffmpeg's stdin.
class FPuzzleFrameWriter : public FRunnable
{
public:
	FPuzzleFrameWriter(TSharedPtr<FPuzzleFrameSink, ESPMode::ThreadSafe> InSink, void* InPipe) : Sink(InSink), Pipe(InPipe) {}

	virtual uint32 Run() override
	{
		for (;;)
		{
			TArray<FColor> Frame;
			while (Sink->Frames.Dequeue(Frame))
			{
				const uint8* Data = reinterpret_cast<const uint8*>(Frame.GetData());
				int64 Left = int64(Frame.Num()) * sizeof(FColor);
				while (Left > 0 && !Sink->bFailed)
				{
					int32 Done = 0;
					if (!FPlatformProcess::WritePipe(Pipe, Data, int32(FMath::Min<int64>(Left, 4 << 20)), &Done) || Done <= 0)
					{
						Sink->bFailed = true;
						break;
					}
					Data += Done;
					Left -= Done;
				}
				++Sink->Written;
				--Sink->InFlight;
			}
			if (Sink->bDone && Sink->Frames.IsEmpty())
			{
				return 0;
			}
			Sink->Wake->Wait(5);
		}
	}

private:
	TSharedPtr<FPuzzleFrameSink, ESPMode::ThreadSafe> Sink;
	void* Pipe;
};

TSharedPtr<FPuzzleVideoCapture> FPuzzleVideoCapture::Start(const FString& InOutFile)
{
	TSharedPtr<FPuzzleVideoCapture> Self(new FPuzzleVideoCapture());
	Self->OutFile = FPaths::ConvertRelativePathToFull(InOutFile);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Self->OutFile), true);
	Self->Sink = MakeShared<FPuzzleFrameSink, ESPMode::ThreadSafe>();
	// The engine fires this instead of saving a PNG while it is bound (r.ScreenshotDelegate, on by default).
	Self->ShotHandle = UGameViewportClient::OnScreenshotCaptured().AddRaw(Self.Get(), &FPuzzleVideoCapture::OnShot);
	UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: streaming the frames to %s"), *Self->OutFile);
	return Self;
}

bool FPuzzleVideoCapture::StartEncoder(int32 Width, int32 Height)
{
	if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe, true))
	{
		UE_LOG(LogTemp, Error, TEXT("PuzzleRecord: could not create the pipe to ffmpeg"));
		return false;
	}
	FString Ffmpeg = TEXT("ffmpeg.exe");
	FParse::Value(FCommandLine::Get(), TEXT("ffmpeg="), Ffmpeg);
	FString Codec = TEXT("-c:v libx264 -preset faster -crf 6 -pix_fmt yuv444p -g 30");
	FParse::Value(FCommandLine::Get(), TEXT("capturecodec="), Codec, false);
	const int32 Fps = FApp::UseFixedTimeStep() ? FMath::RoundToInt(1.0 / FApp::GetFixedDeltaTime()) : 30;
	const FString Args = FString::Printf(TEXT("-y -hide_banner -loglevel error -f rawvideo -pix_fmt bgra -s %dx%d -r %d -i - %s \"%s\""),
		Width, Height, Fps, *Codec, *OutFile);
	Proc = FPlatformProcess::CreateProc(*Ffmpeg, *Args, false, true, true, nullptr, 0, nullptr, nullptr, ReadPipe);
	if (!Proc.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("PuzzleRecord: could not start %s"), *Ffmpeg);
		FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		ReadPipe = WritePipe = nullptr;
		return false;
	}
	Writer = new FPuzzleFrameWriter(Sink, WritePipe);
	WriterThread = FRunnableThread::Create(Writer, TEXT("PuzzleVideoWriter"));
	FrameSize = FIntPoint(Width, Height);
	UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: encoder started, %dx%d at %d fps"), Width, Height, Fps);
	return true;
}

void FPuzzleVideoCapture::CaptureThisFrame()
{
	if (bFinished || Sink->bFailed)
	{
		return;
	}
	// Backpressure: at most 24 frames (about 200 MB at 1080p) wait for ffmpeg; the game waits rather than dropping one.
	const double GiveUp = FPlatformTime::Seconds() + 20.0;
	while (Sink->InFlight.load() > 24 && !Sink->bFailed && FPlatformTime::Seconds() < GiveUp)
	{
		FPlatformProcess::Sleep(0.002f);
	}
	// The viewport takes it while drawing this same frame, UI included (as -captureframes did, without the file).
	FScreenshotRequest::RequestScreenshot(FString(), true, false);
	++Requested;
}

void FPuzzleVideoCapture::OnShot(int32 Width, int32 Height, const TArray<FColor>& Bitmap)
{
	if (bFinished)
	{
		return;
	}
	if (FrameSize == FIntPoint::ZeroValue && !StartEncoder(Width, Height))
	{
		Sink->bFailed = true;
		return;
	}
	if (FIntPoint(Width, Height) != FrameSize || Bitmap.Num() != Width * Height)
	{
		++WrongSize;   // the window changed size: ffmpeg cannot take it, so the frame is skipped (and counted in the log)
		return;
	}
	++Received;
	++Sink->InFlight;
	Sink->Frames.Enqueue(Bitmap);
	Sink->Wake->Trigger();
}

void FPuzzleVideoCapture::Finish()
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;
	UGameViewportClient::OnScreenshotCaptured().Remove(ShotHandle);
	if (WriterThread)
	{
		Sink->bDone = true;
		Sink->Wake->Trigger();
		WriterThread->WaitForCompletion();
		delete WriterThread;
		WriterThread = nullptr;
		delete Writer;
		Writer = nullptr;
	}
	if (ReadPipe || WritePipe)
	{
		FPlatformProcess::ClosePipe(ReadPipe, WritePipe);   // ffmpeg sees the end of its input and finishes the file
		ReadPipe = WritePipe = nullptr;
	}
	if (Proc.IsValid())
	{
		const double Until = FPlatformTime::Seconds() + 180.0;
		while (FPlatformProcess::IsProcRunning(Proc) && FPlatformTime::Seconds() < Until)
		{
			FPlatformProcess::Sleep(0.05f);
		}
		FPlatformProcess::CloseProc(Proc);
	}
	UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: video %s: %d frames requested, %d received, %d written%s%s"), *OutFile, Requested, Received,
		Sink->Written.load(), WrongSize ? *FString::Printf(TEXT(", %d skipped (window size changed)"), WrongSize) : TEXT(""),
		Sink->bFailed ? TEXT(" (ffmpeg stopped reading!)") : TEXT(""));
}

FPuzzleVideoCapture::~FPuzzleVideoCapture()
{
	Finish();
}
