// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MetropolitanGameMode.generated.h"

/** The player is an observer with authority over policy, never a character in the street. */
UCLASS()
class AMetropolitanGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMetropolitanGameMode();
};
