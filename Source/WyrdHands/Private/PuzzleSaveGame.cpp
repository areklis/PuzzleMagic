#include "PuzzleSaveGame.h"
#include "Kismet/GameplayStatics.h"

UPuzzleSaveGame* UPuzzleSaveGame::LoadOrCreate()
{
	if (UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		if (UPuzzleSaveGame* Loaded = Cast<UPuzzleSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0)))
		{
			if (!Loaded->bDefaultsV2Applied)
			{
				// One-time migration: relics on and the Halloween theme as the default look (the options can still turn them off).
				Loaded->bOptionRelics = true;
				Loaded->ThemeMode = 2;
				Loaded->bHalloweenUnlocked = true;
				Loaded->bDefaultsV2Applied = true;
				Loaded->Save();
			}
			return Loaded;
		}
	}
	UPuzzleSaveGame* Fresh = Cast<UPuzzleSaveGame>(UGameplayStatics::CreateSaveGameObject(UPuzzleSaveGame::StaticClass()));
	if (Fresh)
	{
		Fresh->bDefaultsV2Applied = true;
	}
	return Fresh;
}

void UPuzzleSaveGame::Save()
{
	UGameplayStatics::SaveGameToSlot(this, SlotName, 0);
}
