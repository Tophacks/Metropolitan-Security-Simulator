// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MetroSimSubsystem.generated.h"

namespace metrobridge { class City; }
class AMetroCityActor;

/** Owns the simulation, keeps its clock and spawns the actor that shows it. The simulation never waits for the player. */
UCLASS()
class METROSIM_API UMetroSimSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UMetroSimSubsystem();
	virtual ~UMetroSimSubsystem() override;

	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Simulated seconds per real second; 0 pauses. 60 is one hour per minute. */
	UFUNCTION(BlueprintCallable, Category = "Metro")
	void SetSpeed(float SecondsPerSecond);
	UFUNCTION(BlueprintPure, Category = "Metro")
	float GetSpeed() const { return Speed; }
	UFUNCTION(BlueprintPure, Category = "Metro")
	FString GetClock() const;

	/** Everything the command centre shows, as JSON (the same document the browser dashboard reads). */
	UFUNCTION(BlueprintCallable, Category = "Metro")
	FString GetStateJson() const;
	UFUNCTION(BlueprintCallable, Category = "Metro")
	FString GetMapJson() const;

	/** Issues an order such as "set_policy". Returns an empty string, or why it was refused. */
	UFUNCTION(BlueprintCallable, Category = "Metro")
	FString IssueCommand(const FString& Name, int32 A, int32 B, int32 C, float X);

	/** Turns the outcome of a physics event into lasting damage. Kind: 0 road, 1 building, 2 vehicle, 3 street furniture. Severity: 0 to 1. */
	UFUNCTION(BlueprintCallable, Category = "Metro")
	FString ReportPhysicalDamage(int32 TargetKind, int32 TargetId, float Severity, FVector Location);

	/** Reports a blow at a place in the level. The simulation works out which windows, wall sections or slabs it breaks. */
	UFUNCTION(BlueprintCallable, Category = "Metro")
	FString ReportImpact(int32 TargetKind, int32 TargetId, FVector Location, float Impulse);

	/** Damage, debris, fire, smoke and worksites around a place, as JSON. The browser observer draws the same document. */
	UFUNCTION(BlueprintCallable, Category = "Metro")
	FString GetSitesJson(FVector Location) const;

	UFUNCTION(BlueprintCallable, Category = "Metro")
	bool SaveCity(const FString& SlotName) const;
	UFUNCTION(BlueprintCallable, Category = "Metro")
	bool LoadCity(const FString& SlotName);

	/** Null until a scenario has been loaded. */
	metrobridge::City* GetCity() const { return City.Get(); }

private:
	// A shared pointer, because its deleter is captured where the type is complete and generated code never sees that type.
	TSharedPtr<metrobridge::City> City;
	UPROPERTY()
	TObjectPtr<AMetroCityActor> CityActor;
	float Speed = 1.0f;
};
