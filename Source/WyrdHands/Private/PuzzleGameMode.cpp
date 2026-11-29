#include "PuzzleGameMode.h"
#include "PuzzleRank.h"
#include "GridManager.h"
#include "PuzzleManager.h"
#include "PuzzleCameraPawn.h"
#include "PuzzleInputHandler.h"
#include "PuzzleBotPlayer.h"
#include "PuzzleHUD.h"
#include "PuzzleHUDWidget.h"
#include "PuzzleFX.h"
#include "PuzzleTile.h"
#include "PuzzleSaveGame.h"
#include "GothicEnvironment.h"
#include "DeskEnvironment.h"
#include "HalloweenProps.h"
#include "PuzzleLite.h"
#include "PuzzleStyle.h"
#include "PuzzleDemo.h"
#include "PuzzleLocale.h"
#include "Misc/PackageName.h"
#include "TrickOrTreat.h"
#include "HalloweenEvent.h"
#include "EventSpots.h"
#include "EventCandles.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SWindow.h"
#include "GameFramework/PlayerController.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Components/AudioComponent.h"
#include "AudioMixerBlueprintLibrary.h"
#include "UnrealClient.h"
#include "HAL/FileManager.h"
#include "AudioDevice.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeLock.h"
#include "Sound/SoundAttenuation.h"
#include "Camera/PlayerCameraManager.h"

namespace PhoneBench { void Start(); }
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "TimerManager.h"

APuzzleGameMode::APuzzleGameMode()
{
	PrimaryActorTick.bCanEverTick = true; // the arcade clock
	GridManagerClass = AGridManager::StaticClass();
	InputHandlerClass = APuzzleInputHandler::StaticClass();
	DefaultPawnClass = APuzzleCameraPawn::StaticClass();
	HUDClass = APuzzleHUD::StaticClass();

	// Synthesized gothic set (organ, choir, church bells, music box, stone, thunder): see RawAudio/.
	static ConstructorHelpers::FObjectFinder<USoundBase> PlaceFinder(TEXT("/Game/Audio/SFXG_Place.SFXG_Place"));
	static ConstructorHelpers::FObjectFinder<USoundBase> ClearFinder(TEXT("/Game/Audio/SFXG_Clear.SFXG_Clear"));
	static ConstructorHelpers::FObjectFinder<USoundBase> GameOverFinder(TEXT("/Game/Audio/SFXG_GameOver.SFXG_GameOver"));
	static ConstructorHelpers::FObjectFinder<USoundBase> HolyFinder(TEXT("/Game/Audio/SFXG_Holy.SFXG_Holy"));
	static ConstructorHelpers::FObjectFinder<USoundBase> RelicFinder(TEXT("/Game/Audio/SFXG_Relic.SFXG_Relic"));
	static ConstructorHelpers::FObjectFinder<USoundBase> ComboLostFinder(TEXT("/Game/Audio/SFXG_ComboLost.SFXG_ComboLost"));
	static ConstructorHelpers::FObjectFinder<USoundBase> MusicFinder(TEXT("/Game/Audio/MUS_Chant.MUS_Chant"));
	static ConstructorHelpers::FObjectFinder<USoundBase> OrganFinder(TEXT("/Game/Audio/MUS_Gothic.MUS_Gothic"));
	OrganMusicSound = OrganFinder.Object;
	PlaceSound = PlaceFinder.Object;
	ClearSound = ClearFinder.Object;
	GameOverSound = GameOverFinder.Object;
	HolySound = HolyFinder.Object;
	RelicSound = RelicFinder.Object;
	ComboLostSound = ComboLostFinder.Object;
	MusicSound = MusicFinder.Object;
	DemoMusic = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Audio/MUS_Demo.MUS_Demo")));
}

namespace
{
	// Collects the main submix's output, buffer by buffer, and writes it as a 16-bit WAV.
	class FPuzzleMixCapture : public ISubmixBufferListener
	{
	public:
		virtual void OnNewSubmixBuffer(const USoundSubmix*, float* AudioData, int32 NumSamples, int32 NumChannels, const int32 SampleRate, double) override
		{
			FScopeLock Lock(&Guard);
			Channels = NumChannels;
			Rate = SampleRate;
			Samples.Append(AudioData, NumSamples);
		}
		virtual bool IsRenderingAudio() const override { return true; }

		bool WriteWav(const FString& Path)
		{
			FScopeLock Lock(&Guard);
			if (Channels <= 0 || Samples.Num() == 0)
			{
				return false;
			}
			TArray<uint8> Bytes;
			auto Put32 = [&Bytes](uint32 V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), 4); };
			auto Put16 = [&Bytes](uint16 V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), 2); };
			const uint32 DataSize = Samples.Num() * 2;
			Bytes.Append(reinterpret_cast<const uint8*>("RIFF"), 4); Put32(36 + DataSize);
			Bytes.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8); Put32(16); Put16(1); Put16(Channels);
			Put32(Rate); Put32(Rate * Channels * 2); Put16(Channels * 2); Put16(16);
			Bytes.Append(reinterpret_cast<const uint8*>("data"), 4); Put32(DataSize);
			for (const float Sample : Samples)
			{
				Put16(static_cast<uint16>(static_cast<int16>(FMath::Clamp(Sample, -1.f, 1.f) * 32767.f)));
			}
			return FFileHelper::SaveArrayToFile(Bytes, *Path);
		}

	private:
		FCriticalSection Guard;
		TArray<float> Samples;
		int32 Channels = 0;
		int32 Rate = 48000;
	};
	// Set when the Trick or Treat button needs the Halloween theme: the map is loaded again, then the run starts by itself.
	bool GPendingEventRun = false;
}

// Mutes at the audio-device level as well as the global multiplier, so every sound (music, effects, ones spawned later) is silent.
static void ApplyMuteToEngine(bool bMute)
{
	FApp::SetVolumeMultiplier(bMute ? 0.f : 1.f);
	if (GEngine)
	{
		if (FAudioDeviceHandle MainDevice = GEngine->GetMainAudioDevice())
		{
			MainDevice->SetTransientPrimaryVolume(bMute ? 0.f : 1.f);
		}
	}
}

void APuzzleGameMode::StartAudioRecording(float Seconds)
{
	// The engine mutes an unfocused window (UnfocusedVolumeMultiplier = 0), which would silence the capture.
	FApp::SetUnfocusedVolumeMultiplier(1.f);
	if (FParse::Param(FCommandLine::Get(), TEXT("DeterministicAudio")))
	{
		// The audio device is not there yet on the first frame, so the listener is registered as soon as it exists. Every
		// engine frame is 1/30 s of game time here, so the number of frames waited tells how late the WAV starts: it is
		// logged, and the video maker trims that much from the frames' start (the WAV is then in step with them).
		MixCapture = MakeShared<FPuzzleMixCapture, ESPMode::ThreadSafe>();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Waited = 0](float) mutable
		{
			FAudioDevice* Device = GetWorld() ? GetWorld()->GetAudioDeviceRaw() : nullptr;
			if (!Device && GEngine)
			{
				Device = GEngine->GetMainAudioDeviceRaw();
			}
			if (!Device || !MixCapture)
			{
				++Waited;
				return MixCapture.IsValid();
			}
			Device->RegisterSubmixBufferListener(MixCapture.ToSharedRef(), Device->GetMainSubmixObject());
			UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: audio listener registered after %d frames"), Waited);
			return false;
		}));
	}
	else
	{
		UAudioMixerBlueprintLibrary::StartRecordingOutput(this, Seconds);
	}
	UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: audio recording started (%.1f s)"), Seconds);
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (MixCapture)
		{
			FAudioDevice* Device = GetWorld() ? GetWorld()->GetAudioDeviceRaw() : nullptr;
			if (!Device && GEngine)
			{
				Device = GEngine->GetMainAudioDeviceRaw();
			}
			if (Device)
			{
				Device->UnregisterSubmixBufferListener(MixCapture.ToSharedRef(), Device->GetMainSubmixObject());
			}
			const bool bWritten = static_cast<FPuzzleMixCapture*>(MixCapture.Get())->WriteWav(FPaths::ProjectSavedDir() / TEXT("Recording") / TEXT("demo_audio.wav"));
			UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: audio file %s"), bWritten ? TEXT("written") : TEXT("NOT written (no samples captured)"));
			MixCapture.Reset();
		}
		else
		{
			UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, TEXT("demo_audio"), FPaths::ProjectSavedDir() / TEXT("Recording"));
		}
		UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: audio saved"));
		if (VideoCapture)
		{
			if (FrameCaptureTicker.IsValid())
			{
				FTSTicker::RemoveTicker(FrameCaptureTicker);
				FrameCaptureTicker.Reset();
			}
			VideoCapture->Finish();
			VideoCapture.Reset();
		}
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
		{
			PC->ConsoleCommand(TEXT("quit"));
		}
	}), Seconds, false);
}

