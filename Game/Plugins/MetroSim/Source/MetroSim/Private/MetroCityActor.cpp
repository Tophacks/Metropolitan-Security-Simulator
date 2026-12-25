// SPDX-License-Identifier: Apache-2.0
#include "MetroCityActor.h"

#include "Animation/AnimSequence.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "MetroCity.h"
#include "MetroCitySettings.h"

namespace
{
	constexpr double Metre = 100.0;
	constexpr double GroundHeight = 10.0;

	FString Name(const std::string& Text) { return FString(UTF8_TO_TCHAR(Text.c_str())); }
	bool IsBox(const UStaticMesh* Mesh) { return Mesh && Mesh->GetPathName().StartsWith(TEXT("/Engine/")); }

	/** Follows the lane or pavement to the right of the direction of travel; the simulation only knows the centre line. */
	FVector Beside(double X, double Y, double Heading, double Offset)
	{
		return FVector((X - FMath::Sin(Heading) * Offset) * Metre, (Y + FMath::Cos(Heading) * Offset) * Metre, GroundHeight);
	}
}

AMetroCityActor::AMetroCityActor()
{
	PrimaryActorTick.bCanEverTick = false; // the subsystem refreshes it after each simulation step
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

UStaticMesh* AMetroCityActor::FindMesh(const FString& Asset, const TCHAR* Category) const
{
	const FString Path = FString::Printf(TEXT("%s/%s/%s.%s"), *GetDefault<UMetroCitySettings>()->AssetRoot, Category, *Asset, *Asset);
	if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		return Mesh;
	}
	return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
}

UInstancedStaticMeshComponent* AMetroCityActor::Instances(const FString& Asset, const TCHAR* Category, bool bMoves)
{
	if (TObjectPtr<UInstancedStaticMeshComponent>* Existing = Components.Find(Asset))
	{
		return *Existing;
	}
	UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetStaticMesh(FindMesh(Asset, Category));
	Component->SetCollisionEnabled(bMoves ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	Component->SetupAttachment(RootComponent);
	Component->RegisterComponent();
	Components.Add(Asset, Component);
	return Component;
}

void AMetroCityActor::Build(const metrobridge::City& City)
{
	for (auto& Pair : Components)
	{
		Pair.Value->ClearInstances();
	}
	Headquarters.Reset();
	Bounds = FBox(ForceInit);
	WorksiteTimer = 0;

	UInstancedStaticMeshComponent* Asphalt = Instances(TEXT("surface_road"), TEXT("surface"), false);
	for (const metrobridge::Road& Road : City.roads())
	{
		if (Road.kind == "water")
		{
			continue;
		}
		const FVector A(Road.x1 * Metre, Road.y1 * Metre, 0), B(Road.x2 * Metre, Road.y2 * Metre, 0);
		Asphalt->AddInstance(FTransform((B - A).Rotation(), (A + B) / 2 + FVector(0, 0, GroundHeight - 10), FVector((B - A).Size() / Metre + Road.width, Road.width, 0.2)), true);
		Bounds += A;
		Bounds += B;
	}

	for (const metrobridge::Lot& Lot : City.lots())
	{
		UInstancedStaticMeshComponent* Component = Instances(Name(Lot.asset), TEXT("building"), false);
		const FBox Box = Component->GetStaticMesh()->GetBoundingBox();
		const FVector Size = Box.GetSize();
		// Entrances of the imported models face +Y.
		const float Yaw = FMath::RadiansToDegrees(Lot.front) - 90.0f;
		const bool bTurned = FMath::Abs(FMath::Cos(Lot.front)) > 0.5;
		const double Width = (bTurned ? Lot.depth : Lot.width) * Metre, Depth = (bTurned ? Lot.width : Lot.depth) * Metre;
		const double Uniform = FMath::Min(Width / Size.X, Depth / Size.Y) * 0.98;
		const bool bStretch = Lot.stretch || IsBox(Component->GetStaticMesh());
		const FVector Scale = bStretch ? FVector(Width / Size.X, Depth / Size.Y, Lot.floors * 3.6 * Metre / Size.Z) : FVector(Uniform);
		const FRotator Rotation(0, Yaw, 0);
		const FVector Pivot = Rotation.RotateVector(FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z) * Scale);
		const FVector Place(Lot.x * Metre, Lot.y * Metre, GroundHeight);
		Component->AddInstance(FTransform(Rotation, Place - Pivot, Scale), true);
		if (Lot.agency >= 0)
		{
			Headquarters.Add({Lot.id, Place, static_cast<float>(FMath::RadiansToDegrees(Lot.front)), false, Lot.agency});
		}
	}
}

