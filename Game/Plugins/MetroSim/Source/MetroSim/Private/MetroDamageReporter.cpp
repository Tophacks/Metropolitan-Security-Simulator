// SPDX-License-Identifier: Apache-2.0
#include "MetroDamageReporter.h"

#include "Engine/World.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "MetroSimSubsystem.h"
#include "TimerManager.h"

UMetroDamageReporter::UMetroDamageReporter()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UMetroDamageReporter::BeginPlay()
{
	Super::BeginPlay();
	if (UGeometryCollectionComponent* Collection = GetOwner()->FindComponentByClass<UGeometryCollectionComponent>())
	{
		Collection->SetNotifyBreaks(true);
		Collection->OnChaosBreakEvent.AddDynamic(this, &UMetroDamageReporter::OnBreak);
		WholeVolume = Collection->Bounds.GetBox().GetVolume();
	}
}

void UMetroDamageReporter::OnBreak(const FChaosBreakEvent& Event)
{
	const double Volume = Event.BoundingBox.GetVolume();
	BrokenVolume += Volume;
	Centre += Event.Location * Volume;
	GetWorld()->GetTimerManager().SetTimer(Timer, this, &UMetroDamageReporter::Report, SettleSeconds, false);
}

void UMetroDamageReporter::Report()
{
	const float Severity = WholeVolume > 0 ? FMath::Clamp(static_cast<float>(BrokenVolume / WholeVolume), 0.0f, 1.0f) : 0.0f;
	const FVector Place = BrokenVolume > 0 ? Centre / BrokenVolume : GetOwner()->GetActorLocation();
	BrokenVolume = 0;
	Centre = FVector::ZeroVector;
	if (UMetroSimSubsystem* Sim = GetWorld()->GetSubsystem<UMetroSimSubsystem>(); Sim && Severity > 0.02f)
	{
		Sim->ReportPhysicalDamage(TargetKind, TargetId, Severity, Place);
	}
}