void APuzzleGameMode::StartFrameCapture(const FString& Dir)
{
	IFileManager::Get().MakeDirectory(*Dir, true);
	UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: capturing every frame to %s"), *Dir);
	// One request per engine frame; the viewport takes it while drawing that same frame (with the UMG on top).
	FrameCaptureTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Dir](float)
	{
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("%s/f_%06d.png"), *Dir, CapturedFrames++), true, false);
		return true;
	}));
}

void APuzzleGameMode::StartVideoCapture(const FString& File)
{
	// One frame per engine frame, from this frame on (the same frame the audio recording starts on). The capture is made on the
	// first frame that has a window, which is this one in practice; the frame counter only counts captured frames.
	FrameCaptureTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, File](float)
	{
		if (!VideoCapture)
		{
			VideoCapture = FPuzzleVideoCapture::Start(File);
		}
		if (VideoCapture)
		{
			VideoCapture->CaptureThisFrame();
			++CapturedFrames;
		}
		return true;
	}));
}

void APuzzleGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (VideoCapture)
	{
		VideoCapture->Finish();
		VideoCapture.Reset();
	}
	if (FrameCaptureTicker.IsValid())
	{
		FTSTicker::RemoveTicker(FrameCaptureTicker);
		FrameCaptureTicker.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void APuzzleGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	PuzzleDemo::Detect();
	PuzzleLocale::Detect();
	// The engine mutes a window that has lost focus (UnfocusedVolumeMultiplier = 0 by default). The game keeps its sound: someone
	// streaming it has another window in front.
	FApp::SetUnfocusedVolumeMultiplier(1.f);
	if (FParse::Param(FCommandLine::Get(), TEXT("unfocusedaudio")))
	{
		FApp::SetUnfocusedVolumeMultiplier(1.f);
	}
	// Before the camera pawn and the scenery are made: they choose their effects by this.
	if (UPuzzleSaveGame* Early = UPuzzleSaveGame::LoadOrCreate())
	{
		// (-backdropcapture renders the picture of the real 3D scene, so it never runs in the lightweight mode)
		PuzzleLite::SetLowGraphics(Early->bLowGraphics && !PuzzleLite::IsMobile() && !FParse::Param(FCommandLine::Get(), TEXT("backdropcapture")));
		// -theme=<id> forces a theme (also used to render a cathedral theme's backdrop picture with -backdropcapture); -classic is
		// kept as a short form.
		EPuzzleTheme Theme = UHalloweenEvent::ThemeFor(Early); // the Theme option: Auto (the event's theme during an event), Desk, Halloween
		FString ThemeId;
		if (FParse::Value(FCommandLine::Get(), TEXT("theme="), ThemeId))
		{
			PuzzleStyle::FindTheme(ThemeId, Theme);
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("classic")))
		{
			Theme = EPuzzleTheme::Classic;
		}
		if (GPendingEventRun)
		{
			Theme = EPuzzleTheme::Halloween; // the event always plays in its own theme
		}
		if (PuzzleDemo::IsDemo())
		{
			Theme = PuzzleDemo::IsHalloweenSeason() ? EPuzzleTheme::Halloween : EPuzzleTheme::Desk; // the demo's look follows the season (15 Oct - 15 Nov)
		}
#if !UE_BUILD_SHIPPING
		if (FParse::Param(FCommandLine::Get(), TEXT("eventrun")) && ThemeId.IsEmpty())
		{
			Theme = EPuzzleTheme::Halloween; // the event always plays in its own theme
		}
#endif
		PuzzleStyle::SetTheme(Theme);
	}
}

EPuzzleTheme APuzzleGameMode::GetTheme() const
{
	return PuzzleStyle::GetTheme();
}