void AMetroCityActor::SetInstances(TMap<FString, TArray<FTransform>>& Wanted, const TCHAR* Prefix)
{
	for (auto& Pair : Components)
	{
		if (Pair.Key.StartsWith(Prefix) && !Wanted.Contains(Pair.Key))
		{
			Wanted.Add(Pair.Key);
		}
	}
	for (auto& Pair : Wanted)
	{
		const FString Asset = Pair.Key.RightChop(FCString::Strlen(Prefix));
		UInstancedStaticMeshComponent* Component = nullptr;
		if (TObjectPtr<UInstancedStaticMeshComponent>* Existing = Components.Find(Pair.Key))
		{
			Component = *Existing;
		}
		else
		{
			Component = Instances(Pair.Key, TEXT("vehicle"), true);
			UStaticMesh* Mesh = FindMesh(Asset, TEXT("vehicle"));
			for (const TCHAR* Category : {TEXT("infrastructure"), TEXT("fracture")})
			{
				Mesh = IsBox(Mesh) ? FindMesh(Asset, Category) : Mesh;
			}
			Component->SetStaticMesh(Mesh);
		}
		TArray<FTransform>& Transforms = Pair.Value;
		if (IsBox(Component->GetStaticMesh()))
		{
			for (FTransform& Transform : Transforms)
			{
				Transform.SetScale3D(FVector(4.5, 1.8, 1.5));
				Transform.AddToTranslation(FVector(0, 0, 75));
			}
		}
		if (Component->GetInstanceCount() == Transforms.Num())
		{
			if (Transforms.Num() > 0)
			{
				Component->BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
			}
		}
		else
		{
			Component->ClearInstances();
			Component->AddInstances(Transforms, false, true);
		}
	}
}

