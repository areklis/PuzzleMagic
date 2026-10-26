#include "PuzzleGameMode.h"
#include "GridManager.h"
#include "PuzzleManager.h"
#include "PuzzleCameraPawn.h"
#include "PuzzleInputHandler.h"
#include "PuzzleBotPlayer.h"
#include "PuzzleHUD.h"
#include "PuzzleHUDWidget.h"
#include "PuzzleFX.h"
#include "PuzzleSaveGame.h"
#include "GothicEnvironment.h"
#include "HalloweenProps.h"
#include "TrickOrTreat.h"
#include "Kismet/GameplayStatics.h"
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

APuzzleGameMode::APuzzleGameMode()
{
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
}

void APuzzleGameMode::StartAudioRecording(float Seconds)
{
	// The engine mutes an unfocused window (UnfocusedVolumeMultiplier = 0), which would silence the capture.
	FApp::SetUnfocusedVolumeMultiplier(1.f);
	FAudioDevice* AudioDevice = GetWorld() ? GetWorld()->GetAudioDeviceRaw() : nullptr;
	if (FParse::Param(FCommandLine::Get(), TEXT("DeterministicAudio")) && AudioDevice)
	{
		MixCapture = MakeShared<FPuzzleMixCapture, ESPMode::ThreadSafe>();
		AudioDevice->RegisterSubmixBufferListener(MixCapture.ToSharedRef(), AudioDevice->GetMainSubmixObject());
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
			if (FAudioDevice* Device = GetWorld() ? GetWorld()->GetAudioDeviceRaw() : nullptr)
			{
				Device->UnregisterSubmixBufferListener(MixCapture.ToSharedRef(), Device->GetMainSubmixObject());
			}
			static_cast<FPuzzleMixCapture*>(MixCapture.Get())->WriteWav(FPaths::ProjectSavedDir() / TEXT("Recording") / TEXT("demo_audio.wav"));
			MixCapture.Reset();
		}
		else
		{
			UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, TEXT("demo_audio"), FPaths::ProjectSavedDir() / TEXT("Recording"));
		}
		UE_LOG(LogTemp, Display, TEXT("PuzzleRecord: audio saved"));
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

void APuzzleGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (FrameCaptureTicker.IsValid())
	{
		FTSTicker::RemoveTicker(FrameCaptureTicker);
		FrameCaptureTicker.Reset();
	}
	Super::EndPlay(EndPlayReason);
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
	PuzzleManager = NewObject<UPuzzleManager>(this);

	if (GetWorld())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = this;
		GridManager = GetWorld()->SpawnActor<AGridManager>(GridManagerClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		InputHandler = GetWorld()->SpawnActor<APuzzleInputHandler>(InputHandlerClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		Environment = GetWorld()->SpawnActor<AGothicEnvironment>(AGothicEnvironment::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		GetWorld()->SpawnActor<AHalloweenProps>(AHalloweenProps::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	}

	if (GridManager)
	{
		PuzzleManager->BindToGrid(GridManager);
		if (SaveGame)
		{
			GridManager->SetGridSize(SaveGame->CourseWidth, SaveGame->CourseHeight);
		}
	}
	if (SaveGame)
	{
		PuzzleManager->SetExtrasEnabled(SaveGame->bOptionRelics);
		PuzzleManager->bBonusTilesEnabled = SaveGame->bOptionBonusTiles || FParse::Param(FCommandLine::Get(), TEXT("bonustiles"));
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
	// -treatpacket: a packet arrives a moment into every round (combos, relics and luck switch on for it), for the trailer.
	if (FParse::Param(FCommandLine::Get(), TEXT("treatpacket")))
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
	if (FParse::Param(CommandLine, TEXT("benchlog")))
	{
		PhoneBench::Start();
	}
	if (FParse::Param(CommandLine, TEXT("lessons")))
	{
		StartLessons();
	}
	else if (FParse::Param(CommandLine, TEXT("demo")))
	{
		StartEndless();
		SetAutoPlay(true);
	}
	else
	{
		StartRound();
		ShowMenu();
		// First launch (or -tutorial): open the "How to play" pages over the menu.
		const bool bForceTutorial = FParse::Param(CommandLine, TEXT("tutorial"));
		if (SaveGame && (!SaveGame->bSeenTutorial || bForceTutorial))
		{
			if (UPuzzleHUDWidget* UI = GetUI())
			{
				int32 Page = 0;
				FParse::Value(CommandLine, TEXT("tutorialpage="), Page);
				UI->ShowTutorial(Page);
			}
			SaveGame->bSeenTutorial = true;
			SaveGame->Save();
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

void APuzzleGameMode::PlayNextTrack()
{
	// Loop lengths of the synthesized tracks (their wave assets loop, so the engine reports no duration).
	// Gain evens out their loudness (the mastered organ piece is ~3 dB hotter than the chant).
	struct FTrack { USoundBase* Sound; float Seconds; float Gain; };
	const FTrack Playlist[] = { { MusicSound, 106.f * 2.f, 1.f }, { OrganMusicSound, 64.f, 0.72f } };
	const FTrack& Track = Playlist[MusicTrackIndex % UE_ARRAY_COUNT(Playlist)];
	++MusicTrackIndex;
	if (!Track.Sound)
	{
		return;
	}

	constexpr float Crossfade = 5.f;
	if (MusicComponent)
	{
		MusicComponent->FadeOut(Crossfade, 0.f);
	}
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
	BotPackets = 0;
	if (TrickOrTreat)
	{
		TrickOrTreat->StartRound();
		if (FParse::Param(FCommandLine::Get(), TEXT("treatpacket")))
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
	if (!GridManager)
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
	ReframeCamera();
	// A fresh, empty board of the new size sits behind the menu.
	StartRound();
}

void APuzzleGameMode::SetOptions(bool bRelics, bool bBonusTiles)
{
	if (PuzzleManager)
	{
		PuzzleManager->SetExtrasEnabled(bRelics);
		PuzzleManager->bBonusTilesEnabled = bBonusTiles;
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

void APuzzleGameMode::HandleCleared(const FPuzzleClearEvent& Event)
{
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
	bGameOver = true;
	Flow = EPuzzleFlow::Finished;
	if (InputHandler)
	{
		InputHandler->CancelInteraction();
	}

	bLastNewBest = false;
	// The demo bot's results never touch the player's progress.
	if (SaveGame && !bAutoPlayEnabled && PuzzleManager && PuzzleManager->Score > SaveGame->BestScore)
	{
		SaveGame->BestScore = PuzzleManager->Score;
		bLastNewBest = true;
		SaveGame->Save();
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

void APuzzleGameMode::ChooseRiddle()
{
	if (!bPacketOpen || !TrickOrTreat)
	{
		return;
	}
	TrickOrTreat->Consume();
	const bool bSaved = SaveGame && !bAutoPlayEnabled;
	TrickOrTreat->StartRiddle(bSaved ? SaveGame->SeenRiddles : BotSeenRiddles);
	if (bSaved)
	{
		SaveGame->Save();
	}
	PlaySfx(RelicSound, 0.8f, 0.95f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowCard(EPuzzleCard::Riddle);
	}
}

void APuzzleGameMode::AnswerRiddle(int32 Position)
{
	if (!bPacketOpen || !TrickOrTreat || TrickOrTreat->GetChosenPosition() >= 0)
	{
		return;
	}
	const bool bRight = TrickOrTreat->AnswerRiddle(Position);
	PlaySfx(bRight ? HolySound : ComboLostSound, 0.8f, bRight ? 1.02f : 0.9f);
	Haptic(bRight ? 0.4f : 0.6f, 0.25f);
	if (UPuzzleHUDWidget* UI = GetUI())
	{
		UI->ShowRiddleResult(bRight);
	}
}

void APuzzleGameMode::FinishRiddle()
{
	ClosePacket();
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
	FParse::Value(FCommandLine::Get(), TEXT("treatchoice="), ChoiceList);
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
			ChooseRiddle();
			// The bot "reads" the question, knows the answer three times in four, then lets the tale be read.
			Later(5.f, [this]()
			{
				if (!TrickOrTreat || !bPacketOpen)
				{
					return;
				}
				const int32 Right = TrickOrTreat->RightPosition();
				AnswerRiddle(FMath::FRand() < 0.75f ? Right : (Right + 1 + FMath::RandRange(0, 2)) % 4);
				Later(7.f, [this]() { if (bPacketOpen) { FinishRiddle(); } });
			});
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
