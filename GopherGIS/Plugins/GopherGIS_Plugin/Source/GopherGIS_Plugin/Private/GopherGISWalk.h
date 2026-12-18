#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GopherGISWalk.generated.h"

UCLASS(Transient)
class AGopherGISWalker : public ACharacter
{
	GENERATED_BODY()
public:
	AGopherGISWalker();
};

UCLASS(Transient)
class AGopherGISWalkController : public APlayerController
{
	GENERATED_BODY()
public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void PostProcessInput(float DeltaTime, bool bGamePaused) override;
private:
	TSharedPtr<class IInputProcessor> EscapeHandler;
};

UCLASS(Transient)
class AGopherGISWalkMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AGopherGISWalkMode();
};

struct FGopherGISTerrainResult;

struct FGopherGISWalkSession
{
	static FTSTicker::FDelegateHandle StartWhenReady(const FGopherGISTerrainResult& Terrain,
		TFunction<void(bool, FText)> OnStarted, FSimpleDelegate OnEnded);
	static void Stop();
	static TOptional<FVector> FindWalkStart(UWorld& World, const FBox& Bounds, FText& Error);

private:
	static bool Start(const FBox& Bounds, FText& Status, FSimpleDelegate OnEnded);
};