void APuzzleGameMode::SetTheme(EPuzzleTheme Theme)
{
	if (PuzzleDemo::IsDemo() || !SaveGame || (SaveGame->Theme == static_cast<uint8>(Theme) && PuzzleStyle::GetTheme() == Theme))
	{
		return;
	}
	SaveGame->Theme = static_cast<uint8>(Theme);
	SaveGame->Save();
	PuzzleStyle::SetTheme(Theme);
	// Tile materials and the scenery are chosen when the map starts, so it is loaded again.
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

bool APuzzleGameMode::IsLowGraphics() const
{
	return PuzzleLite::IsLite();
}

void APuzzleGameMode::SetLowGraphics(bool bLow)
{
	if (PuzzleLite::IsMobile() || !SaveGame || SaveGame->bLowGraphics == bLow)
	{
		return;
	}
	SaveGame->bLowGraphics = bLow;
	SaveGame->Save();
	PuzzleLite::SetLowGraphics(bLow);
	// The scenery is built once when the map starts, so the map is loaded again to build it in the new mode.
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
}

bool APuzzleGameMode::IsFullscreen() const
{
	// The mode the window is really in (the saved setting can differ, e.g. when the game was started with -windowed).
	if (GEngine && GEngine->GameViewport)
	{
		if (const TSharedPtr<SWindow> Window = GEngine->GameViewport->GetWindow())
		{
			return Window->GetWindowMode() != EWindowMode::Windowed;
		}
	}
	return true;
}

void APuzzleGameMode::SetFullscreen(bool bFullscreen)
{
#if !(PLATFORM_ANDROID || PLATFORM_IOS)
	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings)
	{
		return;
	}
	const FIntPoint Desktop = Settings->GetDesktopResolution();
	FIntPoint Size = Desktop;
	if (!bFullscreen)
	{
		// A 16:9 window that fits the desktop with room for the title bar.
		const int32 Width = FMath::Clamp(FMath::RoundToInt(Desktop.X * 0.8f), 960, 1600);
		Size = FIntPoint(Width, Width * 9 / 16);
	}
	Settings->SetFullscreenMode(bFullscreen ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
	Settings->SetScreenResolution(Size);
	Settings->ApplySettings(false);
	// Also asks the window itself, which is what changes the mode when the game was started with -windowed.
	Settings->RequestResolutionChange(Size.X, Size.Y, bFullscreen ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed, false);
	if (SaveGame)
	{
		SaveGame->DisplayMode = bFullscreen ? 1 : 0;
		SaveGame->Save();
	}
#endif
}

bool APuzzleGameMode::IsPortrait() const
{
	return SaveGame && SaveGame->bPortrait;
}

void APuzzleGameMode::ApplyOrientation() const
{
	// Only does something on a phone or tablet. The sensor variants let the screen flip between the two ways up.
	FPlatformMisc::SetAllowedDeviceOrientation(IsPortrait() ? EDeviceScreenOrientation::PortraitSensor : EDeviceScreenOrientation::LandscapeSensor);
}

void APuzzleGameMode::SetPortrait(bool bPortrait)
{
	if (!SaveGame)
	{
		return;
	}
	SaveGame->bPortrait = bPortrait;
	SaveGame->Save();
	ApplyOrientation();
}

void APuzzleGameMode::StartPlay()
{
	Super::StartPlay();

	// Stereo for the board's sounds: spatialised (panned by direction) but never quieter with distance.
	SfxPanning = NewObject<USoundAttenuation>(this);
	FSoundAttenuationSettings& Panning = SfxPanning->Attenuation;
	Panning.bAttenuate = false;
	Panning.bSpatialize = true;
	Panning.SpatializationAlgorithm = ESoundSpatializationAlgorithm::SPATIALIZATION_Default;
	Panning.bAttenuateWithLPF = false;
	Panning.bEnableListenerFocus = false;
	Panning.bEnableOcclusion = false;
	// The stereo effects keep some width of their own around the point they pan to.
	Panning.StereoSpread = 120.f;

	SaveGame = UPuzzleSaveGame::LoadOrCreate();
	if (SaveGame)
	{
		MusicVolume = SaveGame->MusicVolume;
		SfxVolume = SaveGame->SfxVolume;
		bMuted = SaveGame->bMuted || FParse::Param(FCommandLine::Get(), TEXT("startmuted"));
		ApplyMuteToEngine(bMuted);
		UE_LOG(LogTemp, Display, TEXT("Audio: muted=%d music=%.2f sfx=%.2f"), bMuted ? 1 : 0, MusicVolume, SfxVolume);
#if PLATFORM_ANDROID || PLATFORM_IOS
		ApplyOrientation();
#endif
		if (SaveGame->DisplayMode >= 0 && !PuzzleLite::IsMobile() && IsFullscreen() != (SaveGame->DisplayMode == 1))
		{
			SetFullscreen(SaveGame->DisplayMode == 1);
		}
		else if (SaveGame->DisplayMode < 0 && !PuzzleLite::IsMobile())
		{
			SetFullscreen(false); // the first run is in a window (the Play options button changes it, and that is saved)
		}
	}
	PuzzleManager = NewObject<UPuzzleManager>(this);
	LoadCampaign();

	if (GetWorld())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = this;
		GridManager = GetWorld()->SpawnActor<AGridManager>(GridManagerClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		InputHandler = GetWorld()->SpawnActor<APuzzleInputHandler>(InputHandlerClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		// The scenery belongs to the theme (the props actor also runs the lightweight mode's frame-rate control, so it is always there).
		if (PuzzleStyle::HasCathedral())
		{
			Environment = GetWorld()->SpawnActor<AGothicEnvironment>(AGothicEnvironment::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		}
		else
		{
			GetWorld()->SpawnActor<ADeskEnvironment>(ADeskEnvironment::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		}
		GetWorld()->SpawnActor<AHalloweenProps>(AHalloweenProps::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	}

	if (GridManager)
	{
		PuzzleManager->BindToGrid(GridManager);
		if (PuzzleDemo::IsDemo())
		{
			GridManager->SetGridSize(PuzzleDemo::BoardSize(), PuzzleDemo::BoardSize());
		}
		else if (SaveGame)
		{
			GridManager->SetGridSize(SaveGame->CourseWidth, SaveGame->CourseHeight);
			SyncBestToCourse();
		}
		if (PuzzleDemo::IsCapTest())
		{
			// The cap test is data: board and tray come from a one-step campaign, the way the arcade deals its pieces.
			const TSharedPtr<FArcadeCampaign> Test = FArcadeCampaign::Load(TEXT("captest"));
			if (Test.IsValid() && Test->Challenges.Num() > 0)
			{
				const FArcadeChallenge& Step = Test->Challenges[0];
				GridManager->SetGridSize(Step.GridWidth, Step.GridHeight);
				GridManager->SetCuratedTray(Step.Buckets, Step.TrayAfter, Step.RerollBuckets, Step.RerollAfter);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("-captest: Content/Campaigns/captest.json is missing or unreadable"));
			}
		}
	}
	if (PuzzleDemo::IsDemo())
	{
		// The demo always shows relics and luck; the bonus tiles are Demo 2's.
		PuzzleManager->SetExtrasEnabled(true);
		PuzzleManager->SetBonusTilesEnabled(PuzzleDemo::BonusTiles());
		if (SaveGame)
		{
			if (SaveGame->DemoBest2 == 0 && SaveGame->BestScore > 0 && PuzzleDemo::Mode() == 2)
			{
				SaveGame->DemoBest2 = SaveGame->BestScore; // an older demo save had the one best, from the 7x7 round
			}
			SaveGame->BestScore = PuzzleDemo::Mode() == 1 ? SaveGame->DemoBest1 : SaveGame->DemoBest2;
		}
	}
	else if (SaveGame)
	{
		PuzzleManager->SetExtrasEnabled(SaveGame->bOptionRelics);
		PuzzleManager->SetBonusTilesEnabled(SaveGame->bOptionBonusTiles || FParse::Param(FCommandLine::Get(), TEXT("bonustiles")));
	}

	if (InputHandler)
	{
		InputHandler->GridManager = GridManager;
		InputHandler->PuzzleManager = PuzzleManager;
	}

	PuzzleManager->OnPiecePlaced.AddUObject(this, &APuzzleGameMode::HandlePiecePlaced);
	PuzzleManager->OnCleared.AddUObject(this, &APuzzleGameMode::HandleCleared);
	PuzzleManager->OnComboBroken.AddUObject(this, &APuzzleGameMode::HandleComboBroken);
	PuzzleManager->OnRelicGained.AddUObject(this, &APuzzleGameMode::HandleRelicGained);
	PuzzleManager->OnBonusSpawned.AddUObject(this, &APuzzleGameMode::HandleBonusSpawned);
	PuzzleManager->OnFinished.AddUObject(this, &APuzzleGameMode::HandleFinished);

	BotPlayer = NewObject<UPuzzleBotPlayer>(this);
	BotPlayer->Init(GridManager, PuzzleManager);

	TrickOrTreat = NewObject<UTrickOrTreat>(this);
	TrickOrTreat->Init(PuzzleManager, GridManager);
	HalloweenEvent = NewObject<UHalloweenEvent>(this);
	HalloweenEvent->Init(PuzzleManager);
	// -treatpacket: a packet arrives a moment into every round (combos, relics and luck switch on for it), for the trailer.
	if (UTrickOrTreat::IsEnabled() && FParse::Param(FCommandLine::Get(), TEXT("treatpacket")))
	{
		PuzzleManager->SetExtrasEnabled(true);
	}

	// -grid=WxH: the board size, each side 4 to 8 (for example -grid=5x7).
	FString GridText;
	if (GridManager && FParse::Value(FCommandLine::Get(), TEXT("grid="), GridText))
	{
		FString WidthText, HeightText;
		if (GridText.Split(TEXT("x"), &WidthText, &HeightText))
		{
			GridManager->SetGridSize(FCString::Atoi(*WidthText), FCString::Atoi(*HeightText));
		}
	}

	ReframeCamera();
	// -backdropcapture: renders the picture the lightweight mode uses as its background. Run on a PC with
	// -demo -grid=8x8 -resx=1280 -resy=720; after ten seconds the board, tiles, interface and sprites are hidden,
	// a 1920x1080 shot is taken (Saved/Screenshots) and the game quits. With -nowallcandles the wall candles' wax and flames are
	// left out of the picture (the event's backdrop: the board has its own candles there; their light stays).
	if (FParse::Param(FCommandLine::Get(), TEXT("backdropcapture")))
	{
		FTimerHandle HideHandle;
		GetWorldTimerManager().SetTimer(HideHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			for (TActorIterator<AActor> It(GetWorld()); It; ++It)
			{
				if (It->IsA<AGridManager>() || It->IsA<APuzzleTile>() || It->IsA<APuzzleFX>())
				{
					It->SetActorHiddenInGame(true);
				}
				else if (AHalloweenProps* Props = Cast<AHalloweenProps>(*It))
				{
					Props->SetCaptureMode();
				}
				else if (AGothicEnvironment* Env = Cast<AGothicEnvironment>(*It))
				{
					if (FParse::Param(FCommandLine::Get(), TEXT("nowallcandles")))
					{
						Env->SetWallCandlesHidden(true);
					}
				}
			}
			if (UPuzzleHUDWidget* UI = GetUI())
			{
				UI->SetVisibility(ESlateVisibility::Collapsed);
			}
		}), 10.f, false);
		FTimerHandle ShotHandle;
		GetWorldTimerManager().SetTimer(ShotHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
			{
				PC->ConsoleCommand(TEXT("HighResShot 1920x1080"));
			}
		}), 13.f, false);
		FTimerHandle QuitHandle;
		GetWorldTimerManager().SetTimer(QuitHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
			{
				PC->ConsoleCommand(TEXT("quit"));
			}
		}), 18.f, false);
	}

#if PLATFORM_ANDROID && !UE_BUILD_SHIPPING
	// Test builds on Android run whatever console command is in the system property debug.puzzle.exec
	// (`adb shell setprop debug.puzzle.exec "r.ScreenPercentage 50"`), so frame-rate experiments need no rebuild.
	{
		FTimerHandle ExecHandle;
		GetWorldTimerManager().SetTimer(ExecHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			static FString LastCommand;
			char Value[PROP_VALUE_MAX] = {};
			if (__system_property_get("debug.puzzle.exec", Value) > 0)
			{
				const FString Command = UTF8_TO_TCHAR(Value);
				if (Command != LastCommand)
				{
					LastCommand = Command;
					if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
					{
						PC->ConsoleCommand(Command);
					}
				}
			}
		}), 1.f, true);
	}
