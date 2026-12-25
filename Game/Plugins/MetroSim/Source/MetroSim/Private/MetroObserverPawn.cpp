// SPDX-License-Identifier: Apache-2.0
#include "MetroObserverPawn.h"

#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "InputCoreTypes.h"
#include "MetroCityActor.h"
#include "MetroSimSubsystem.h"

namespace
{
	constexpr float Speeds[] = {1, 60, 300, 1200, 6000};

	const AMetroCityActor* FindCity(const UWorld* World)
	{
		for (TActorIterator<AMetroCityActor> It(World); It; ++It)
		{
			return *It;
		}
		return nullptr;
	}
}

AMetroObserverPawn::AMetroObserverPawn()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AMetroObserverPawn::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	Input->BindKey(EKeys::One, IE_Pressed, this, &AMetroObserverPawn::UseFree);
	Input->BindKey(EKeys::Two, IE_Pressed, this, &AMetroObserverPawn::UseStreet);
	Input->BindKey(EKeys::Three, IE_Pressed, this, &AMetroObserverPawn::UseVehicle);
	Input->BindKey(EKeys::Four, IE_Pressed, this, &AMetroObserverPawn::UsePerson);
	Input->BindKey(EKeys::Five, IE_Pressed, this, &AMetroObserverPawn::UseHeadquarters);
	Input->BindKey(EKeys::Six, IE_Pressed, this, &AMetroObserverPawn::UseAerial);
	Input->BindKey(EKeys::N, IE_Pressed, this, &AMetroObserverPawn::NextSubject);
	Input->BindKey(EKeys::P, IE_Pressed, this, &AMetroObserverPawn::TogglePause);
	Input->BindKey(EKeys::Period, IE_Pressed, this, &AMetroObserverPawn::Faster);
	Input->BindKey(EKeys::Comma, IE_Pressed, this, &AMetroObserverPawn::Slower);
}

void AMetroObserverPawn::SetCamera(EMetroCamera NewCamera)
{
	Camera = NewCamera;
	Following = -1;
	if (Camera == EMetroCamera::Vehicle || Camera == EMetroCamera::Person)
	{
		NextSubject();
	}
}

void AMetroObserverPawn::NextSubject()
{
	const AMetroCityActor* City = FindCity(GetWorld());
	if (!City)
	{
		return;
	}
	if (Camera == EMetroCamera::Headquarters)
	{
		++HeadquartersIndex;
		return;
	}
	// The first matching subject after the present one, wrapping round.
	const bool bPerson = Camera == EMetroCamera::Person;
	int64 First = -1;
	bool bPassed = Following < 0;
	for (const FMetroSubject& Subject : City->GetSubjects())
	{
		if (Subject.bPerson != bPerson)
		{
			continue;
		}
		if (First < 0)
		{
			First = Subject.Key;
		}
		if (bPassed)
		{
			Following = Subject.Key;
			return;
		}
		bPassed = Subject.Key == Following;
	}
	Following = First;
}

void AMetroObserverPawn::TogglePause()
{
	if (UMetroSimSubsystem* Sim = GetWorld()->GetSubsystem<UMetroSimSubsystem>())
	{
		if (Sim->GetSpeed() > 0)
		{
			SpeedBeforePause = Sim->GetSpeed();
			Sim->SetSpeed(0);
		}
		else
		{
			Sim->SetSpeed(SpeedBeforePause);
		}
	}
}

void AMetroObserverPawn::StepSpeed(int32 Direction)
{
	if (UMetroSimSubsystem* Sim = GetWorld()->GetSubsystem<UMetroSimSubsystem>())
	{
		int32 Index = 0;
		while (Index + 1 < UE_ARRAY_COUNT(Speeds) && Speeds[Index] < Sim->GetSpeed())
		{
			++Index;
		}
		Sim->SetSpeed(Speeds[FMath::Clamp(Index + Direction, 0, static_cast<int32>(UE_ARRAY_COUNT(Speeds)) - 1)]);
	}
}

void AMetroObserverPawn::LookFrom(const FVector& Eye, const FVector& Target, float Rate)
{
	const FVector Location = FMath::VInterpTo(GetActorLocation(), Eye, GetWorld()->GetDeltaSeconds(), Rate);
	SetActorLocation(Location);
	if (Controller)
	{
		Controller->SetControlRotation((Target - Location).Rotation());
	}
}

void AMetroObserverPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AMetroCityActor* City = FindCity(GetWorld());
	if (!City || !City->GetBounds().IsValid)
	{
		return;
	}
	switch (Camera)
	{
	case EMetroCamera::Free:
		break;
	case EMetroCamera::Street:
	{
		FVector Location = GetActorLocation();
		Location.Z = 185;
		SetActorLocation(Location);
		break;
	}
	case EMetroCamera::Aerial:
	{
		Orbit += DeltaSeconds * 0.02f;
		const FVector Centre = City->GetBounds().GetCenter();
		const double Radius = City->GetBounds().GetExtent().Size2D() * 0.95;
		LookFrom(Centre + FVector(FMath::Cos(Orbit) * Radius, FMath::Sin(Orbit) * Radius, Radius * 0.6), Centre, 4);
		break;
	}
	case EMetroCamera::Headquarters:
		if (const int32 Count = City->GetHeadquarters().Num())
		{
			const FMetroSubject& Building = City->GetHeadquarters()[HeadquartersIndex % Count];
			LookFrom(Building.Location + FRotator(0, Building.Yaw + 30, 0).Vector() * 6000 + FVector(0, 0, 1900), Building.Location + FVector(0, 0, 900), 4);
		}
		break;
	default:
		for (const FMetroSubject& Subject : City->GetSubjects())
		{
			if (Subject.Key == Following)
			{
				const double Back = Subject.bPerson ? 360 : 1100, Up = Subject.bPerson ? 210 : 420;
				LookFrom(Subject.Location - FRotator(0, Subject.Yaw, 0).Vector() * Back + FVector(0, 0, Up), Subject.Location + FVector(0, 0, 140), 6);
				return;
			}
		}
		NextSubject(); // the subject arrived somewhere and went inside
	}
}