void AMetroCityActor::Refresh(const metrobridge::City& City, float DeltaTime, float Speed)
{
	const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector Eye = Camera ? Camera->GetCameraLocation() : GetActorLocation();

	TMap<FString, TArray<FTransform>> Vehicles;
	Subjects.Reset();
	const auto Agents = City.agents(Eye.X / Metre, Eye.Y / Metre);
	for (const metrobridge::Agent& Agent : Agents)
	{
		const FVector Place = Beside(Agent.x, Agent.y, Agent.heading, Agent.person ? 6.5 : 2.2);
		const float Yaw = FMath::RadiansToDegrees(Agent.heading);
		Subjects.Add({Agent.key, Place, Yaw, Agent.person, Agent.agency});
		if (!Agent.person && Agent.fidelity < 2)
		{
			Vehicles.FindOrAdd(TEXT("v:") + Name(Agent.asset)).Add(FTransform(FRotator(0, Yaw, 0), Place));
		}
	}
	SetInstances(Vehicles, TEXT("v:"));
	ShowPeople(City, Eye, Speed);

	WorksiteTimer -= DeltaTime;
	if (WorksiteTimer <= 0)
	{
		WorksiteTimer = 2.0f;
		TMap<FString, TArray<FTransform>> Props;
		const auto Put = [&Props](const std::string& Asset, double X, double Y, double Z, const FRotator& Turn, const FVector& Scale = FVector::OneVector)
		{
			Props.FindOrAdd(TEXT("p:") + Name(Asset)).Add(FTransform(Turn, FVector(X, Y, Z) * Metre + FVector(0, 0, GroundHeight), Scale));
		};
		for (const metrobridge::Fixture& Fixture : City.fixtures())
		{
			Put(Fixture.asset, Fixture.x, Fixture.y, 0, FRotator(0, FMath::RadiansToDegrees(Fixture.heading), 0));
		}
		for (const metrobridge::Site& Site : City.sites(Eye.X / Metre, Eye.Y / Metre))
		{
			// Panels are 4 m wide, so one panel mesh scaled down serves as a piece of debris.
			for (const metrobridge::Fragment& Piece : Site.debris)
			{
				Put(Piece.asset, Piece.x, Piece.y, Piece.z, FRotator(90 + FMath::RadiansToDegrees(Piece.tilt), FMath::RadiansToDegrees(Piece.yaw), 0), FVector(1, Piece.size / 4, Piece.size / 4));
			}
			const metrobridge::Part* Worst = nullptr;
			for (const metrobridge::Part& Part : Site.parts)
			{
				Worst = !Worst || Part.body > Worst->body ? &Part : Worst;
			}
			const bool bBuilding = Site.kind == 1 && Worst;
			const double Front = bBuilding ? Worst->heading : PI / 2;
			const FVector Out(FMath::Cos(Front), FMath::Sin(Front), 0), Along(-Out.Y, Out.X, 0);
			const FVector Base = bBuilding ? FVector(Worst->x, Worst->y, 0) : FVector(Site.x, Site.y, 0);
			for (const auto& [Asset, Count] : Site.props)
			{
				if (Asset == "construction_worker")
				{
					continue; // people are drawn as characters, not instances
				}
				for (int32 i = 0; i < FMath::Min(Count, 8); ++i)
				{
					const bool bBarrier = Asset == "barrier", bScaffold = Asset == "scaffold";
					const double Side = bBarrier ? (i - Count / 2.0) * 2.6 : bScaffold ? (i - Count / 2.0) * 10.4 : 9.0 + 8.0 * i;
					const FVector Place = Base + Along * Side + Out * (bBarrier ? 6.5 : bScaffold ? 0.7 : 8.5);
					Put(Asset, Place.X, Place.Y, 0, FRotator(0, FMath::RadiansToDegrees(Front) - 90, 0));
				}
			}
		}
		SetInstances(Props, TEXT("p:"));
	}
}

void AMetroCityActor::ShowPeople(const metrobridge::City& City, const FVector& Eye, float Speed)
{
	const UMetroCitySettings* Settings = GetDefault<UMetroCitySettings>();
	TSet<int64> Shown;
	for (const metrobridge::Agent& Agent : City.agents(Eye.X / Metre, Eye.Y / Metre)) // nearest first
	{
		if (!Agent.person || Agent.fidelity > 0)
		{
			continue;
		}
		if (Shown.Num() >= Settings->MaxPeople)
		{
			break;
		}
		Shown.Add(Agent.key);
		TObjectPtr<USkeletalMeshComponent>& Person = People.FindOrAdd(Agent.key);
		const FString Asset = Name(Agent.asset);
		if (!Person)
		{
			if (PeoplePool.Num() > 0)
			{
				Person = PeoplePool.Pop();
			}
			else
			{
				Person = NewObject<USkeletalMeshComponent>(this);
				Person->SetupAttachment(RootComponent);
				Person->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Person->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
				Person->RegisterComponent();
			}
			const FString Folder = Settings->AssetRoot / TEXT("character");
			Person->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Folder, *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet));
			if (UAnimSequence* Walk = LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("%s/%s_walk.%s_walk"), *Folder, *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Person->PlayAnimation(Walk, true);
			}
			Person->SetVisibility(true);
		}
		Person->SetPlayRate(FMath::Min(Speed, 2.0f));
		Person->SetWorldLocationAndRotation(Beside(Agent.x, Agent.y, Agent.heading, 6.5), FRotator(0, FMath::RadiansToDegrees(Agent.heading), 0));
	}
	for (auto It = People.CreateIterator(); It; ++It)
	{
		if (!Shown.Contains(It.Key()))
		{
			It.Value()->SetVisibility(false);
			PeoplePool.Add(It.Value());
			It.RemoveCurrent();
		}
	}
}