#endif

	PlayNextTrack();

	// -demo: auto-play with the bot.
	const TCHAR* CommandLine = FCommandLine::Get();
	float RecordSeconds = 0.f;
	if (FParse::Value(CommandLine, TEXT("recordaudio="), RecordSeconds) && RecordSeconds > 0.f)
	{
		StartAudioRecording(RecordSeconds);
	}
	FString CaptureDir;
	if (FParse::Value(CommandLine, TEXT("captureframes="), CaptureDir))
	{
		StartFrameCapture(CaptureDir);
	}
	FString CaptureVideo;
	if (FParse::Value(CommandLine, TEXT("capturevideo="), CaptureVideo))
	{
		StartVideoCapture(CaptureVideo);
	}
	if (FParse::Param(CommandLine, TEXT("benchlog")))
	{
		PhoneBench::Start();
	}
	// -eventrun (development builds): starts the Halloween event run at once, with -demo the bot plays it.
#if !UE_BUILD_SHIPPING
	const bool bEventFlag = FParse::Param(CommandLine, TEXT("eventrun"));
#else
	const bool bEventFlag = false;
#endif
	if (FParse::Param(CommandLine, TEXT("lessons")))
	{
		StartLessons();
	}
	else if (FParse::Param(CommandLine, TEXT("demo")) || PuzzleDemo::IsCapTest())
	{
		if (bEventFlag)
		{
			StartEventRun();
		}
		else
		{
			StartEndless();
		}
		SetAutoPlay(true);
	}
	else if (bEventFlag || GPendingEventRun)
	{
		GPendingEventRun = false;
		StartEventRun();
	}
	else
	{
		StartRound();
		ShowMenu();
		// Retired: the "How to play" pages no longer open over the menu on a first launch (the tutorial replaced them).
		//const bool bForceTutorial = FParse::Param(CommandLine, TEXT("tutorial"));
		//if (SaveGame && (!SaveGame->bSeenTutorial || bForceTutorial))
		//{
		//	if (UPuzzleHUDWidget* UI = GetUI())
		//	{
		//		int32 Page = 0;
		//		FParse::Value(CommandLine, TEXT("tutorialpage="), Page);
		//		UI->ShowTutorial(Page);
		//	}
		//	SaveGame->bSeenTutorial = true;
		//	SaveGame->Save();
		//}
		// Dev: -uicard=game,pause opens those cards in turn once the menu is up (screenshots of the cards without clicks).
		FString CardList;
		if (FParse::Value(CommandLine, TEXT("uicard="), CardList))
		{
			TArray<FString> Cards;
			CardList.ParseIntoArray(Cards, TEXT(","));
			for (const FString& Name : Cards)
			{
				if (Name == TEXT("pause"))
				{
					Later(0.3f, [this]() { OpenPauseMenu(); });
				}
				else
				{
					PuzzleUiCard(Name, 0, 0, 0);
				}
			}
		}
	}
}

void APuzzleGameMode::ReframeCamera()
{
	if (APuzzleCameraPawn* CameraPawn = Cast<APuzzleCameraPawn>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		if (GridManager)
		{
			CameraPawn->SetFramingBounds(GridManager->GetContentBounds(), GridManager->GetPickPlaneZ());
		}
	}
	if (EventSpots)
	{
		EventSpots->Refit();
	}
	if (EventCandles)
	{
		EventCandles->Refit();
	}
}

UPuzzleHUDWidget* APuzzleGameMode::GetUI() const
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	const APuzzleHUD* HUD = PC ? Cast<APuzzleHUD>(PC->GetHUD()) : nullptr;
	return HUD ? HUD->GetWidget() : nullptr;
}

void APuzzleGameMode::Shake(float Strength) const
{
	if (APuzzleCameraPawn* CameraPawn = Cast<APuzzleCameraPawn>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		CameraPawn->AddShake(Strength);
	}
}

void APuzzleGameMode::Haptic(float Intensity, float Duration) const
{
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->PlayDynamicForceFeedback(FMath::Clamp(Intensity, 0.f, 1.f), Duration, true, true, true, true);
	}
}

void APuzzleGameMode::PlaySfx(USoundBase* Sound, float Volume, float Pitch) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySound2D(this, Sound, Volume * SfxVolume, Pitch);
	}
}

void APuzzleGameMode::PlaySfxAt(USoundBase* Sound, const FVector& Where, float Volume, float Pitch) const
{
	const APlayerCameraManager* CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!Sound || !GridManager || !SfxPanning || !CameraManager)
	{
		PlaySfx(Sound, Volume, Pitch);
		return;
	}
	// -1 at the board's left edge, +1 at its right edge; kept short of hard left/right so nothing sounds one-eared.
	const float HalfWidth = FMath::Max(GridManager->GridWidth * GridManager->TileSpacing * 0.5f, 1.f);
	const float Pan = FMath::Clamp((Where.X - GridManager->GetActorLocation().X) / HalfWidth, -1.f, 1.f) * 0.7f;
	// Placed on a small circle in front of the listener at that angle (the camera is far away, so the board's real
	// width would only make a few degrees of difference).
	const FRotator View = CameraManager->GetCameraRotation();
	const float Angle = FMath::DegreesToRadians(Pan * 70.f);
	const FVector Source = CameraManager->GetCameraLocation()
		+ (View.Vector() * FMath::Cos(Angle) + FRotationMatrix(View).GetUnitAxis(EAxis::Y) * FMath::Sin(Angle)) * 200.f;
	UGameplayStatics::PlaySoundAtLocation(this, Sound, Source, Volume * SfxVolume, Pitch, 0.f, SfxPanning);
}

void APuzzleGameMode::PuzzlePerf(int32 MaxFps, int32 ResPercent, int32 Adaptive)
{
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->ConsoleCommand(FString::Printf(TEXT("t.MaxFPS %d"), FMath::Max(MaxFps, 0)));
	}
	for (TActorIterator<AHalloweenProps> It(GetWorld()); It; ++It)
	{
		It->SetPerfOverride(Adaptive != 0, ResPercent > 0 ? ResPercent / 100.f : 0.f);
	}
}

void APuzzleGameMode::PuzzleHide(const FString& What, int32 Hide)
{
	const bool bHide = Hide != 0;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (What == TEXT("board") && (It->IsA<AGridManager>() || It->IsA<APuzzleTile>()))
		{
			It->SetActorHiddenInGame(bHide);
		}
		else if (AHalloweenProps* Props = Cast<AHalloweenProps>(*It))
		{
			Props->SetLiteLayerHidden(What, bHide);
		}
		else if (What == TEXT("light"))
		{
			if (AGothicEnvironment* Env = Cast<AGothicEnvironment>(*It))
			{
				Env->SetBoardLightOn(!bHide);
			}
		}
	}
	if (What == TEXT("ui"))
	{
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->SetVisibility(bHide ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
		}
	}
}

void APuzzleGameMode::SetMusicVolume(float Volume)
{
	MusicVolume = FMath::Clamp(Volume, 0.f, 1.f);
	if (MusicComponent)
	{
		MusicComponent->SetVolumeMultiplier(MusicVolume * MusicGain);
	}
	if (SaveGame)
	{
		SaveGame->MusicVolume = MusicVolume;
		SaveGame->Save();
	}
}

void APuzzleGameMode::SetMuted(bool bMute)
{
	bMuted = bMute;
	// The engine's global volume multiplier scales every sound the audio device plays, whatever started it.
	ApplyMuteToEngine(bMuted);
	if (SaveGame)
	{
		SaveGame->bMuted = bMuted;
		SaveGame->Save();
	}
}

void APuzzleGameMode::SetSfxVolume(float Volume)
{
	SfxVolume = FMath::Clamp(Volume, 0.f, 1.f);
	if (SaveGame)
	{
		SaveGame->SfxVolume = SfxVolume;
		SaveGame->Save();
	}
}

