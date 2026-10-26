#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "PuzzleTypes.h"
#include "Containers/Ticker.h"
#include "ISubmixBufferListener.h"
#include "PuzzleGameMode.generated.h"

class AGridManager;
class UPuzzleManager;
class APuzzleInputHandler;
class APuzzleHUD;
class UPuzzleHUDWidget;
class UPuzzleBotPlayer;
class UPuzzleSaveGame;
class UTrickOrTreat;
class USoundBase;
struct FPuzzleClearEvent;

UENUM(BlueprintType)
enum class EPuzzleFlow : uint8
{
	Menu,
	Playing,
	Finished
};

UCLASS()
class PUZZLEGAME5X5_API APuzzleGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	APuzzleGameMode();

	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	TObjectPtr<AGridManager> GridManager;

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	TObjectPtr<UPuzzleManager> PuzzleManager;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle")
	TSubclassOf<AGridManager> GridManagerClass;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle")
	TSubclassOf<APuzzleInputHandler> InputHandlerClass;

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	TObjectPtr<APuzzleInputHandler> InputHandler;

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	TObjectPtr<UPuzzleSaveGame> SaveGame;

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	TObjectPtr<UTrickOrTreat> TrickOrTreat;

	// --- The Trick-or-Treat packet (UTrickOrTreat): opened from its HUD button, then Treat (buy) or Trick (spin) ---
	void OpenPacket();
	// Closes the packet card; a packet that was neither bought nor spun stays for later.
	void ClosePacket();
	void ChooseTreat();
	void BuyTreat(int32 Offer);
	void ChooseTrick();
	// Called by the wheel when it stops on Segment.
	void FinishTrick(int32 Segment);
	// Riddle: the packet's third door. AnswerRiddle takes the answer shown at Position; FinishRiddle closes the card.
	void ChooseRiddle();
	void AnswerRiddle(int32 Position);
	void FinishRiddle();

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	bool bPacketOpen = false;

	// --- Flow: menu -> playing -> finished card ---
	UFUNCTION(BlueprintCallable, Category = "Puzzle")
	void ShowMenu();

	UFUNCTION(BlueprintCallable, Category = "Puzzle")
	void StartEndless();

	// --- How-to-play lessons (-lessons, PuzzleLessons.cpp): each mechanic set up on the board and played out
	// slowly, with a caption and markers, through the real rules ---
	void StartLessons();
	bool bLessonsRunning = false;

	UFUNCTION(BlueprintCallable, Category = "Puzzle")
	void Retry();

	// The menu that opens with P (or the MENU button) while playing: Take over / Resume and Main menu.
	void OpenPauseMenu();
	void ClosePauseMenu();
	void TogglePauseMenu();
	// Leaves demo mode and lets the player play the round that is on the board.
	void TakeOver();
	// Starts a fresh round with the bot playing.
	void StartDemo();
	// Picks the board size (each side 4 to 8), saves it and clears the board.
	void SetCourse(int32 Width, int32 Height);
	// The play options. Relics means combo, relics and luck together.
	void SetOptions(bool bRelics, bool bBonusTiles);

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	bool bPauseMenuOpen = false;

	// Relic buttons: Reroll fires at once, Holy Light arms tap-to-target.
	void RequestRelic(ERelic Relic);

	// Human board input (drag, tap, gamepad) is only live while actually playing.
	bool IsBoardInputEnabled() const;

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	EPuzzleFlow Flow = EPuzzleFlow::Menu;

	// Result of the last finished round, for the end card.
	bool bLastNewBest = false;

	// --- Auto-play / demo mode: the bot plays itself on a fixed cadence ---
	UFUNCTION(BlueprintCallable, Category = "Puzzle|AI")
	void ToggleAutoPlay();

	UFUNCTION(BlueprintCallable, Category = "Puzzle|AI")
	void SetAutoPlay(bool bEnabled);

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle|AI")
	bool bAutoPlayEnabled = false;

	UPROPERTY(BlueprintReadOnly, Category = "Puzzle")
	bool bGameOver = false;

	// Slow enough to follow each move: pieces take ~0.5s to fly in and clears ~1s to play out.
	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|AI")
	float BotMoveInterval = 1.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|AI")
	float BotRestartDelay = 3.5f;

	// --- Feedback: sounds, music and volumes ---
	// Defaults to the synthesized SFX in /Game/Audio; override in a Blueprint subclass to swap in real assets.
	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> PlaceSound;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> ClearSound;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> GameOverSound;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> HolySound;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> RelicSound;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> ComboLostSound;

	// Soundtrack playlist: Gregorian chant (played twice), then the organ piece, crossfaded.
	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> MusicSound;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	TObjectPtr<USoundBase> OrganMusicSound;

	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	float MusicVolume = 0.7f;

	// Scales the sound effects the game mode plays, so the music stays in front. The cathedral's
	// thunder and candle-flicker sounds set their own volumes (AGothicEnvironment).
	UPROPERTY(EditDefaultsOnly, Category = "Puzzle|Feedback")
	float SfxVolume = 0.8f;

	UPuzzleHUDWidget* GetUI() const;

