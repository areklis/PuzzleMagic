#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "PuzzleSaveGame.generated.h"

// A phone or tablet starts in portrait on a fresh install (the Play options button still switches to landscape and the choice is saved);
// a PC has no orientation.
#if PLATFORM_ANDROID || PLATFORM_IOS
#define PUZZLE_PORTRAIT_DEFAULT true
#else
#define PUZZLE_PORTRAIT_DEFAULT false
#endif

UCLASS()
class WYRDHANDS_API UPuzzleSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* SlotName = TEXT("PuzzleProgress");

	UPROPERTY()
	int32 BestScore = 0;

	// The Halloween event's riddles already asked (indices into PuzzleRiddles()), so none comes back until the whole pool has been.
	UPROPERTY()
	TArray<int32> SeenRiddles;

	// The Halloween event: the days (UHalloweenEvent::TodayNumber) on which its success of the day was won (one per day), the
	// Theme option (0 Auto, 1 Desk, 2 Halloween) and whether five such days have unlocked the Halloween theme.
	UPROPERTY()
	TArray<int32> EventSuccessDays;

	UPROPERTY()
	uint8 ThemeMode = 2;   // Halloween is the permanent default look (the event window still drives AUTO)

	UPROPERTY()
	bool bHalloweenUnlocked = true;

	// The demo build keeps a best score for each of its two modes (BestScore is the one of the mode being played).
	UPROPERTY()
	int32 DemoBest1 = 0;

	UPROPERTY()
	int32 DemoBest2 = 0;

	// The course (board size) and the play options picked in the menus.
	UPROPERTY()
	int32 CourseWidth = 8;

	UPROPERTY()
	int32 CourseHeight = 8;

	UPROPERTY()
	bool bOptionRelics = true;

	UPROPERTY()
	bool bOptionBonusTiles = false;

	// Volume sliders in the options card (0 to 1).
	UPROPERTY()
	float MusicVolume = 0.7f;

	UPROPERTY()
	float SfxVolume = 0.8f;

	// The MUTE button on the play screen.
	UPROPERTY()
	bool bMuted = false;

	// Options card: Graphics Low (the lightweight scene) on a PC, and the window mode the player chose
	// (-1 not chosen yet: the engine's own setting stays; 0 windowed, 1 fullscreen).
	UPROPERTY()
	bool bLowGraphics = false;

	UPROPERTY()
	int32 DisplayMode = -1;

	// The theme (EPuzzleTheme as a number: 0 Desk, 1 Halloween, 2 Classic), chosen in Play options.
	UPROPERTY()
	uint8 Theme = 0;

	// Phones and tablets: hold the screen upright (portrait, the default on a fresh install) or sideways (landscape).
	UPROPERTY()
	bool bPortrait = PUZZLE_PORTRAIT_DEFAULT;

	// Arcade and tutorial: how many steps of the campaign are beaten in a row.
	UPROPERTY()
	int32 ArcadeProgress = 0;

	UPROPERTY()
	int32 TutorialProgress = 0;

	// The pilot ladder (Night Walk, 12 levels): levels beaten in a row, and the switch that shows it (PuzzlePilot 0|1, or -pilot).
	UPROPERTY()
	int32 PilotProgress = 0;

	UPROPERTY()
	bool bPilotLadder = false;

	// The "How to play" pages open by themselves on the very first launch only.
	UPROPERTY()
	bool bSeenTutorial = false;

	// The best score of each board (key = width * 10 + height, so 66 is 6x6). BestScore above always holds the best of the
	// board in play, so everything that reads it shows that board's record. A save made before this existed has one shared
	// BestScore: it is handed to the board that was selected when the game first loaded it.
	UPROPERTY()
	TMap<int32, int32> BestByBoard;

	// The Stats card: finished games, the longest route (tiles) and all routes cleared, over PLAY games (not the bot, the
	// campaigns or the demo).
	UPROPERTY()
	int32 GamesPlayed = 0;

	UPROPERTY()
	int32 LongestRoute = 0;

	UPROPERTY()
	int32 RoutesCleared = 0;


	// Set once the release defaults (relics on, Halloween theme) have been applied to this save; an older save without it gets them once.
	UPROPERTY()
	bool bDefaultsV2Applied = false;

	static UPuzzleSaveGame* LoadOrCreate();
	void Save();
};