void APuzzleGameMode::PlayNextTrack()
{
	// Loop lengths of the synthesized tracks (their wave assets loop, so the engine reports no duration).
	// Gain evens out their loudness (the mastered organ piece is ~3 dB hotter than the chant).
	struct FTrack { USoundBase* Sound; float Seconds; float Gain; };
	TArray<FTrack, TInlineAllocator<3>> Playlist;
	if (PuzzleDemo::IsDemo())
	{
		// No chant in the demo. The demo tune (/Game/Audio/MUS_Demo) plays in its place, then the organ piece, and round again.
		if (USoundBase* Tune = DemoMusic.LoadSynchronous())
		{
			const float Length = Tune->GetDuration();
			Playlist.Add({ Tune, (Length > 5.f && Length < 3600.f) ? Length : 120.f, 1.f });
		}
		Playlist.Add({ OrganMusicSound, 64.f, 0.72f });
	}
	else
	{
		Playlist.Add({ MusicSound, 106.f * 2.f, 1.f });
		Playlist.Add({ OrganMusicSound, 64.f, 0.72f });
	}
	const FTrack& Track = Playlist[MusicTrackIndex % Playlist.Num()];
	++MusicTrackIndex;
	UE_LOG(LogTemp, Display, TEXT("Music: %s for %.0f s"), *GetNameSafe(Track.Sound), Track.Seconds);
	if (!Track.Sound)
	{
		return;
	}

	constexpr float Crossfade = 5.f;
	if (MusicComponent)
	{
		MusicComponent->FadeOut(Crossfade, 0.f);
	}
	MusicGain = Track.Gain;
	const float Volume = MusicVolume * Track.Gain;
	MusicComponent = UGameplayStatics::SpawnSound2D(this, Track.Sound, Volume, 1.f, 0.f, nullptr, true, true);
	if (MusicComponent && MusicTrackIndex > 1)
	{
		MusicComponent->FadeIn(Crossfade, Volume);
	}
	GetWorldTimerManager().SetTimer(MusicTimerHandle, this, &APuzzleGameMode::PlayNextTrack, Track.Seconds - Crossfade, false);
}

void APuzzleGameMode::Later(float Delay, TFunction<void()> Callback)
{
	FTimerHandle& Handle = RoundTimers.AddDefaulted_GetRef();
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, MoveTemp(Callback)), FMath::Max(Delay, 0.01f), false);
}

// --- Flow --------------------------------------------------------------------

void APuzzleGameMode::StartRound()
{
	for (FTimerHandle& Handle : RoundTimers)
	{
		GetWorldTimerManager().ClearTimer(Handle);
	}
	RoundTimers.Reset();

	bGameOver = false;
	bPauseMenuOpen = false;
	if (GridManager)
	{
		GridManager->InitBoard();
	}
	if (PuzzleManager)
	{
		PuzzleManager->StartGame();
	}
	bPacketOpen = false;
	bExpandedRiddle = false;
	NextExpandedRiddleScore = ExpandedRiddleEvery;
	BotPackets = 0;
	bEventEndWaiting = false;
	if (bEventRun && HalloweenEvent)
	{
		HalloweenEvent->StartRun(); // every run of the event (also PLAY AGAIN after a game over) starts its counts and riddles afresh
		if (EventSpots)
		{
			EventSpots->Clear();
		}
	}
	if (TrickOrTreat)
	{
		TrickOrTreat->StartRound();
		if (UTrickOrTreat::IsEnabled() && FParse::Param(FCommandLine::Get(), TEXT("treatpacket")))
		{
			Later(2.5f, [this]()
			{
				if (Flow == EPuzzleFlow::Playing && TrickOrTreat && !TrickOrTreat->IsAvailable())
				{
					TrickOrTreat->ForceArrival();
					HandlePacketArrived();
				}
			});
		}
			// -packetevery=S: then another packet every S seconds, so that a short recording shows all three doors (the bot
			// takes them in turn, see -treatchoice) even when its score stays low.
			float PacketEvery = 0.f;
			if (FParse::Value(FCommandLine::Get(), TEXT("packetevery="), PacketEvery) && PacketEvery > 1.f)
			{
				FTimerHandle PacketTimer;
				GetWorldTimerManager().SetTimer(PacketTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					if (Flow == EPuzzleFlow::Playing && TrickOrTreat && !TrickOrTreat->IsAvailable() && !bPacketOpen)
					{
						TrickOrTreat->ForceArrival();
						HandlePacketArrived();
					}
				}), PacketEvery, true, 2.5f + PacketEvery);
			}
	}
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ResetRound();
	}
}

void APuzzleGameMode::ShowMenu()
{
	LeaveArcade();
	LeaveEventRun();
	for (FTimerHandle& Handle : RoundTimers)
	{
		GetWorldTimerManager().ClearTimer(Handle);
	}
	RoundTimers.Reset();

	Flow = EPuzzleFlow::Menu;
	bPauseMenuOpen = false;
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::Menu);
	}
}

void APuzzleGameMode::StartEndless()
{
	StartRound();
	Flow = EPuzzleFlow::Playing;
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::None);
	}
}

void APuzzleGameMode::Retry()
{
	StartEndless();
}

void APuzzleGameMode::OpenPauseMenu()
{
	if (Flow != EPuzzleFlow::Playing || bGameOver || bPacketOpen)
	{
		return;
	}
	bPauseMenuOpen = true;
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::Pause);
	}
}

void APuzzleGameMode::ClosePauseMenu()
{
	bPauseMenuOpen = false;
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::None);
	}
}

void APuzzleGameMode::TogglePauseMenu()
{
	if (bPauseMenuOpen)
	{
		ClosePauseMenu();
	}
	else
	{
		OpenPauseMenu();
	}
}

void APuzzleGameMode::TakeOver()
{
	SetAutoPlay(false);
	ClosePauseMenu();
}

void APuzzleGameMode::StartDemo()
{
	StartEndless();
	SetAutoPlay(true);
}

void APuzzleGameMode::SetCourse(int32 Width, int32 Height)
{
	if (PuzzleDemo::IsDemo() || !GridManager)
	{
		return;
	}
	GridManager->SetGridSize(Width, Height);
	if (SaveGame)
	{
		SaveGame->CourseWidth = GridManager->GridWidth;
		SaveGame->CourseHeight = GridManager->GridHeight;
		SaveGame->Save();
	}
	SyncBestToCourse();
	ReframeCamera();
	// A fresh, empty board of the new size sits behind the menu.
	StartRound();
}

void APuzzleGameMode::PlayBoard(int32 Size)
{
	// PLAY: the player picked a square board (4x4 to 8x8) and the game starts on it.
	if (!PuzzleDemo::IsDemo())
	{
		SetCourse(Size, Size);
	}
	StartEndless();
}

void APuzzleGameMode::SetOptions(bool bRelics, bool bBonusTiles)
{
	if (PuzzleManager)
	{
		PuzzleManager->SetExtrasEnabled(bRelics);
		PuzzleManager->SetBonusTilesEnabled(bBonusTiles);
	}
	if (SaveGame)
	{
		SaveGame->bOptionRelics = bRelics;
		SaveGame->bOptionBonusTiles = bBonusTiles;
		SaveGame->Save();
	}
	StartRound();
}

bool APuzzleGameMode::IsBoardInputEnabled() const
{
	return Flow == EPuzzleFlow::Playing && !bGameOver && !bAutoPlayEnabled && !bPauseMenuOpen && !bPacketOpen;
}

void APuzzleGameMode::RequestRelic(ERelic Relic)
{
	if (!IsBoardInputEnabled() || !PuzzleManager)
	{
		return;
	}
	if (Relic == ERelic::Reroll)
	{
		if (PuzzleManager->UseReroll())
		{
			PlaySfx(RelicSound, 0.8f, 1.05f);
			Haptic(0.3f, 0.15f);
		}
	}
	else if (InputHandler && PuzzleManager->GetRelicCharges(ERelic::HolyLight) > 0)
	{
		InputHandler->ToggleHolyTargeting();
	}
}

// --- Rule events -> feedback ---------------------------------------------------
// Feedback is delayed to match the visuals: pieces fly in for ArriveDuration before they land and clears pop.

void APuzzleGameMode::HandlePiecePlaced()
{
	Later(AGridManager::ArriveDuration, [this]()
	{
		Haptic(0.3f, 0.12f);
		PlaySfxAt(PlaceSound, GridManager ? GridManager->GetLastPlaceCentroid() : FVector::ZeroVector);
		Shake(1.5f);
	});
}

void APuzzleGameMode::SyncBestToCourse()
{
	if (PuzzleDemo::IsDemo() || !SaveGame || !GridManager)
	{
		return;
	}
	const int32 Key = GridManager->GridWidth * 10 + GridManager->GridHeight;
	if (SaveGame->BestByBoard.Num() == 0 && SaveGame->BestScore > 0)
	{
		SaveGame->BestByBoard.Add(Key, SaveGame->BestScore); // an older save: its one best goes to the board in use
	}
	SaveGame->BestScore = SaveGame->BestByBoard.FindRef(Key);
}

void APuzzleGameMode::SyncDemoBest()
{
	if (PuzzleDemo::IsDemo() && SaveGame)
	{
		(PuzzleDemo::Mode() == 1 ? SaveGame->DemoBest1 : SaveGame->DemoBest2) = SaveGame->BestScore;
	}
}