protected:
	void HandlePiecePlaced();
	void HandleCleared(const FPuzzleClearEvent& Event);
	void HandleComboBroken(int32 LostCombo);
	void HandleRelicGained(ERelic Relic);
	void HandleBonusSpawned(FIntPoint Cell);
	void HandleFinished();
	void HandlePacketArrived();
	// The bot opens the packet on its own: treat, trick or riddle (in turn, or -treatchoice=treat|trick|riddle).
	void BotOpenPacket();
	int32 BotPackets = 0;
	// The bot's riddles are never saved (like its scores), so they have their own seen list.
	TArray<int32> BotSeenRiddles;

	void ReframeCamera();
	void PlayNextTrack();

	void StartRound();
	void Later(float Delay, TFunction<void()> Callback);

	// The lessons are a list of steps; each does its part and returns how long to hold before the next.
	TArray<TFunction<float()>> LessonSteps;
	int32 LessonStepIndex = 0;
	void RunLessonStep();
	void BuildLessons();

	void BotTick();
	void Shake(float Strength) const;
	void Haptic(float Intensity, float Duration) const;
	void PlaySfx(USoundBase* Sound, float Volume = 1.f, float Pitch = 1.f) const;
	// Stereo: the sound comes from the side of the screen where Where (a board location) is, left to right.
	void PlaySfxAt(USoundBase* Sound, const FVector& Where, float Volume = 1.f, float Pitch = 1.f) const;
	// Pans without fading with distance: only the direction from the listener matters.
	UPROPERTY()
	TObjectPtr<class USoundAttenuation> SfxPanning;

	// -recordaudio=N: captures the game's audio mix to Saved/Recording/demo_audio.wav for N seconds, then quits.
	void StartAudioRecording(float Seconds);
	// -captureframes=Dir: saves every rendered frame, UI included, as Dir/f_000000.png and on. Run with -benchmark -fps=30
	// -DeterministicAudio: game time then steps 1/30 s per frame however slowly each renders, and -recordaudio's mix
	// follows game time, so a video can be rendered offline at a quality the GPU could not hold live.
	void StartFrameCapture(const FString& Dir);
	// Under -DeterministicAudio the engine's output recording is unavailable, so -recordaudio listens to the main
	// submix itself and writes the same WAV.
	TSharedPtr<ISubmixBufferListener, ESPMode::ThreadSafe> MixCapture;
	FTSTicker::FDelegateHandle FrameCaptureTicker;
	int32 CapturedFrames = 0;

	UPROPERTY()
	TObjectPtr<UPuzzleBotPlayer> BotPlayer;

	UPROPERTY()
	TObjectPtr<class UAudioComponent> MusicComponent;

	UPROPERTY()
	TObjectPtr<class AGothicEnvironment> Environment;

	int32 MusicTrackIndex = 0;
	FTimerHandle MusicTimerHandle;

	FTimerHandle BotTimerHandle;
	// Every delayed callback of the current round, cleared when a new round starts.
	TArray<FTimerHandle> RoundTimers;
};
