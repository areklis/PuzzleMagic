// How-to-play lessons (-lessons): every mechanic set up on a 5x5 board and played out slowly, through the real
// rules (so the clears, scores, sounds and popups are the game's own), with a caption beside the board and
// labels over the cells that matter. Board coordinates: X 0-4 left to right, Y 0-4 bottom to top.

#include "PuzzleGameMode.h"
#include "GridManager.h"
#include "PuzzleManager.h"
#include "PuzzleHUDWidget.h"
#include "TrickOrTreat.h"
#include "PieceLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace PuzzleLessons
{
	constexpr int32 Count = 10;
	inline int32 Lesson10Step = 0;   // index of lesson 10's first step: -lessonfrom=10 starts there (a recording of just that lesson)
	constexpr int32 BoardSide = 5;
	const FLinearColor StartColor(0.45f, 1.f, 0.45f);
	const FLinearColor EndColor(1.f, 0.62f, 0.2f);
	const FLinearColor NoteColor(1.f, 0.9f, 0.55f);

	// A piece from cell offsets and their hands.
	FPuzzlePieceShape Piece(EPuzzleTileColor Color, std::initializer_list<FIntPoint> Cells, std::initializer_list<EPuzzleDir> Dirs)
	{
		FPuzzlePieceShape Shape;
		Shape.Color = Color;
		Shape.Cells = Cells;
		Shape.Dirs = Dirs;
		return Shape;
	}

	FPuzzlePieceShape Row(EPuzzleTileColor Color, int32 Length, EPuzzleDir Dir)
	{
		FPuzzlePieceShape Shape;
		Shape.Color = Color;
		for (int32 Index = 0; Index < Length; ++Index)
		{
			Shape.Cells.Add(FIntPoint(Index, 0));
			Shape.Dirs.Add(Dir);
		}
		return Shape;
	}
}

void APuzzleGameMode::StartLessons()
{
	using namespace PuzzleLessons;
	if (!GridManager || !PuzzleManager)
	{
		return;
	}
	bLessonsRunning = true;
	GridManager->bAutoRefillTray = false;
	PuzzleManager->bLessonMode = true;
	PuzzleManager->SetExtrasEnabled(true);
	PuzzleManager->SetBonusTilesEnabled(true);
	GridManager->SetGridSize(BoardSide, BoardSide);
	ReframeCamera();
	StartEndless();

	BuildLessons();
	LessonStepIndex = 0;
	int32 FromLesson = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("lessonfrom="), FromLesson) && FromLesson >= 10)
	{
	LessonStepIndex = PuzzleLessons::Lesson10Step;
	}
	// -lessonstart=S: wait S seconds before the first lesson (a recording lets the shaders warm up first).
	float StartDelay = 1.5f;
	FParse::Value(FCommandLine::Get(), TEXT("lessonstart="), StartDelay);
	Later(StartDelay, [this]()
	{
		UE_LOG(LogTemp, Display, TEXT("PuzzleLessons: first lesson frame=%d"), CapturedFrames);
		RunLessonStep();
	});
}

void APuzzleGameMode::RunLessonStep()
{
	if (!bLessonsRunning || !LessonSteps.IsValidIndex(LessonStepIndex))
	{
		return;
	}
	// -lessonpace=X stretches every hold (default 1.35: slow enough to read each caption twice).
	static const float Pace = []() { float Value = 1.35f; FParse::Value(FCommandLine::Get(), TEXT("lessonpace="), Value); return FMath::Clamp(Value, 0.25f, 4.f); }();
	const float Hold = LessonSteps[LessonStepIndex++]();
	if (Hold >= 0.f)
	{
		Later(Hold * Pace, [this]() { RunLessonStep(); });
	}
}