void APuzzleGameMode::StartDemoGame(int32 Mode)
{
	if (!PuzzleDemo::IsDemo() || !GridManager || !PuzzleManager)
	{
		return;
	}
	SyncDemoBest(); // the best of the mode we leave
	PuzzleDemo::GMode = (Mode == 1) ? 1 : 2;
	if (SaveGame)
	{
		SaveGame->BestScore = PuzzleDemo::Mode() == 1 ? SaveGame->DemoBest1 : SaveGame->DemoBest2;
		SaveGame->Save();
	}
	PuzzleManager->SetExtrasEnabled(true);
	PuzzleManager->SetBonusTilesEnabled(PuzzleDemo::BonusTiles());
	GridManager->SetGridSize(PuzzleDemo::BoardSize(), PuzzleDemo::BoardSize());
	ReframeCamera();
	StartEndless();
}

// --- The Halloween seasonal event run (Specs/TrickOrTreatEvent.md) ---------------------------------------------------------

void APuzzleGameMode::StartEventRun()
{
	if (!GridManager || !PuzzleManager || !HalloweenEvent)
	{
		return;
	}
	bEventRun = true;
	UWorld* World = GetWorld();
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	if (!EventSpots)
	{
		EventSpots = World->SpawnActor<AEventSpots>(AEventSpots::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	}
	if (!EventCandles)
	{
		EventCandles = World->SpawnActor<AEventCandles>(AEventCandles::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	}
	// The floor starts empty: the scenery's own cauldrons, bats and steam are taken away for the run, and the wall candles too.
	for (TActorIterator<AHalloweenProps> It(World); It; ++It)
	{
		It->SetEmptyFloor(true);
	}
	for (TActorIterator<AGothicEnvironment> It(World); It; ++It)
	{
		It->SetWallCandlesHidden(true);
	}
	// The event is played on 6x6 with relics, luck and bonus tiles on, whatever the player's own options say.
	PuzzleManager->SetExtrasEnabled(true);
	PuzzleManager->SetBonusTilesEnabled(true);
	GridManager->SetGridSize(UHalloweenEvent::BoardSize, UHalloweenEvent::BoardSize);
	ReframeCamera();
	StartEndless();
	HalloweenEvent->StartRun();
	BotSeenRiddles.Reset();
	if (EventSpots)
	{
		EventSpots->Clear();
	}
	if (EventCandles)
	{
		EventCandles->SetFifths(SaveGame ? FMath::Min(SaveGame->EventSuccessDays.Num(), AEventCandles::Fifths) : 0, false);
	}
}

void APuzzleGameMode::LeaveEventRun()
{
	if (!bEventRun)
	{
		return;
	}
	bEventRun = false;
	bEventEndWaiting = false;
	bPacketOpen = false;
	// Back to the options and board size the player picked in the menus.
	if (SaveGame && PuzzleManager && GridManager)
	{
		PuzzleManager->SetExtrasEnabled(SaveGame->bOptionRelics);
		PuzzleManager->SetBonusTilesEnabled(SaveGame->bOptionBonusTiles);
		GridManager->SetGridSize(SaveGame->CourseWidth, SaveGame->CourseHeight);
		ReframeCamera();
	}
	// The scenery's own props come back, the event's spots and candles go.
	for (TActorIterator<AHalloweenProps> It(GetWorld()); It; ++It)
	{
		It->SetEmptyFloor(false);
	}
	for (TActorIterator<AGothicEnvironment> It(GetWorld()); It; ++It)
	{
		It->SetWallCandlesHidden(false);
	}
	if (EventSpots)
	{
		EventSpots->Clear();
	}
	if (EventCandles)
	{
		EventCandles->SetFifths(0, false);
	}
	// The theme goes back to what the Theme option asks for (the map is loaded again when it differs).
	const EPuzzleTheme Wanted = DesiredTheme();
	if (Wanted != PuzzleStyle::GetTheme())
	{
		PuzzleStyle::SetTheme(Wanted);
		UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
	}
}

void APuzzleGameMode::HandleRiddleDue()
{
	// The clear that reached the score plays out first, then the riddle appears at once (there is no button to open it later).
	Later(AGridManager::ArriveDuration + 1.2f, [this]() { OpenRiddle(); });
}

void APuzzleGameMode::OpenRiddle()
{
	if ((!bEventRun && !bExpandedRiddle) || !HalloweenEvent || Flow != EPuzzleFlow::Playing || bGameOver || bPacketOpen)
	{
		bExpandedRiddle = bExpandedRiddle && bPacketOpen; // an Expanded riddle that cannot open now is dropped
		return;
	}
	if (bPauseMenuOpen)
	{
		Later(1.f, [this]() { OpenRiddle(); }); // the pause menu is open: the riddle waits for it to close
		return;
	}
	bPacketOpen = true;
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	const bool bSaved = SaveGame && !bAutoPlayEnabled;
	HalloweenEvent->StartRiddle(bSaved ? SaveGame->SeenRiddles : BotSeenRiddles);
	if (bSaved)
	{
		SaveGame->Save();
	}
	PlaySfx(RelicSound, 0.8f, 0.9f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::Riddle);
	}
	if (bAutoPlayEnabled)
	{
		// The bot answers at random, reads the lore, then goes on.
		Later(2.4f, [this]()
		{
			AnswerRiddle(FMath::RandRange(0, 3));
			Later(2.2f, [this]() { FinishRiddle(); });
		});
	}
}

void APuzzleGameMode::StartRiddleFromMenu()
{
	if (PuzzleDemo::IsDemo() || !HalloweenEvent || bPacketOpen)
	{
		return;
	}
	bRiddleStandalone = true;
	bPacketOpen = true;
	HalloweenEvent->StartRiddle(SaveGame ? SaveGame->SeenRiddles : BotSeenRiddles);
	if (SaveGame)
	{
		SaveGame->Save();
	}
	PlaySfx(RelicSound, 0.8f, 0.9f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::Riddle);
	}
}

void APuzzleGameMode::OpenRiddleNow()
{
	if (!bEventRun)
	{
		StartEventRun();
	}
	OpenRiddle();
}

void APuzzleGameMode::AnswerRiddle(int32 Position)
{
	if (!bPacketOpen || !HalloweenEvent || HalloweenEvent->GetRiddle() < 0 || HalloweenEvent->GetChosenPosition() >= 0)
	{
		return;
	}
	const bool bRight = HalloweenEvent->AnswerRiddle(Position);
	PlaySfx(bRight ? HolySound : ComboLostSound, 0.8f, bRight ? 1.02f : 0.9f);
	Haptic(bRight ? 0.4f : 0.6f, 0.25f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowRiddleResult(bRight);
	}
}

void APuzzleGameMode::FinishRiddle()
{
	if (!bPacketOpen || !HalloweenEvent)
	{
		return;
	}
	if (bRiddleStandalone)
	{
		// Standalone quiz: no luck, spots or event end; back to the main menu.
		HalloweenEvent->FinishRiddle();
		bRiddleStandalone = false;
		bPacketOpen = false;
		ShowMenu();
		return;
	}
	const bool bRight = HalloweenEvent->WasLastRight();
	HalloweenEvent->FinishRiddle();
	bPacketOpen = false;
	if (bExpandedRiddle)
	{
		// Expanded play: a right answer adds luck, a wrong one costs nothing; back to the board.
		bExpandedRiddle = false;
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowCard(EPuzzleCard::None);
		}
		if (bRight && PuzzleManager)
		{
			PuzzleManager->GrantLuck(ExpandedRiddleLuck);
		}
		return;
	}
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::None);
	}
	// A Treat! puts a cauldron on the floor, a Trick! a pumpkin.
	if (EventSpots)
	{
		if (bRight)
		{
			EventSpots->AddCauldron();
		}
		else
		{
			EventSpots->AddPumpkin();
		}
	}
	if (HalloweenEvent->IsLost())
	{
		Later(1.6f, [this]() { EventEnd(false); });
	}
	else if (bRight && HalloweenEvent->GetTreats() == UHalloweenEvent::TreatsToWin && SaveGame && !bAutoPlayEnabled)
	{
		// Five treats: a success, but only the first one of the day (by the system's date). Later runs of the day play on.
		const int32 Today = UHalloweenEvent::TodayNumber();
		if (!SaveGame->EventSuccessDays.Contains(Today))
		{
			SaveGame->EventSuccessDays.Add(Today);
			if (SaveGame->EventSuccessDays.Num() >= AEventCandles::Fifths)
			{
				SaveGame->bHalloweenUnlocked = true;
			}
			SaveGame->Save();
			Later(1.2f, [this]()
			{
				if (EventCandles)
				{
					EventCandles->SetFifths(FMath::Min(SaveGame->EventSuccessDays.Num(), AEventCandles::Fifths), true);
				}
			});
			Later(3.2f, [this]() { EventEnd(true); });
		}
	}
}

