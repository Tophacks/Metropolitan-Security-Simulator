// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpectatorPawn.h"
#include "MetroObserverPawn.generated.h"

UENUM(BlueprintType)
enum class EMetroCamera : uint8
{
	Free,
	Street,
	Vehicle,
	Person,
	Headquarters,
	Aerial
};

/**
 * The player's eyes. Keys 1 to 6 choose a camera, N moves to the next subject, P pauses, and comma and period change the speed.
 * Free and Street use the engine's spectator movement (WASD, Q, E and the mouse).
 */
UCLASS()
class METROSIM_API AMetroObserverPawn : public ASpectatorPawn
{
	GENERATED_BODY()

public:
	AMetroObserverPawn();
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "Metro")
	void SetCamera(EMetroCamera NewCamera);
	UFUNCTION(BlueprintCallable, Category = "Metro")
	void NextSubject();

private:
	void UseFree() { SetCamera(EMetroCamera::Free); }
	void UseStreet() { SetCamera(EMetroCamera::Street); }
	void UseVehicle() { SetCamera(EMetroCamera::Vehicle); }
	void UsePerson() { SetCamera(EMetroCamera::Person); }
	void UseHeadquarters() { SetCamera(EMetroCamera::Headquarters); }
	void UseAerial() { SetCamera(EMetroCamera::Aerial); }
	void TogglePause();
	void Faster() { StepSpeed(1); }
	void Slower() { StepSpeed(-1); }
	void StepSpeed(int32 Direction);
	void LookFrom(const FVector& Eye, const FVector& Target, float Rate);

	EMetroCamera Camera = EMetroCamera::Aerial;
	int64 Following = -1;
	int32 HeadquartersIndex = 0;
	float Orbit = 0;
	float SpeedBeforePause = 1;
};
