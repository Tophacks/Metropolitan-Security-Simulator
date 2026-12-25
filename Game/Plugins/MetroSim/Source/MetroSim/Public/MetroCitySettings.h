// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MetroCitySettings.generated.h"

/** Project Settings > Game > Metro City. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Metro City"))
class METROSIM_API UMetroCitySettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Scenario, relative to the project folder. incident_types.json must be next to it. */
	UPROPERTY(Config, EditAnywhere, Category = "Simulation")
	FString ScenarioFile = TEXT("../Simulation/Data/prototype_district.json");

	UPROPERTY(Config, EditAnywhere, Category = "Simulation")
	int32 Seed = 7;

	/** Simulated seconds per real second when the game starts. */
	UPROPERTY(Config, EditAnywhere, Category = "Simulation", meta = (ClampMin = 0))
	float InitialSpeed = 1.0f;

	/** Folder that Game/Scripts/import_assets.py fills. Missing meshes are drawn as boxes. */
	UPROPERTY(Config, EditAnywhere, Category = "Presentation")
	FString AssetRoot = TEXT("/Game/City");

	/** The most animated people shown at once. */
	UPROPERTY(Config, EditAnywhere, Category = "Presentation", meta = (ClampMin = 0))
	int32 MaxPeople = 60;
};