void APuzzleGameMode::EventEnd(bool bSuccess)
{
	if (!bEventRun || bEventEndWaiting)
	{
		return;
	}
	bEventEndWaiting = true;
	bPacketOpen = true; // the run is over: the board takes no more input
	EventEndStart = GetWorld()->GetTimeSeconds();
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowEventEnd(bSuccess);
	}
	if (bAutoPlayEnabled)
	{
		// The bot starts the next run by itself.
		Later(4.f, [this]()
		{
			if (bEventEndWaiting)
			{
				bEventEndWaiting = false;
				bPacketOpen = false;
				StartEventRun();
			}
		});
	}
}

void APuzzleGameMode::DevAnswerTreats(int32 Count)
{
	if (!bEventRun)
	{
		StartEventRun();
	}
	// Each answer goes through the same functions a player's taps do: the riddle opens, the right answer is picked, CONTINUE.
	for (int32 I = 0; I < Count; ++I)
	{
		Later(0.6f + 1.4f * I, [this]()
		{
			OpenRiddle();
			if (HalloweenEvent && HalloweenEvent->GetRiddle() >= 0)
			{
				AnswerRiddle(HalloweenEvent->RightPosition());
			}
		});
		Later(1.2f + 1.4f * I, [this]() { FinishRiddle(); });
	}
}

void APuzzleGameMode::DevSetEventDays(int32 Count)
{
	if (SaveGame)
	{
		SaveGame->EventSuccessDays.Reset();
		for (int32 I = 1; I <= Count; ++I)
		{
			SaveGame->EventSuccessDays.Add(I); // days long ago, never today
		}
		SaveGame->bHalloweenUnlocked = Count >= AEventCandles::Fifths;
		SaveGame->Save();
	}
}

void APuzzleGameMode::EventEndTapped()
{
	// A click or touch is taken once the screen has faded to black and the words are up.
	if (!bEventEndWaiting || GetWorld()->GetTimeSeconds() - EventEndStart < 2.f)
	{
		return;
	}
	bEventEndWaiting = false;
	bPacketOpen = false;
	ShowMenu();
}

void APuzzleGameMode::StartEventFromMenu()
{
	if (PuzzleDemo::IsDemo() || !UHalloweenEvent::IsActiveToday())
	{
		return;
	}
	if (PuzzleStyle::GetTheme() != EPuzzleTheme::Halloween)
	{
		GPendingEventRun = true;
		PuzzleStyle::SetTheme(EPuzzleTheme::Halloween);
		UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
		return;
	}
	StartEventRun();
}

EPuzzleTheme APuzzleGameMode::DesiredTheme() const
{
	return UHalloweenEvent::ThemeFor(SaveGame);
}

void APuzzleGameMode::CycleThemeMode()
{
	if (PuzzleDemo::IsDemo() || !SaveGame)
	{
		return;
	}
	uint8 Mode = static_cast<uint8>((SaveGame->ThemeMode + 1) % 3);
	if (Mode == 2 && !SaveGame->bHalloweenUnlocked)
	{
		Mode = 0; // Halloween is a choice only once the candles are full
	}
	SaveGame->ThemeMode = Mode;
	SaveGame->Save();
	const EPuzzleTheme Wanted = DesiredTheme();
	if (Wanted != PuzzleStyle::GetTheme())
	{
		PuzzleStyle::SetTheme(Wanted);
		UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)));
	}
}

void APuzzleGameMode::CheckDemoCap()
{
	if (!PuzzleDemo::IsDemo() || bArcade || (bAutoPlayEnabled && !PuzzleDemo::IsCapTest()) || bGameOver || !PuzzleManager || PuzzleManager->Score < PuzzleDemo::ScoreCap())
	{
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("Demo cap reached: score %d, %.1f s into the round"), PuzzleManager->Score, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f);
	// The round ends here, once the last clear has played out: no more moves, the demo-complete card, a fanfare.
	bGameOver = true;
	Flow = EPuzzleFlow::Finished;
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	bLastNewBest = false;
	if (SaveGame && PuzzleManager->Score > SaveGame->BestScore)
	{
		SaveGame->BestScore = PuzzleManager->Score;
		SyncDemoBest();
		bLastNewBest = true;
		SaveGame->Save();
	}
	Later(AGridManager::ArriveDuration + 1.6f, [this]()
	{
		PlaySfx(RelicSound);
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowCard(EPuzzleCard::DemoDone);
		}
	});
}

void APuzzleGameMode::HandleCleared(const FPuzzleClearEvent& Event)
{
	if (SaveGame && !PuzzleDemo::IsDemo() && !bArcade && !bAutoPlayEnabled && !Event.bHolyLight)
	{
		// The Stats card (saved with the next game over).
		SaveGame->RoutesCleared += Event.Result.Lines;
		for (const FRouteInfo& Route : Event.Result.Routes)
		{
			SaveGame->LongestRoute = FMath::Max(SaveGame->LongestRoute, Route.Cells.Num());
		}
	}
	CheckArcadeWin();
	CheckDemoCap();
	const float Delay = Event.bHolyLight ? 0.1f : AGridManager::ArriveDuration + 0.1f;
	Later(Delay, [this, Event]()
	{
		const int32 Lines = Event.Result.Lines;
		Haptic(Event.bHolyLight ? 0.9f : 0.45f + 0.15f * Lines, 0.3f);
		// Each clear sounds from where it happened on the board.
		if (Event.bHolyLight)
		{
			PlaySfxAt(HolySound, Event.Centroid);
		}
		else
		{
			// The bell climbs a little with each combo step.
			PlaySfxAt(ClearSound, Event.Centroid, 1.f, FMath::Pow(2.f, FMath::Clamp(Event.Combo - 1, 0, 7) / 24.f));
		}
		if (Event.Result.Bonuses.Num() > 0)
		{
			PlaySfxAt(HolySound, Event.Centroid, 0.7f, 1.08f);
		}
		Shake(Event.bHolyLight ? 12.f : 5.f + 4.f * Lines);
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowClear(Event);
		}
	});
	if (TrickOrTreat && TrickOrTreat->CheckArrival())
	{
		HandlePacketArrived();
	}
	if (bEventRun && HalloweenEvent && HalloweenEvent->CheckRiddleDue())
	{
		HandleRiddleDue();
	}
	else
	{
		CheckExpandedRiddle();
	}
}

void APuzzleGameMode::CheckExpandedRiddle()
{
	if (!bEventRun && HalloweenEvent && PuzzleManager && PuzzleManager->bRelicsEnabled && !PuzzleDemo::IsDemo() && !bArcade
		&& !bExpandedRiddle && !bPacketOpen && PuzzleManager->Score >= NextExpandedRiddleScore)
	{
		// Expanded play: a riddle at every 500 points (the next one 500 after the last threshold passed).
		NextExpandedRiddleScore = (PuzzleManager->Score / ExpandedRiddleEvery + 1) * ExpandedRiddleEvery;
		bExpandedRiddle = true;
		HandleRiddleDue();
	}
}

void APuzzleGameMode::HandleComboBroken(int32 LostCombo)
{
	Later(AGridManager::ArriveDuration, [this, LostCombo]()
	{
		if (LostCombo >= 2)
		{
			PlaySfx(ComboLostSound, 0.7f);
		}
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowComboBroken(LostCombo);
		}
	});
}

void APuzzleGameMode::HandleRelicGained(ERelic Relic)
{
	Later(AGridManager::ArriveDuration + 0.7f, [this, Relic]()
	{
		PlaySfx(RelicSound);
		Haptic(0.4f, 0.2f);
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowRelicGained(Relic);
		}
	});
}

void APuzzleGameMode::HandleBonusSpawned(FIntPoint Cell)
{
	const FVector Where = GridManager ? GridManager->GetWorldLocationForCell(Cell.X, Cell.Y) : FVector::ZeroVector;
	// Matches the drop of the tile in AGridManager::SpawnBonusTile.
	Later(AGridManager::ArriveDuration + 0.6f + 0.45f, [this, Where]()
	{
		PlaySfx(RelicSound, 0.8f, 1.12f);
		Haptic(0.3f, 0.15f);
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowBonusSpawned(Where);
		}
	});
}

