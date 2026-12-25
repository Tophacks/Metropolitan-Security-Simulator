// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MetroCityActor.generated.h"

namespace metrobridge { class City; }
class UInstancedStaticMeshComponent;
class USkeletalMeshComponent;
class UStaticMesh;

/** Something a camera can follow. */
struct FMetroSubject
{
	int64 Key = 0;
	FVector Location = FVector::ZeroVector;
	float Yaw = 0;
	bool bPerson = false;
	int32 Agency = -1;
};

/** Shows the city: buildings, roads, vehicles and worksites as instances, and the nearest people as animated characters. */
UCLASS()
class METROSIM_API AMetroCityActor : public AActor
{
	GENERATED_BODY()

public:
	AMetroCityActor();

	void Build(const metrobridge::City& City);
	void Refresh(const metrobridge::City& City, float DeltaTime, float Speed);

	const TArray<FMetroSubject>& GetSubjects() const { return Subjects; }
	const TArray<FMetroSubject>& GetHeadquarters() const { return Headquarters; }
	FBox GetBounds() const { return Bounds; }

private:
	UInstancedStaticMeshComponent* Instances(const FString& Asset, const TCHAR* Category, bool bMoves);
	UStaticMesh* FindMesh(const FString& Asset, const TCHAR* Category) const;
	void SetInstances(TMap<FString, TArray<FTransform>>& Wanted, const TCHAR* Prefix);
	void ShowPeople(const metrobridge::City& City, const FVector& Eye, float Speed);

	UPROPERTY()
	TMap<FString, TObjectPtr<UInstancedStaticMeshComponent>> Components;
	UPROPERTY()
	TArray<TObjectPtr<USkeletalMeshComponent>> PeoplePool;
	UPROPERTY()
	TMap<int64, TObjectPtr<USkeletalMeshComponent>> People;
	TArray<FMetroSubject> Subjects, Headquarters;
	FBox Bounds = FBox(ForceInit);
	float WorksiteTimer = 0;
};