void APuzzleGameMode::BuildLessons()
{
	using namespace PuzzleLessons;
	LessonSteps.Reset();

	// Every caption and marker is logged with the frame it appears on (the -captureframes frame counter), so a video
	// maker can draw its own captions from the log. -nocaption leaves the in-game caption panel out of the frames.
	auto Caption = [this](int32 Number, const TCHAR* Title, const TCHAR* Body)
	{
		UE_LOG(LogTemp, Display, TEXT("PuzzleCaption|%d|%d|%d|%s|%s"), CapturedFrames, Number, Count, Title, *FString(Body).Replace(TEXT("\n"), TEXT(" ")));
		UE_LOG(LogTemp, Display, TEXT("PuzzleCapT|%d|%.3f"), Number, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0);
		static const bool bNoCaption = FParse::Param(FCommandLine::Get(), TEXT("nocaption"));
		if (UPuzzleHUDWidget* UI = GetUI(); UI && !bNoCaption)
		{
			UI->ShowLessonCaption(Number, Count, Title, Body);
		}
	};
	auto Mark = [this](int32 X, int32 Y, const TCHAR* Label, const FLinearColor& Color, float Life)
	{
		UE_LOG(LogTemp, Display, TEXT("PuzzleMark|%d|%d|%d|%s|%.2f"), CapturedFrames, X, Y, Label, Life);
		if (UPuzzleHUDWidget* UI = GetUI())
		{
			UI->ShowLessonMarker(GridManager->GetWorldLocationForCell(X, Y) + FVector(0.f, 0.f, 75.f), Label, Color, Life);
		}
	};
	// A clean board and an empty tray.
	auto Reset = [this]()
	{
		GridManager->HideGhostPreview();
		GridManager->HideAreaTarget();
		GridManager->InitBoard();
	};
	// A single tile already on the board.
	auto Tile = [this](int32 X, int32 Y, EPuzzleDir Dir, EPuzzleTileColor Color)
	{
		GridManager->PlacePieceAt(Piece(Color, { FIntPoint(0, 0) }, { Dir }), X, Y);
	};
	// The tray holds exactly these pieces (slot 0 first); the other slots stay empty.
	auto Tray = [this](const TArray<FPuzzlePieceShape>& Pieces)
	{
		for (int32 Slot = 0; Slot < AGridManager::SlotCount; ++Slot)
		{
			GridManager->TraySlotUsed[Slot] = !Pieces.IsValidIndex(Slot);
			if (Pieces.IsValidIndex(Slot))
			{
				GridManager->Tray[Slot] = Pieces[Slot];
			}
		}
		GridManager->RefreshTrayVisuals();
	};
	auto Ghost = [this](int32 Slot, int32 X, int32 Y)
	{
		GridManager->ShowGhostPreview(GridManager->Tray[Slot], X, Y, true);
	};
	auto Place = [this](int32 Slot, int32 X, int32 Y)
	{
		GridManager->HideGhostPreview();
		PuzzleManager->TryPlacePiece(Slot, X, Y);
	};
	auto Step = [this](TFunction<float()> Fn) { LessonSteps.Add(MoveTemp(Fn)); };

	using D = EPuzzleDir;
	using C = EPuzzleTileColor;

	// 1. Placing a piece.
	Step([=, this]() {
		Reset();
		Tray({ Row(C::Purple, 2, D::Right) });
		Caption(1, TEXT("Place a piece"), TEXT("Drag a piece from the tray below onto the board. A ghost shows where it will land."));
		return 4.f; });
	Step([=, this]() { Ghost(0, 1, 2); return 3.f; });
	Step([=, this]() {
		Place(0, 1, 2);
		Caption(1, TEXT("Place a piece"), TEXT("It stays where you drop it. Placing a piece scores nothing on its own: points come from ROUTES."));
		return 5.f; });

	// 2. Skeleton hands.
	Step([=, this]() {
		Caption(2, TEXT("Skeleton hands"), TEXT("Every tile carries a skeleton hand pointing up, right, down or left. A piece comes with its hands set: it can never be turned."));
		Mark(1, 2, TEXT("POINTING RIGHT"), NoteColor, 5.5f);
		Tray({ Piece(C::Red, { FIntPoint(0, 0) }, { D::Up }), Piece(C::Ash, { FIntPoint(0, 0), FIntPoint(0, 1) }, { D::Down, D::Down }), Piece(C::Black, { FIntPoint(0, 0) }, { D::Left }) });
		return 7.f; });

	// 3. Starters and enders.
	Step([=, this]() {
		Reset();
		Tile(0, 2, D::Right, C::Purple);
		Tile(4, 2, D::Right, C::Purple);
		Caption(3, TEXT("Start and end"), TEXT("A tile on the edge pointing straight away from its side STARTS a route. A tile on the edge pointing straight out of the board ENDS one."));
		Mark(0, 2, TEXT("START"), StartColor, 6.5f);
		Mark(4, 2, TEXT("END"), EndColor, 6.5f);
		return 7.5f; });

	// 4. Completing a route.
	Step([=, this]() {
		Tray({ Row(C::Purple, 3, D::Right) });
		Caption(4, TEXT("Build a route"), TEXT("Fill the gap so that every hand points into the next tile, all the way from the starter to the ender."));
		return 4.5f; });
	Step([=, this]() { Ghost(0, 1, 2); return 3.f; });
	Step([=, this]() {
		Place(0, 1, 2);
		Caption(4, TEXT("Build a route"), TEXT("The whole ROUTE breaks apart and scores: 10 for the route, plus 2 for each of its 5 tiles. Several routes can clear at once."));
		return 6.f; });

	// 5. A route that turns.
	Step([=, this]() {
		Reset();
		Tile(0, 1, D::Right, C::Red);
		Tile(2, 3, D::Up, C::Red);
		Tile(2, 4, D::Up, C::Red);
		Tray({ Piece(C::Red, { FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(1, 1) }, { D::Right, D::Up, D::Up }) });
		Caption(5, TEXT("Turn a corner"), TEXT("A route may turn, and leave through a side next to the one it started from: here in at the left, out at the top."));
		Mark(0, 1, TEXT("START"), StartColor, 5.f);
		Mark(2, 4, TEXT("END"), EndColor, 5.f);
		return 5.5f; });
	Step([=, this]() { Ghost(0, 1, 1); return 3.f; });
	Step([=, this]() { Place(0, 1, 1); return 4.5f; });

	// 6. A closed circuit.
	Step([=, this]() {
		Reset();
		Tile(0, 1, D::Right, C::Ash);
		Tile(0, 2, D::Left, C::Ash);
		Tray({ Piece(C::Ash, { FIntPoint(0, 0), FIntPoint(0, 1) }, { D::Up, D::Left }) });
		Caption(6, TEXT("Circuits"), TEXT("A chain that comes back out through the same side it started from is a closed CIRCUIT."));
		Mark(0, 1, TEXT("IN"), StartColor, 5.f);
		Mark(0, 2, TEXT("OUT"), EndColor, 5.f);
		return 5.5f; });
	Step([=, this]() { Ghost(0, 1, 1); return 3.f; });
	Step([=, this]() {
		Place(0, 1, 1);
		Caption(6, TEXT("Circuits"), TEXT("It breaks apart, but scores nothing, and it costs one step of your combo."));
		return 5.f; });

	// 7. HOLD.
	Step([=, this]() {
		Reset();
		Tray({ Piece(C::Black, { FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(0, 1), FIntPoint(1, 1) }, { D::Up, D::Left, D::Down, D::Right }), Row(C::Purple, 1, D::Right) });
		Caption(7, TEXT("Hold"), TEXT("Not the right piece yet? Drop it on HOLD, the fourth slot, and keep it for later. HOLD keeps one piece."));
		return 4.5f; });
	Step([=, this]() { PuzzleManager->ParkPiece(0); return 4.5f; });

	// 8. Bonus tiles: a pumpkin, then a pair of potions.
	Step([=, this]() {
		Reset();
		GridManager->PlaceBonusAt(EPuzzleBonus::Basic, 2, 2);
		Tray({ Row(C::Red, 2, D::Left) });
		Caption(8, TEXT("Bonus tiles"), TEXT("As your score grows, tiles with no hand drop in. Join a PUMPKIN to any side with a chain of hands and it bursts: 25 points."));
		Mark(2, 2, TEXT("PUMPKIN"), EndColor, 5.f);
		return 5.5f; });
	Step([=, this]() { Ghost(0, 0, 2); return 3.f; });
	Step([=, this]() { Place(0, 0, 2); return 4.5f; });
	Step([=, this]() {
		Reset();
		GridManager->PlaceBonusAt(EPuzzleBonus::Outgoing, 1, 3);
		GridManager->PlaceBonusAt(EPuzzleBonus::Incoming, 3, 3);
		Tray({ Row(C::Purple, 1, D::Right) });
		Caption(8, TEXT("Bonus tiles"), TEXT("A full POTION pours a chain out, an empty one takes a chain in. Link the full one to the empty one: 100 points."));
		Mark(1, 3, TEXT("FULL"), NoteColor, 5.f);
		Mark(3, 3, TEXT("EMPTY"), NoteColor, 5.f);
		return 5.5f; });
	Step([=, this]() { Ghost(0, 2, 3); return 3.f; });
	Step([=, this]() { Place(0, 2, 3); return 5.f; });

	// 9. Combo, relics and luck.
	Step([=, this]() {
		Reset();
		Tile(0, 1, D::Right, C::Purple);
		Tile(4, 1, D::Right, C::Purple);
		Tile(0, 3, D::Right, C::Red);
		Tile(4, 3, D::Right, C::Red);
		Tray({ Row(C::Purple, 3, D::Right), Row(C::Red, 3, D::Right) });
		Caption(9, TEXT("Combos"), TEXT("Clear routes on moves in a row to build a COMBO: it multiplies your route points, and every step gathers +6 LUCK."));
		return 5.f; });
	Step([=, this]() { Place(0, 1, 1); return 3.5f; });
	Step([=, this]() { Place(1, 1, 3); return 4.5f; });
	Step([=, this]() {
		Reset();
		Tile(1, 1, D::Up, C::Black);
		Tile(2, 1, D::Left, C::Ash);
		Tile(3, 1, D::Down, C::Red);
		Tile(1, 2, D::Right, C::Purple);
		Tile(3, 2, D::Left, C::Black);
		Tile(1, 3, D::Down, C::Ash);
		Tile(2, 3, D::Right, C::Red);
		Tile(3, 3, D::Up, C::Purple);
		PuzzleManager->GrantRelic(ERelic::HolyLight);
		Caption(9, TEXT("Relics"), TEXT("Every 3 combo steps earns a RELIC. HOLY LIGHT purges a 3x3 area of the board, for 20 luck."));
		return 5.f; });
	Step([=, this]() { GridManager->ShowAreaTarget(2, 2); return 2.5f; });
	Step([=, this]() {
		GridManager->HideAreaTarget();
		PuzzleManager->UseHolyLight(2, 2);
		return 4.f; });
	Step([=, this]() {
		Tray({ Row(C::Black, 4, D::Up), Piece(C::Ash, { FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(0, 1), FIntPoint(1, 1) }, { D::Down, D::Down, D::Down, D::Down }), Row(C::Red, 3, D::Left) });
		Caption(9, TEXT("Relics"), TEXT("REROLL swaps the whole tray for fresh pieces, for 12 luck. Luck lights the candles: let it run out, and the dark wakes."));
		return 4.5f; });
	Step([=, this]() { PuzzleManager->UseReroll(); return 5.f; });

	// 10. The Trick-or-Treat packet: the treat shop, a riddle, the wheel.
	Lesson10Step = LessonSteps.Num();
	// Trick or Treat packets exist only where UTrickOrTreat::IsEnabled() (not in Shipping): there lesson 10 is just the closing "Your turn" caption.
	if (UTrickOrTreat::IsEnabled())
	{
		Step([=, this]() {
			Reset();
			Tray({ Row(C::Purple, 2, D::Right) });
			if (TrickOrTreat)
			{
				TrickOrTreat->ForceArrival();
			}
			if (UPuzzleHUDWidget* UI = GetUI())
			{
				UI->ShowPacketArrived();
			}
			Caption(10, TEXT("Trick or Treat"), TEXT("Every 300 points someone knocks at the door. Open the packet and pick one of three doors."));
			return 4.f; });
		Step([=, this]() { OpenPacket(); return 4.5f; });
		Step([=, this]() {
			ChooseTreat();
			Caption(10, TEXT("Treat"), TEXT("TREAT: buy a single treat or a Halloween bundle: luck, a tile, a relic. This is a test store: no money is taken."));
			return 5.5f; });
		Step([=, this]() {
			OpenPacket();
			Caption(10, TEXT("Riddle"), TEXT("RIDDLE: answer a question on dark folklore, Halloween or Mardi Gras. Right: +20 luck. Wrong: you only hear the tale."));
			return 3.f; });
		Step([=, this]() {
			if (TrickOrTreat)
			{
				TrickOrTreat->ForceArrival();
			}
			OpenPacket();
			Caption(10, TEXT("Trick"), TEXT("TRICK: spin the wheel of fortunes for free. Half of them help you, half of them hurt."));
			return 3.5f; });
		Step([=, this]() { ChooseTrick(); return 7.5f; });
	}

	// The end: a fresh board.
	Step([=, this]() {
		Reset();
		Caption(10, TEXT("Your turn"), TEXT("Now you know the rite. The round ends when no piece fits. Keep your luck, and good hunting in the dark..."));
		return 6.f; });
	// The last caption stays up (and lesson mode on, so no "no room" hint shows over it).
	Step([=, this]() {
		UE_LOG(LogTemp, Display, TEXT("PuzzleLessons: done frame=%d"), CapturedFrames);
		return -1.f; });
}