void APuzzleGameMode::HandleFinished()
{
	// Using up the last preset piece ends the round: that is a win when the step's other goals are met.
	CheckArcadeWin();
	if (bArcade && ArcadeState != EArcadeState::Playing)
	{
		return; // already won or failed
	}
	bGameOver = true;
	Flow = EPuzzleFlow::Finished;
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}

	bLastNewBest = false;
	// The demo bot's results never touch the player's progress.
	if (SaveGame && !bArcade && !bAutoPlayEnabled && PuzzleManager)
	{
		bool bChanged = false;
		if (!PuzzleDemo::IsDemo())
		{
			// RoutesCleared already holds this game's routes, GamesPlayed does not yet: take them out to get the rank the game started at.
			const int32 Before = PuzzleRank::Points(SaveGame->RoutesCleared - PuzzleManager->RoutesCleared, SaveGame->GamesPlayed);
			++SaveGame->GamesPlayed;
			RankBeforeGame = PuzzleRank::RankOf(Before);
			RankAfterGame = PuzzleRank::RankOf(PuzzleRank::Points(SaveGame->RoutesCleared, SaveGame->GamesPlayed));
			if (RankAfterGame >= PuzzleRank::HalloweenRank)
			{
				SaveGame->bHalloweenUnlocked = true; // the rank opens the look, besides the five event days
			}
			bChanged = true;
		}
		if (PuzzleManager->Score > SaveGame->BestScore)
		{
			SaveGame->BestScore = PuzzleManager->Score;
			if (!PuzzleDemo::IsDemo() && GridManager)
			{
				SaveGame->BestByBoard.Add(GridManager->GridWidth * 10 + GridManager->GridHeight, PuzzleManager->Score);
			}
			SyncDemoBest();
			bLastNewBest = true;
			bChanged = true;
		}
		if (bChanged)
		{
			SaveGame->Save();
		}
	}

	Later(AGridManager::ArriveDuration + 0.35f, [this]()
	{
		PlaySfx(GameOverSound);
		Shake(14.f);
		if (GridManager)
		{
			GridManager->CollapseBoard();
		}
	});

	if (bArcade)
	{
		ArcadeState = EArcadeState::Failed;
		ArcadeFailReason = (GridManager && GridManager->IsOutOfCuratedPieces()) ? TEXT("Out of pieces!") : TEXT("No room left!");
		Later(2.0f, [this]()
		{
			if (bArcade && ArcadeState == EArcadeState::Failed)
			{
				Flow = EPuzzleFlow::Menu;
				if (UPuzzleHUDWidget* UI = GetUI())
				{
					UI->ShowCard(EPuzzleCard::ArcadeFail);
				}
			}
		});
		return;
	}

	Later(2.0f, [this]()
	{
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowCard(EPuzzleCard::GameOver);
		}
	});

	if (bAutoPlayEnabled)
	{
		Later(2.0f + BotRestartDelay, [this]() { Retry(); });
	}
}

// --- Trick-or-Treat packet ------------------------------------------------------

void APuzzleGameMode::HandlePacketArrived()
{
	// It knocks once the clear that earned it has played out.
	Later(AGridManager::ArriveDuration + 1.0f, [this]()
	{
		PlaySfx(RelicSound, 0.9f, 0.8f);
		Haptic(0.4f, 0.25f);
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowPacketArrived();
		}
		if (bAutoPlayEnabled)
		{
			Later(1.6f, [this]() { BotOpenPacket(); });
		}
	});
}

void APuzzleGameMode::OpenPacket()
{
	if (!TrickOrTreat || !TrickOrTreat->IsAvailable() || Flow != EPuzzleFlow::Playing || bGameOver || bPauseMenuOpen)
	{
		return;
	}
	bPacketOpen = true;
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	PlaySfx(RelicSound, 0.8f, 0.95f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::Packet);
	}
}

void APuzzleGameMode::ClosePacket()
{
	bPacketOpen = false;
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::None);
	}
}

void APuzzleGameMode::ChooseTreat()
{
	if (bPacketOpen)
	{
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowCard(EPuzzleCard::Treat);
		}
	}
}

void APuzzleGameMode::BuyTreat(int32 Offer)
{
	if (!bPacketOpen || !TrickOrTreat)
	{
		return;
	}
	TrickOrTreat->BuyTreat(Offer, [this, Offer](bool bSuccess)
	{
		if (!bSuccess)
		{
			return;
		}
		TrickOrTreat->Consume();
		ClosePacket();
		PlaySfx(HolySound, 0.8f, 1.04f);
		Haptic(0.5f, 0.25f);
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowTreatBought(Offer);
		}
	});
}

void APuzzleGameMode::ChooseTrick()
{
	if (!bPacketOpen || !TrickOrTreat)
	{
		return;
	}
	TrickOrTreat->Consume();
	const int32 Segment = TrickOrTreat->SpinTrick();
	PlaySfx(RelicSound, 0.8f, 1.1f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowWheel(Segment);
	}
}

void APuzzleGameMode::FinishTrick(int32 Segment)
{
	if (!TrickOrTreat)
	{
		return;
	}
	const bool bGood = UTrickOrTreat::IsGoodSegment(Segment);
	const FString Line = TrickOrTreat->ApplyTrick(Segment);
	PlaySfx(bGood ? HolySound : ComboLostSound, 0.9f, bGood ? 1.02f : 0.85f);
	Shake(bGood ? 4.f : 9.f);
	Haptic(bGood ? 0.4f : 0.8f, 0.3f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowTrickResult(Segment, Line);
	}
	Later(1.8f, [this]() { ClosePacket(); });
}

void APuzzleGameMode::BotOpenPacket()
{
	if (!bAutoPlayEnabled || !TrickOrTreat || !TrickOrTreat->IsAvailable())
	{
		return;
	}
	OpenPacket();
	if (!bPacketOpen)
	{
		return;
	}
	// 0 treat, 1 trick, 2 riddle: in turn, unless -treatchoice= picks one (a comma list such as riddle,trick is taken in turn).
	FString ChoiceList;
	FParse::Value(FCommandLine::Get(), TEXT("treatchoice="), ChoiceList, false);   // up to the next space: the default stops at the first comma
	TArray<FString> Choices;
	ChoiceList.ParseIntoArray(Choices, TEXT(","));
	int32 Door = BotPackets % 3;
	if (Choices.Num() > 0)
	{
		const FString& Pick = Choices[BotPackets % Choices.Num()];
		Door = Pick.Equals(TEXT("treat"), ESearchCase::IgnoreCase) ? 0 : Pick.Equals(TEXT("trick"), ESearchCase::IgnoreCase) ? 1 : 2;
	}
	++BotPackets;
	Later(1.4f, [this, Door]()
	{
		if (Door == 0)
		{
			ChooseTreat();
			// -treatoffer=N: which offer the bot buys (default the first).
			int32 Offer = 0;
			FParse::Value(FCommandLine::Get(), TEXT("treatoffer="), Offer);
			Later(1.8f, [this, Offer]() { BuyTreat(Offer); });
		}
		else if (Door == 1)
		{
			ChooseTrick();
		}
		else
		{
			ChooseTrick(); // the packet's riddle door was replaced by the event riddles
		}
	});
}

// --- Auto-play ---------------------------------------------------------------

void APuzzleGameMode::ToggleAutoPlay()
{
	SetAutoPlay(!bAutoPlayEnabled);
}

void APuzzleGameMode::SetAutoPlay(bool bEnabled)
{
	bAutoPlayEnabled = bEnabled;

	if (!bAutoPlayEnabled)
	{
		GetWorldTimerManager().ClearTimer(BotTimerHandle);
		return;
	}

	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}
	// -botinterval=S: seconds between the bot's moves (a slower demo for recordings).
	float Interval = BotMoveInterval;
	FParse::Value(FCommandLine::Get(), TEXT("botinterval="), Interval);
	GetWorldTimerManager().SetTimer(BotTimerHandle, this, &APuzzleGameMode::BotTick, FMath::Max(Interval, 0.2f), true);

	// Take over from wherever the flow currently stands.
	switch (Flow)
	{
	case EPuzzleFlow::Menu:
		StartEndless();
		break;
	case EPuzzleFlow::Finished:
		Later(1.f, [this]() { Retry(); });
		break;
	default:
		break;
	}
}

void APuzzleGameMode::BotTick()
{
	if (bAutoPlayEnabled && BotPlayer && Flow == EPuzzleFlow::Playing && !bGameOver && !bPauseMenuOpen && !bPacketOpen)
	{
		BotPlayer->TakeBestAction();
	}
}
