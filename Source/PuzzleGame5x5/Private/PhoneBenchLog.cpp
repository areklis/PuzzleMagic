// -benchlog: logs frame statistics every 2 s as "LogPhoneBench" lines (logcat on Android).
// Tools/phone_benchmark.ps1 parses these, because the adb shell cannot read GPU or frame data on the device.
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "RenderCore.h"
#include "RHI.h"

DEFINE_LOG_CATEGORY_STATIC(LogPhoneBench, Log, All);

namespace PhoneBench
{
	void Start()
	{
		static bool bStarted = false;
		if (bStarted)
		{
			return;
		}
		bStarted = true;

		struct FState
		{
			uint64 LastFrame = 0;
			double LastTime = 0.0;
			double MaxMs = 0.0;
			int32 Hitch33 = 0, Hitch50 = 0, Hitch100 = 0;
			uint64 FrameAtLast = 0;
		};
		TSharedRef<FState> State = MakeShared<FState>();
		State->LastFrame = GFrameCounter;
		State->LastTime = FPlatformTime::Seconds();

		// Per-frame ticker: spikes (hitches) cannot be seen from a 2 s average.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float DeltaTime)
		{
			const double Ms = DeltaTime * 1000.0;
			State->MaxMs = FMath::Max(State->MaxMs, Ms);
			State->Hitch33 += Ms > 33.4;
			State->Hitch50 += Ms > 50.0;
			State->Hitch100 += Ms > 100.0;
			return true;
		}), 0.f);

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float)
		{
			const double Now = FPlatformTime::Seconds();
			const double Dt = Now - State->LastTime;
			const uint64 Frames = GFrameCounter - State->LastFrame;
			if (Dt > 0.0 && Frames > 0)
			{
				UE_LOG(LogPhoneBench, Display,
					TEXT("BenchFPS fps=%.1f avg_ms=%.2f max_ms=%.1f gt_ms=%.2f rt_ms=%.2f gpu_ms=%.2f h33=%d h50=%d h100=%d"),
					Frames / Dt, 1000.0 * Dt / Frames, State->MaxMs,
					FPlatformTime::ToMilliseconds(GGameThreadTime),
					FPlatformTime::ToMilliseconds(GRenderThreadTime),
					FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),
					State->Hitch33, State->Hitch50, State->Hitch100);
			}
			State->LastFrame = GFrameCounter;
			State->LastTime = Now;
			State->MaxMs = 0.0;
			State->Hitch33 = State->Hitch50 = State->Hitch100 = 0;
			return true;
		}), 2.f);
	}
}
