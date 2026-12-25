// SPDX-License-Identifier: Apache-2.0
#include "MetropolitanGameMode.h"

#include "MetroObserverPawn.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, MetropolitanSecurity, "MetropolitanSecurity");

AMetropolitanGameMode::AMetropolitanGameMode()
{
	DefaultPawnClass = AMetroObserverPawn::StaticClass();
}
