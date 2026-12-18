#include "GopherGISWalk.h"
#include "Camera/PlayerCameraManager.h"
#include "EditorViewportClient.h"
#include "Editor.h"
#include "LandscapeProxy.h"
#include "Landscape.h"
#include "Engine/Texture2D.h"
#include "GopherGISTerrainBuilder.h"
#include "IAssetViewport.h"
#include "LevelEditor.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Components/CapsuleComponent.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	constexpr float CapsuleRadius = 34.f;
	constexpr float CapsuleHalfHeight = 90.f;
	constexpr double SearchStep = 200.0;
	constexpr int32 SearchRings = 25;
	constexpr double SpawnClearance = 300.0;
	constexpr double MinFloorNormalZ = 0.72;
	constexpr float WalkSpeed = 600.f;
	constexpr float SprintSpeed = 1200.f;
}

AGopherGISWalkMode::AGopherGISWalkMode()
{
	DefaultPawnClass = AGopherGISWalker::StaticClass();
	PlayerControllerClass = AGopherGISWalkController::StaticClass();
}

AGopherGISWalker::AGopherGISWalker()
{
	GetCapsuleComponent()->InitCapsuleSize(CapsuleRadius, CapsuleHalfHeight);
	BaseEyeHeight = 75;
	bUseControllerRotationYaw = true;
	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
}

// Handle Escape before the editor's Stop Play shortcut.
class FGopherGISWalkEscape : public IInputProcessor
{
public:
	TWeakObjectPtr<AGopherGISWalkController> Owner;
	virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& Event) override
	{
		if (Event.GetKey() != EKeys::Escape || !Owner.IsValid())
			return false;
		if (Event.IsRepeat())
			return true;
		if (Owner->bShowMouseCursor)
			return false;
		Owner->SetShowMouseCursor(true);
		Owner->SetInputMode(FInputModeGameAndUI().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
		if (ACharacter* Walker = Owner->GetCharacter())
			Walker->GetCharacterMovement()->StopMovementImmediately();
		return true;
	}
};

void AGopherGISWalkController::BeginPlay()
{
	Super::BeginPlay();
	if (IsLocalController())
	{
		if (PlayerCameraManager)
			PlayerCameraManager->DefaultFOV = 100.f;

		auto Handler = MakeShared<FGopherGISWalkEscape>();
		Handler->Owner = this;
		EscapeHandler = Handler;
		FSlateApplication::Get().RegisterInputPreProcessor(Handler, 0);
		SetInputMode(FInputModeGameOnly());
	}
}

void AGopherGISWalkController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (EscapeHandler && FSlateApplication::IsInitialized())
		FSlateApplication::Get().UnregisterInputPreProcessor(EscapeHandler);
	EscapeHandler.Reset();
	Super::EndPlay(Reason);
}

void AGopherGISWalkController::PostProcessInput(float DeltaTime, bool bGamePaused)
{
	Super::PostProcessInput(DeltaTime, bGamePaused);
	ACharacter* Walker = GetCharacter();
	if (!Walker || bGamePaused)
		return;
	if (bShowMouseCursor)
	{
		Walker->StopJumping();
		if (WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			SetShowMouseCursor(false);
			SetInputMode(FInputModeGameOnly());
		}
		return;
	}

	if (WasInputKeyJustPressed(EKeys::SpaceBar))
		Walker->Jump();
	if (WasInputKeyJustReleased(EKeys::SpaceBar))
		Walker->StopJumping();

	float X, Y;
	GetInputMouseDelta(X, Y);
	AddYawInput(X);
	AddPitchInput(-Y);
	Walker->GetCharacterMovement()->MaxWalkSpeed = IsInputKeyDown(EKeys::LeftShift) ? SprintSpeed : WalkSpeed;
	Walker->AddMovementInput(Walker->GetActorForwardVector(), float(IsInputKeyDown(EKeys::W)) - float(IsInputKeyDown(EKeys::S)));
	Walker->AddMovementInput(Walker->GetActorRightVector(), float(IsInputKeyDown(EKeys::D)) - float(IsInputKeyDown(EKeys::A)));
}

#define LOCTEXT_NAMESPACE "GopherGISWalk"

FTSTicker::FDelegateHandle FGopherGISWalkSession::StartWhenReady(const FGopherGISTerrainResult& Terrain,
	TFunction<void(bool, FText)> OnStarted, FSimpleDelegate OnEnded)
{
	// Keep editor frames running while Landscape merges layers and the texture streams in.
	return FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[Land = TWeakObjectPtr<ALandscape>(Cast<ALandscape>(Terrain.SpawnedActors[0])), Image = TWeakObjectPtr<UTexture2D>(Terrain.Satellite),
		 Deadline = FPlatformTime::Seconds() + 120, Bounds = Terrain.Bounds, OnStarted = MoveTemp(OnStarted), OnEnded](float)
		{
			if (!GEditor || !Land.IsValid() || !Image.IsValid() || Land->GetWorld() != GEditor->GetEditorWorldContext().World()
				|| GEditor->IsPlaySessionInProgress())
			{
				OnStarted(false, LOCTEXT("WalkCancelled", "First Person cancelled because the scene or play session changed."));
				return false;
			}
			if (!Image->IsCompiling())
			{
				Image->SetForceMipLevelsToBeResident(15.f);
				if (Land->IsUpToDate() && !Image->HasPendingInitOrStreaming() && Image->IsFullyStreamedIn())
				{
					FText Status;
					const bool bStarted = Start(Bounds, Status, OnEnded);
					OnStarted(bStarted, Status);
					return false;
				}
			}
			if (FPlatformTime::Seconds() < Deadline)
				return true;
			OnStarted(false, LOCTEXT("WalkTimeout", "Terrain generated. First Person timed out waiting for Landscape or satellite textures after two minutes."));
			return false;
		}), 0.2f);
}

