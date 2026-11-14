#pragma once

#include "CoreMinimal.h"

// Player ranks and per-board medals (full game only). Pure functions of the saved stats, so nothing is stored.
namespace PuzzleRank
{
	// Rank points = RoutesCleared + 5 * GamesPlayed. Routes reward skill, the games term rewards coming back.
	inline int32 Points(int32 RoutesCleared, int32 GamesPlayed)
	{
		return FMath::Max(0, RoutesCleared) + 5 * FMath::Max(0, GamesPlayed);
	}

	constexpr int32 RankCount = 6;
	// Points at which each rank starts: Initiate, Gravedigger, Keeper of Hands, Hand-Reader, Wyrd Walker, Archwyrd.
	constexpr int32 Thresholds[RankCount] = { 0, 25, 100, 300, 800, 2000 };
	// Reaching this rank (Hand-Reader) also unlocks the Halloween look.
	constexpr int32 HalloweenRank = 3;

	inline const TCHAR* Name(int32 Rank)
	{
		static const TCHAR* const Names[RankCount] = { TEXT("Initiate"), TEXT("Gravedigger"), TEXT("Keeper of Hands"), TEXT("Hand-Reader"), TEXT("Wyrd Walker"), TEXT("Archwyrd") };
		return Names[FMath::Clamp(Rank, 0, RankCount - 1)];
	}

	inline int32 RankOf(int32 Points)
	{
		int32 Rank = 0;
		while (Rank + 1 < RankCount && Points >= Thresholds[Rank + 1])
		{
			++Rank;
		}
		return Rank;
	}

	// Points still needed for the next rank, or 0 at the top rank.
	inline int32 PointsToNext(int32 Points)
	{
		const int32 Rank = RankOf(Points);
		return Rank + 1 < RankCount ? Thresholds[Rank + 1] - Points : 0;
	}

	// Medal thresholds on a board's best score. Placeholders, the same for every board size: tune them with the balance bot.
	constexpr int32 BronzeScore = 100;
	constexpr int32 SilverScore = 250;
	constexpr int32 GoldScore = 500;

	// Empty for no medal.
	inline const TCHAR* Medal(int32 Best)
	{
		return Best >= GoldScore ? TEXT("Gold") : Best >= SilverScore ? TEXT("Silver") : Best >= BronzeScore ? TEXT("Bronze") : TEXT("");
	}
}
