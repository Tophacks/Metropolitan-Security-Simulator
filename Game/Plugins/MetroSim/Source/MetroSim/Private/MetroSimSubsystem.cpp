// SPDX-License-Identifier: Apache-2.0
#include "MetroSimSubsystem.h"

#include "Engine/World.h"
#include "MetroCity.h"
#include "MetroCityActor.h"
#include "MetroCitySettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogMetroSim, Log, All);

namespace
{
	/** At high speed a slow frame must not ask for so much simulation that the next frame is slower still. */
	constexpr double MaxStepSeconds = 1800.0;

	std::string ToStd(const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		return std::string(Utf8.Get(), Utf8.Length());
	}
	FString FromStd(const std::string& Text)
	{
		const FUTF8ToTCHAR Wide(Text.data(), static_cast<int32>(Text.size()));
		return FString::ConstructFromPtrSize(Wide.Get(), Wide.Length());
	}
	FString SlotPath(const FString& SlotName)
	{
		return FPaths::ProjectSavedDir() / TEXT("Cities") / FPaths::MakeValidFileName(SlotName, TEXT('_')) + TEXT(".json");
	}
}

UMetroSimSubsystem::UMetroSimSubsystem() = default;
UMetroSimSubsystem::~UMetroSimSubsystem() = default;

void UMetroSimSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	if (!World.IsGameWorld())
	{
		return;
	}
	const UMetroCitySettings* Settings = GetDefault<UMetroCitySettings>();
	const FString Scenario = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / Settings->ScenarioFile);
	FString ScenarioText, TypesText;
	if (!FFileHelper::LoadFileToString(ScenarioText, *Scenario) || !FFileHelper::LoadFileToString(TypesText, *(FPaths::GetPath(Scenario) / TEXT("incident_types.json"))))
	{
		UE_LOG(LogMetroSim, Error, TEXT("Cannot read the scenario %s"), *Scenario);
		return;
	}
	TSharedPtr<metrobridge::City> Fresh = MakeShared<metrobridge::City>();
	const std::string Problem = Fresh->create(ToStd(ScenarioText), ToStd(TypesText), static_cast<uint64>(Settings->Seed));
	if (!Problem.empty())
	{
		UE_LOG(LogMetroSim, Error, TEXT("%s: %s"), *Scenario, *FromStd(Problem));
		return;
	}
	City = Fresh;
	City->advance(8 * 3600.0); // begin on a working morning
	Speed = Settings->InitialSpeed;
	CityActor = World.SpawnActor<AMetroCityActor>();
	CityActor->Build(*City);
}

void UMetroSimSubsystem::Deinitialize()
{
	City.Reset();
	Super::Deinitialize();
}

void UMetroSimSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (City && Speed > 0)
	{
		City->advance(FMath::Min(static_cast<double>(DeltaTime) * Speed, MaxStepSeconds));
	}
	if (City && CityActor)
	{
		CityActor->Refresh(*City, DeltaTime, Speed);
	}
}

TStatId UMetroSimSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UMetroSimSubsystem, STATGROUP_Tickables);
}

void UMetroSimSubsystem::SetSpeed(float SecondsPerSecond) { Speed = FMath::Clamp(SecondsPerSecond, 0.0f, 6000.0f); }
FString UMetroSimSubsystem::GetClock() const { return City ? FromStd(City->clock()) : FString(); }
FString UMetroSimSubsystem::GetStateJson() const { return City ? FromStd(City->stateJson()) : FString(); }
FString UMetroSimSubsystem::GetMapJson() const { return City ? FromStd(City->mapJson()) : FString(); }

FString UMetroSimSubsystem::IssueCommand(const FString& Name, int32 A, int32 B, int32 C, float X)
{
	return City ? FromStd(City->command(ToStd(Name), A, B, C, X)) : TEXT("no city is running");
}

FString UMetroSimSubsystem::ReportPhysicalDamage(int32 TargetKind, int32 TargetId, float Severity, FVector Location)
{
	const int32 Cell = City ? City->cellNear(TargetKind, TargetId, Location.X / 100, Location.Y / 100, Location.Z / 100) : -1;
	return IssueCommand(TEXT("report_physical_damage"), TargetKind, TargetId, Cell, Severity);
}

FString UMetroSimSubsystem::ReportImpact(int32 TargetKind, int32 TargetId, FVector Location, float Impulse)
{
	const int32 Cell = City ? City->cellNear(TargetKind, TargetId, Location.X / 100, Location.Y / 100, Location.Z / 100) : -1;
	return IssueCommand(TEXT("report_impact"), TargetKind, TargetId, Cell, Impulse);
}

FString UMetroSimSubsystem::GetSitesJson(FVector Location) const
{
	return City ? FromStd(City->sitesJson(Location.X / 100, Location.Y / 100)) : FString();
}

bool UMetroSimSubsystem::SaveCity(const FString& SlotName) const
{
	return City && FFileHelper::SaveStringToFile(FromStd(City->save()), *SlotPath(SlotName), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool UMetroSimSubsystem::LoadCity(const FString& SlotName)
{
	FString Text;
	if (!City || !FFileHelper::LoadFileToString(Text, *SlotPath(SlotName)))
	{
		return false;
	}
	TSharedPtr<metrobridge::City> Fresh = MakeShared<metrobridge::City>();
	const std::string Problem = Fresh->load(ToStd(Text));
	if (!Problem.empty())
	{
		UE_LOG(LogMetroSim, Error, TEXT("Cannot load %s: %s"), *SlotName, *FromStd(Problem));
		return false;
	}
	City = Fresh;
	CityActor->Build(*City);
	return true;
}