TOptional<FVector> FGopherGISWalkSession::FindWalkStart(UWorld& World, const FBox& Bounds, FText& Error)
{
	if (!Bounds.IsValid)
	{
		Error = LOCTEXT("NoLandscape", "No Landscape is loaded. Use Preview and Generate first, or load a level with terrain.");
		return {};
	}
	bool bHitSurface = false;
	const FVector Center = Bounds.GetCenter();
	const double Top = Bounds.Max.Z + SpawnClearance;
	const auto Capsule = FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight);
	TOptional<FVector> Fallback;
	// Sweep down from clear sky so that roofs exclude enclosed ground below them.
	for (int32 Ring = 0; Ring <= SearchRings; ++Ring)
	{
		const int32 Count = FMath::Max(1, Ring * 6);
		for (int32 I = 0; I < Count; ++I)
		{
			const double Angle = 2 * UE_DOUBLE_PI * I / Count;
			FVector Start(Center.X + Ring * SearchStep * cos(Angle), Center.Y + Ring * SearchStep * sin(Angle), Top);
			FHitResult Hit;
			if (!World.SweepSingleByChannel(Hit, Start, FVector(Start.X, Start.Y, Bounds.Min.Z - 200),
				FQuat::Identity, ECC_Pawn, Capsule))
				continue;
			bHitSurface = true;
			if (Hit.bStartPenetrating || Hit.ImpactNormal.Z < MinFloorNormalZ)
				continue;
			if (Ring == 0)
				Fallback = Start;
			if (Cast<ALandscapeProxy>(Hit.GetActor()))
				return Hit.Location + FVector(0, 0, 5);
		}
	}
	if (!Fallback)
		Error = bHitSurface
			? LOCTEXT("Blocked", "No walkable surface near the center. Check the slope and overhead obstacles.")
			: LOCTEXT("NoHit", "Landscape found, but no surface blocked the player capsule. Check Landscape collision and the Pawn response.");
	return Fallback;
}

void FGopherGISWalkSession::Stop()
{
	if (!GEditor || IsEngineExitRequested())
		return;
	if (GEditor->IsPlaySessionRequestQueued())
		GEditor->CancelRequestPlaySession();
	else if (GEditor->PlayWorld)
		GEditor->RequestEndPlayMap();
}

bool FGopherGISWalkSession::Start(const FBox& Bounds, FText& Status, FSimpleDelegate OnEnded)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress())
	{
		Status = LOCTEXT("AlreadyPlaying", "Stop the current play session first.");
		return false;
	}
	auto View = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor").GetFirstActiveViewport();
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!View || !World || !View->GetAssetViewportClient().IsPerspective())
	{
		Status = LOCTEXT("NeedViewport", "Open a perspective level viewport first.");
		return false;
	}
	const auto Start = FindWalkStart(*World, Bounds, Status);
	if (!Start)
		return false;
	auto& Client = View->GetAssetViewportClient();
	const FVector Location = Client.GetViewLocation();
	const FRotator Rotation = Client.GetViewRotation();
	FRequestPlaySessionParams Params;
	Params.DestinationSlateViewport = TWeakPtr<IAssetViewport>(View);
	Params.GameModeOverride = AGopherGISWalkMode::StaticClass();
	Params.StartLocation = Start.GetValue();
	Params.StartRotation = FRotator(0, Rotation.Yaw, 0);
	auto* Settings = DuplicateObject(GetDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
	Settings->SetPlayNetMode(EPlayNetMode::PIE_Standalone);
	Settings->SetPlayNumberOfClients(1);
	Settings->GameGetsMouseControl = true;
	Params.EditorPlaySettings = Settings;

	GEditor->RequestPlaySession(Params);
	Status = LOCTEXT("Walking", "WASD moves, Left Shift sprints. Esc releases the mouse. Click the viewport to resume.");

	// PIE writes the final player view after EndPIE. Restore once teardown finishes.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[OnEnded, WeakView = TWeakPtr<IAssetViewport>(View), Location, Rotation](float)
		{
			if (GEditor && GEditor->IsPlaySessionInProgress())
				return true;
			OnEnded.ExecuteIfBound();
			if (auto Pinned = WeakView.Pin())
			{
				Pinned->GetAssetViewportClient().SetViewLocation(Location);
				Pinned->GetAssetViewportClient().SetViewRotation(Rotation);
			}
			return false;
		}));
	return true;
}

#undef LOCTEXT_NAMESPACE
