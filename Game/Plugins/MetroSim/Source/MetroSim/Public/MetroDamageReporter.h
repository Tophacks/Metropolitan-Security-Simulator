// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MetroDamageReporter.generated.h"

struct FChaosBreakEvent;

/**
 * Add to an actor with a Geometry Collection. It measures how much of the object breaks off and, once the pieces settle, reports one
 * severity and the place to the simulation, which then runs its inspection, contract and repair. Physics decides how the object breaks; the
 * simulation decides what that means. The report is recorded as a command, so replays do not need the physics again.
 */
UCLASS(ClassGroup = Metro, meta = (BlueprintSpawnableComponent))
class METROSIM_API UMetroDamageReporter : public UActorComponent
{
	GENERATED_BODY()

public:
	UMetroDamageReporter();

	/** 0 road, 1 building, 2 vehicle, 3 street furniture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Metro")
	int32 TargetKind = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Metro")
	int32 TargetId = 0;
	/** Seconds without a new break before the damage is reported. */
	UPROPERTY(EditAnywhere, Category = "Metro")
	float SettleSeconds = 1.5f;

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void OnBreak(const FChaosBreakEvent& Event);
	void Report();

	double WholeVolume = 0, BrokenVolume = 0;
	FVector Centre = FVector::ZeroVector; // of the pieces that broke off, weighted by volume
	FTimerHandle Timer;
};
