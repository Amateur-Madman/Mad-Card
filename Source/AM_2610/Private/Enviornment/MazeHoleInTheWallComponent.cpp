// Fill out your copyright notice in the Description page of Project Settings.

#include "Enviornment/MazeHoleInTheWallComponent.h"
#include "Enviornment/MazePuzzleComponent.h"
#include "Actors/BaseGameMode.h"
#include "Actors/BasePlayer.h"
#include "Components/CapsuleComponent.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/LightComponent.h"
#include "GameFramework/Character.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    const TCHAR* DirectionNames[] = { TEXT("North"), TEXT("South"), TEXT("East"), TEXT("West") };

    template <class ComponentType>
    ComponentType* FindRoomComponent(AActor* Room, FName Tag)
    {
        if (!IsValid(Room))
        {
            return nullptr;
        }
        TArray<ComponentType*> Components;
        Room->GetComponents<ComponentType>(Components);
        for (ComponentType* Component : Components)
        {
            if (Component->ComponentHasTag(Tag) || Component->GetFName() == Tag)
            {
                return Component;
            }
        }
        return nullptr;
    }

    bool IsUnder(const USceneComponent* Child, const USceneComponent* Parent)
    {
        for (const USceneComponent* CurrentComponent = Child; CurrentComponent; CurrentComponent = CurrentComponent->GetAttachParent())
        {
            if (CurrentComponent == Parent)
            {
                return true;
            }
        }
        return false;
    }

    FName DirectionTag(int32 Direction, const TCHAR* Suffix)
    {
        return FName(*FString::Printf(TEXT("%s%s"), DirectionNames[Direction], Suffix));
    }

    int32 MirrorLaneMask(int32 SolidMask)
    {
        return ((SolidMask & 1) << 2) | (SolidMask & 2) | ((SolidMask & 4) >> 2);
    }

    int32 RandomPattern(FRandomStream& Random, int32 SafeLane)
    {
        // At least one solid panel, and the selected lane is always clear.
        const int32 OtherLane = (SafeLane + 1) % 3;
        const int32 RemainingLane = (SafeLane + 2) % 3;
        const int32 Choice = Random.RandRange(0, 2);
        return Choice == 0 ? (1 << OtherLane) : Choice == 1 ? (1 << RemainingLane) : (1 << OtherLane) | (1 << RemainingLane);
    }
}

AMazeHoleWall::AMazeHoleWall()
{
    PrimaryActorTick.bCanEverTick = false;
    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("WallRoot"));
    SetRootComponent(Root);
    Root->SetMobility(EComponentMobility::Movable);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    CubeMesh = Cube.Object;
    const FName Names[] = { TEXT("TopMesh"), TEXT("LeftMesh"), TEXT("MiddleMesh"), TEXT("RightMesh") };
    for (FName Name : Names)
    {
        UStaticMeshComponent* Block = CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Block->SetupAttachment(Root);
        Block->SetStaticMesh(CubeMesh);
        Block->SetMobility(EComponentMobility::Movable);
        Block->SetCanEverAffectNavigation(false);
        Block->SetGenerateOverlapEvents(false);
        Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Block->SetCollisionObjectType(ECC_WorldDynamic);
        Block->SetCollisionResponseToAllChannels(ECR_Ignore);
        Block->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        Blocks.Add(Block);
    }
}

void AMazeHoleWall::Configure(int32 SolidMask, float Width, float Height, float TopHeight,
    float Thickness, UMaterialInterface* Material, bool bCollides)
{
    SolidLaneMask = SolidMask;
    const float LaneWidth = Width / 3.0f;
    const float LowerHeight = Height - TopHeight;
    for (int32 Index = 0; Index < Blocks.Num(); ++Index)
    {
        UStaticMeshComponent* Block = Blocks[Index];
        const bool bTop = Index == 0;
        const bool bVisible = bTop || IsLaneSolid(Index - 1);
        Block->SetRelativeLocation(FVector(0.0, bTop ? 0.0 : (Index - 2) * LaneWidth,
            bTop ? Height - TopHeight * 0.5f : LowerHeight * 0.5f));
        Block->SetRelativeScale3D(FVector(Thickness, bTop ? Width : LaneWidth,
            bTop ? TopHeight : LowerHeight) / 100.0);
        Block->SetVisibility(bVisible);
        Block->SetCollisionEnabled(bVisible && bCollides ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
        if (Material)
        {
            Block->SetMaterial(0, Material);
        }
    }
}

void AMazeHoleWall::DisableWallCollision()
{
    for (UStaticMeshComponent* Block : Blocks)
    {
        Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
}

AMazeHoleWallButton::AMazeHoleWallButton()
{
    PrimaryActorTick.bCanEverTick = false;
    Range = CreateDefaultSubobject<USphereComponent>(TEXT("StartRange"));
    SetRootComponent(Range);
    Range->InitSphereRadius(200.0f);
    Range->SetAbsolute(false, false, true);
    Range->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Range->SetCollisionObjectType(ECC_GameTraceChannel1);
    Range->SetCollisionResponseToAllChannels(ECR_Ignore);
    Range->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    Range->SetGenerateOverlapEvents(true);
    Range->SetCanEverAffectNavigation(false);
    Range->SetHiddenInGame(true);
}

void AMazeHoleWallButton::SetEnabled(bool bEnabled)
{
    Range->SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
}

bool AMazeHoleWallButton::CanInteract_Implementation(AActor* Interactor)
{
    UMazeHoleInTheWallComponent* Puzzle = IsValid(GetOwner()) ? GetOwner()->FindComponentByClass<UMazeHoleInTheWallComponent>() : nullptr;
    APawn* Pawn = Cast<APawn>(Interactor);
    return IsValid(Puzzle) && IsValid(Pawn) && FVector::DistSquared(Pawn->GetActorLocation(), GetActorLocation()) <= FMath::Square(260.0f)
        && Puzzle->CanStart(Pawn) && Puzzle->IsAimingAtButton(Pawn);
}

FInteractPrompt AMazeHoleWallButton::GetInteractPrompt_Implementation(AActor* Interactor)
{
    FInteractPrompt Prompt;
    if (CanInteract_Implementation(Interactor))
    {
        Prompt.Target = this;
        Prompt.Verb = NSLOCTEXT("MazeHoleWall", "Start", "Start Puzzle");
    }
    return Prompt;
}

void AMazeHoleWallButton::Interact_Implementation(AActor* Interactor)
{
    if (CanInteract_Implementation(Interactor))
    {
        GetOwner()->FindComponentByClass<UMazeHoleInTheWallComponent>()->StartIntro(Cast<APawn>(Interactor));
    }
}

UMazeHoleInTheWallComponent::UMazeHoleInTheWallComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
    DefaultSpikeMesh = Cone.Object;
}

void UMazeHoleInTheWallComponent::BeginPlay()
{
    Super::BeginPlay();
    if (bAllowStandaloneTesting && !bPrepared)
    {
        bStandalone = PrepareRun(StandaloneSeed, bStandaloneHard);
        if (IsStandaloneSuite() && !BuildStandaloneTestCases())
        {
            bPrepared = false;
            if (IsValid(InteractionTarget))
            {
                InteractionTarget->SetEnabled(false);
            }
        }
    }
}

bool UMazeHoleInTheWallComponent::ResolveRoom()
{
    AActor* Room = GetOwner();
    PlatformCenter = FindRoomComponent<USceneComponent>(Room, TEXT("GameplayPlatformCenter"));
    PlatformMesh = FindRoomComponent<UStaticMeshComponent>(Room, TEXT("MetalPlatform"));
    ButtonRoot = FindRoomComponent<USceneComponent>(Room, TEXT("ButtonRoot"));
    ButtonMesh = FindRoomComponent<UStaticMeshComponent>(Room, TEXT("Button"));
    ExitMesh = FindRoomComponent<UStaticMeshComponent>(Room, TEXT("ExitPathMesh"));
    if (!PlatformCenter.IsValid() || !PlatformMesh.IsValid() || !PlatformMesh->GetStaticMesh()
        || !ButtonRoot.IsValid() || !ButtonMesh.IsValid() || !ExitMesh.IsValid())
    {
        return false;
    }
    TArray<UStaticMeshComponent*> Meshes;
    Room->GetComponents<UStaticMeshComponent>(Meshes);
    IndicatorMaterials.Reset();
    for (int32 DirectionIndex = 0; DirectionIndex < 4; ++DirectionIndex)
    {
        FDirection& DirectionData = Directions[DirectionIndex];
        DirectionData.Spawn = FindRoomComponent<USceneComponent>(Room, DirectionTag(DirectionIndex, TEXT("WallSpawn")));
        DirectionData.End = FindRoomComponent<USceneComponent>(Room, DirectionTag(DirectionIndex, TEXT("WallEnd")));
        USceneComponent* Pivot = FindRoomComponent<USceneComponent>(Room, DirectionTag(DirectionIndex, TEXT("WallPivot")));
        DirectionData.Indicator.Reset();
        for (UStaticMeshComponent* Mesh : Meshes)
        {
            if (Pivot && IsUnder(Mesh, Pivot) && Mesh->ComponentHasTag(TEXT("IndicatorMesh")))
            {
                DirectionData.Indicator = Mesh;
                break;
            }
        }
        if (!DirectionData.Indicator.IsValid())
        {
            DirectionData.Indicator = FindRoomComponent<UStaticMeshComponent>(Room, DirectionTag(DirectionIndex, TEXT("IndicatorMesh")));
        }
        if (!DirectionData.Spawn.IsValid() || !DirectionData.End.IsValid() || !DirectionData.Indicator.IsValid())
        {
            return false;
        }
        if (FVector::DistSquared2D(DirectionData.Spawn->GetComponentLocation(), DirectionData.End->GetComponentLocation()) < FMath::Square(WallThickness))
        {
            return false;
        }
        if (IndicatorMaterialIndex < 0 || IndicatorMaterialIndex >= DirectionData.Indicator->GetNumMaterials())
        {
            return false;
        }
        UMaterialInstanceDynamic* MaterialInstance = DirectionData.Indicator->CreateDynamicMaterialInstance(IndicatorMaterialIndex);
        DirectionData.IndicatorMaterialInstance = MaterialInstance;
        if (MaterialInstance)
        {
            IndicatorMaterials.Add(MaterialInstance);
        }
    }
    TArray<USceneComponent*> SceneComponents;
    Room->GetComponents<USceneComponent>(SceneComponents);
    int32 CornerCount = 0;
    for (const USceneComponent* Component : SceneComponents)
    {
        if (Component->ComponentHasTag(TEXT("SpikeCorner")))
        {
            ++CornerCount;
        }
    }
    if (CornerCount != 4)
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: expected exactly four SpikeCorner tags, found %d."), CornerCount);
        return false;
    }
    TArray<UTextRenderComponent*> Timers;
    Room->GetComponents<UTextRenderComponent>(Timers);
    const int32 TimerCount = Timers.FilterByPredicate([](const UTextRenderComponent* Timer)
        {
            return Timer->ComponentHasTag(TEXT("TimerText"));
        }).Num();
    if (TimerCount != 4)
    {
        UE_LOG(LogTemp, Warning, TEXT("Hole in the Wall: expected four TimerText components, found %d."), TimerCount);
    }
    return true;
}

bool UMazeHoleInTheWallComponent::PrepareRun(int32 Seed, bool bHard)
{
    if (Phase != EHoleWallPhase::Idle || WallHeight <= TopHeight || WallWidth <= 0.0f || WallThickness <= 0.0f
        || StartingWallArrivalSeconds <= 0.0f || MinimumWallArrivalSeconds <= 0.0f
        || MinimumWallArrivalSeconds > StartingWallArrivalSeconds || WallArrivalSecondsDecrease < 0.0f
        || EasySeconds <= FinalScareSeconds || AdditionalHardSeconds <= FinalScareSeconds || !ResolveRoom())
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: invalid room markers, indicator material slot, or wall dimensions on %s."), *GetNameSafe(GetOwner()));
        return false;
    }
    PlatformEntryZ = PlatformMesh->Bounds.GetBox().Max.Z;
    ExitRetractedLocation = ExitMesh->GetComponentLocation();
    PlatformMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    if (!PlatformMesh->IsCollisionEnabled())
    {
        PlatformMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    }
    Random.Initialize(Seed);
    ScheduledWallCount = 0;
    bHardRun = bHard;
    bStandalone = false;
    SecondsRemaining = EasySeconds + (bHardRun ? AdditionalHardSeconds : 0.0f);
    LastDisplaySeconds = INDEX_NONE;
    UpdateTimer();
    SetIndicatorsPowered(false);
    SetGuidesVisible(false);
    SetPitLightsIntensity(0.0f);
    ExitMesh->SetHiddenInGame(true);
    ExitMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if (!IsValid(InteractionTarget))
    {
        FActorSpawnParameters Params;
        Params.Owner = GetOwner();
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        InteractionTarget = GetWorld()->SpawnActor<AMazeHoleWallButton>(AMazeHoleWallButton::StaticClass(),
            ButtonMesh->GetComponentLocation(), FRotator::ZeroRotator, Params);
        if (!InteractionTarget)
        {
            return false;
        }
        InteractionTarget->AttachToComponent(ButtonMesh.Get(), FAttachmentTransformRules::KeepWorldTransform);
        InteractionTarget->SetActorScale3D(FVector::OneVector);
    }
    bPrepared = true;
    InteractionTarget->SetEnabled(true);
    return true;
}

bool UMazeHoleInTheWallComponent::IsPlayerOnPlatform(APawn* Player) const
{
    ACharacter* Character = Cast<ACharacter>(Player);
    if (!IsValid(Character) || !PlatformMesh.IsValid() || !Character->GetCharacterMovement()->IsMovingOnGround())
    {
        return false;
    }
    const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    const FTransform& PlatformTransform = PlatformMesh->GetComponentTransform();
    const FBox Bounds = PlatformMesh->GetStaticMesh()->GetBoundingBox();
    const FVector Local = PlatformTransform.InverseTransformPosition(Capsule->GetComponentLocation());
    const FVector Scale = PlatformTransform.GetScale3D().GetAbs();
    const double Radius = Capsule->GetScaledCapsuleRadius();
    const double FeetZ = Capsule->GetComponentLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
    return Local.X - Radius / FMath::Max(Scale.X, 0.01) >= Bounds.Min.X
        && Local.X + Radius / FMath::Max(Scale.X, 0.01) <= Bounds.Max.X
        && Local.Y - Radius / FMath::Max(Scale.Y, 0.01) >= Bounds.Min.Y
        && Local.Y + Radius / FMath::Max(Scale.Y, 0.01) <= Bounds.Max.Y
        && FMath::Abs(FeetZ - PlatformMesh->Bounds.GetBox().Max.Z) < 35.0;
}

bool UMazeHoleInTheWallComponent::CanStart(APawn* Player) const
{
    if (!bPrepared || Phase != EHoleWallPhase::Idle || !IsValid(Player) || !Player->IsPlayerControlled()
        || !Player->InputEnabled() || !IsPlayerOnPlatform(Player)
        || !OnIntroRequested.IsBound() || !OnCompletionRequested.IsBound())
    {
        return false;
    }
    if (bStandalone)
    {
        return true;
    }
    const UMazePuzzleComponent* Puzzle = GetOwner()->FindComponentByClass<UMazePuzzleComponent>();
    return IsValid(Puzzle) && Puzzle->CanBeginHolePuzzle(Player);
}

bool UMazeHoleInTheWallComponent::IsAimingAtButton(APawn* Player) const
{
    if (!IsValid(Player) || !ButtonMesh.IsValid() || !ButtonMesh->GetStaticMesh())
    {
        return false;
    }

    const APlayerController* PlayerController = Cast<APlayerController>(Player->GetController());
    if (!IsValid(PlayerController))
    {
        return false;
    }

    FVector ViewLocation;
    FRotator ViewRotation;
    PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);

    // Test the camera's forward segment against the actual button's local mesh
    // bounds, not against the large overlap sphere used to discover interactions.
    const FTransform& ButtonTransform = ButtonMesh->GetComponentTransform();
    const FBox MeshBounds = ButtonMesh->GetStaticMesh()->GetBoundingBox();
    const FVector MeshScale = ButtonTransform.GetScale3D().GetAbs();
    const double Padding = FMath::Max(0.0, static_cast<double>(ButtonAimPadding));
    const FVector LocalPadding(Padding / FMath::Max(MeshScale.X, 0.01),
        Padding / FMath::Max(MeshScale.Y, 0.01), Padding / FMath::Max(MeshScale.Z, 0.01));
    const FBox FocusBounds(MeshBounds.Min - LocalPadding, MeshBounds.Max + LocalPadding);

    const double TraceLength = FVector::Dist(ViewLocation, ButtonMesh->Bounds.Origin)
        + ButtonMesh->Bounds.SphereRadius + Padding * 2.0 + 1.0;
    const FVector LocalStart = ButtonTransform.InverseTransformPosition(ViewLocation);
    const FVector LocalEnd = ButtonTransform.InverseTransformPosition(ViewLocation + ViewRotation.Vector() * TraceLength);

    return FMath::LineBoxIntersection(FocusBounds, LocalStart, LocalEnd, LocalEnd - LocalStart);
}

bool UMazeHoleInTheWallComponent::StartIntro(APawn* Player)
{
    if (!CanStart(Player))
    {
        return false;
    }
    if (!bStandalone && !GetOwner()->FindComponentByClass<UMazePuzzleComponent>()->BeginHolePuzzle(Player))
    {
        return false;
    }
    ActivePlayer = Player;
    Phase = EHoleWallPhase::Intro;
    InteractionTarget->SetEnabled(false);
    // Preserve the platform as the movement base even if the original room floor
    // overlaps it. CharacterMovement carries the pawn with the animated mesh.
    if (ACharacter* Character = Cast<ACharacter>(Player))
    {
        Character->SetBase(PlatformMesh.Get());
    }
    TArray<USceneComponent*> ButtonChildren;
    ButtonRoot->GetChildrenComponents(true, ButtonChildren);
    for (USceneComponent* Child : ButtonChildren)
    {
        if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Child))
        {
            Primitive->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }
    }
    if (ABasePlayer* BasePlayer = Cast<ABasePlayer>(Player))
    {
        bOldCardInput = BasePlayer->IsCardInputEnabled();
        bOldCardHidden = BasePlayer->IsCardUIHidden();
        bCardsCaptured = true;
        BasePlayer->SetCardsSuspended(true);
    }
    LockMovement();
    SetComponentTickEnabled(true);
    OnIntroRequested.Broadcast();
    return true;
}

void UMazeHoleInTheWallComponent::LockMovement()
{
    if (LockedController.IsValid())
    {
        return;
    }
    if (APlayerController* PlayerController = ActivePlayer.IsValid() ? Cast<APlayerController>(ActivePlayer->GetController()) : nullptr)
    {
        PlayerController->SetIgnoreMoveInput(true);
        LockedController = PlayerController;
        if (ACharacter* Character = Cast<ACharacter>(ActivePlayer.Get()))
        {
            Character->GetCharacterMovement()->StopMovementImmediately();
        }
    }
}

void UMazeHoleInTheWallComponent::UnlockMovement()
{
    if (LockedController.IsValid())
    {
        LockedController->SetIgnoreMoveInput(false);
    }
    LockedController.Reset();
}

void UMazeHoleInTheWallComponent::RestoreCards()
{
    if (bCardsCaptured)
    {
        if (ABasePlayer* Player = Cast<ABasePlayer>(ActivePlayer.Get()))
        {
            Player->SetCardInputEnabled(bOldCardInput);
            Player->SetCardUIHidden(bOldCardHidden);
        }
    }
    bCardsCaptured = false;
}

void UMazeHoleInTheWallComponent::UpdateTimer()
{
    const int32 Display = FMath::Max(0, FMath::CeilToInt(SecondsRemaining));
    if (Display == LastDisplaySeconds)
    {
        return;
    }
    LastDisplaySeconds = Display;
    const FText Text = FText::FromString(FString::Printf(TEXT("%d:%02d"), Display / 60, Display % 60));
    TArray<UTextRenderComponent*> Texts;
    GetOwner()->GetComponents<UTextRenderComponent>(Texts);
    for (UTextRenderComponent* Timer : Texts)
    {
        if (Timer->ComponentHasTag(TEXT("TimerText")))
        {
            Timer->SetText(Text);
        }
    }
}

void UMazeHoleInTheWallComponent::SetIndicator(int32 Direction, bool bActive)
{
    FDirection& DirectionData = Directions[Direction];
    if (!DirectionData.Indicator.IsValid())
    {
        return;
    }
    UMaterialInterface* OverrideMaterial = !bIndicatorsPowered ? OffMaterial.Get() : bActive ? GreenMaterial.Get() : RedMaterial.Get();
    if (OverrideMaterial)
    {
        DirectionData.Indicator->SetMaterial(IndicatorMaterialIndex, OverrideMaterial);
        return;
    }
    if (DirectionData.IndicatorMaterialInstance.IsValid())
    {
        DirectionData.Indicator->SetMaterial(IndicatorMaterialIndex, DirectionData.IndicatorMaterialInstance.Get());
        DirectionData.IndicatorMaterialInstance->SetVectorParameterValue(IndicatorColorParameter,
            !bIndicatorsPowered ? FLinearColor::Black : bActive ? FLinearColor::Green : FLinearColor::Red);
        DirectionData.IndicatorMaterialInstance->SetScalarParameterValue(IndicatorIntensityParameter, bIndicatorsPowered ? IndicatorIntensity : 0.0f);
    }
}

void UMazeHoleInTheWallComponent::UpdateIndicators()
{
    for (int32 DirectionIndex = 0; DirectionIndex < 4; ++DirectionIndex)
    {
        const bool bActiveWall = Walls.ContainsByPredicate([DirectionIndex](const FWall& Wall)
            {
                return Wall.Direction == DirectionIndex && Wall.Actor.IsValid();
            });
        const bool bPendingWall = PendingWalls.ContainsByPredicate([DirectionIndex](const FWall& Wall)
            {
                return Wall.Direction == DirectionIndex;
            });
        SetIndicator(DirectionIndex, bActiveWall || bPendingWall);
    }
}

void UMazeHoleInTheWallComponent::SetIndicatorsPowered(bool bPowered)
{
    bIndicatorsPowered = bPowered;
    UpdateIndicators();
}

void UMazeHoleInTheWallComponent::PlayPowerTest()
{
    if (PowerTestSound)
    {
        UGameplayStatics::PlaySoundAtLocation(this, PowerTestSound, GetOwner()->GetActorLocation());
    }
}

void UMazeHoleInTheWallComponent::SetGuidesVisible(bool bVisible)
{
    for (int32 DirectionIndex = 0; DirectionIndex < 4; ++DirectionIndex)
    {
        if (USceneComponent* Guide = FindRoomComponent<USceneComponent>(GetOwner(), DirectionTag(DirectionIndex, TEXT("GuideRoot"))))
        {
            Guide->SetHiddenInGame(!bVisible, true);
        }
    }
}

void UMazeHoleInTheWallComponent::SetExitPathVisible(bool bVisible)
{
    if (ExitMesh.IsValid())
    {
        ExitMesh->SetHiddenInGame(!bVisible);
    }
}

void UMazeHoleInTheWallComponent::SetPitLightsIntensity(float Intensity)
{
    TArray<ULightComponent*> Lights;
    GetOwner()->GetComponents<ULightComponent>(Lights);
    for (ULightComponent* Light : Lights)
    {
        if (Light->ComponentHasTag(TEXT("PitLight")))
        {
            Light->SetIntensity(FMath::Max(0.0f, Intensity));
        }
    }
}

void UMazeHoleInTheWallComponent::RevealSpikes()
{
    if (IsValid(GeneratedSpikes))
    {
        return;
    }
    UStaticMesh* Mesh = SpikeMesh ? SpikeMesh.Get() : DefaultSpikeMesh.Get();
    if (!Mesh)
    {
        return;
    }
    const FTransform RoomTransform = GetOwner()->GetActorTransform();
    TArray<USceneComponent*> Components;
    GetOwner()->GetComponents<USceneComponent>(Components);
    FBox Bounds(ForceInit);
    int32 CornerCount = 0;
    for (USceneComponent* CornerComponent : Components)
    {
        if (CornerComponent->ComponentHasTag(TEXT("SpikeCorner")))
        {
            Bounds += RoomTransform.InverseTransformPosition(CornerComponent->GetComponentLocation());
            ++CornerCount;
        }
    }
    const FVector Extent = CornerCount == 4 ? Bounds.GetSize() : FVector::ZeroVector;
    if (CornerCount != 4 || Extent.X <= 0.0 || Extent.Y <= 0.0 || Extent.Z > 10.0)
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: four level SpikeCorner markers are required."));
        return;
    }
    const FBox MeshBounds = Mesh->GetBoundingBox();
    const FVector Size = MeshBounds.GetSize();
    if (Size.GetMin() <= KINDA_SMALL_NUMBER)
    {
        return;
    }
    const float Spacing = FMath::Max(25.0f, SpikeSpacing);
    const int32 Columns = FMath::Clamp(FMath::FloorToInt(Extent.X / Spacing), 1, 100);
    const int32 Rows = FMath::Clamp(FMath::FloorToInt(Extent.Y / Spacing), 1, 100);
    GeneratedSpikes = NewObject<UInstancedStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient | RF_DuplicateTransient);
    GetOwner()->AddInstanceComponent(GeneratedSpikes);
    GeneratedSpikes->SetupAttachment(GetOwner()->GetRootComponent());
    GeneratedSpikes->SetMobility(EComponentMobility::Movable);
    GeneratedSpikes->SetStaticMesh(Mesh);
    GeneratedSpikes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GeneratedSpikes->SetCanEverAffectNavigation(false);
    if (SpikeMaterial)
    {
        GeneratedSpikes->SetMaterial(0, SpikeMaterial);
    }
    GeneratedSpikes->RegisterComponent();
    const FVector Scale(Spacing * 0.8f / Size.X, Spacing * 0.8f / Size.Y, SpikeHeight / Size.Z);
    const FVector Center = RoomTransform.InverseTransformPosition(PlatformCenter->GetComponentLocation());
    for (int32 RowIndex = 0; RowIndex < Rows; ++RowIndex)
    {
        for (int32 ColumnIndex = 0; ColumnIndex < Columns; ++ColumnIndex)
        {
            const FVector Base(Bounds.Min.X + (ColumnIndex + 0.5) * Extent.X / Columns, Bounds.Min.Y + (RowIndex + 0.5) * Extent.Y / Rows, Bounds.Max.Z);
            if (FVector::DistSquared2D(Base, Center) < FMath::Square(Spacing * 1.2f))
            {
                continue;
            }
            const FVector LocalPosition = Base - FVector(MeshBounds.GetCenter().X * Scale.X, MeshBounds.GetCenter().Y * Scale.Y, MeshBounds.Min.Z * Scale.Z);
            GeneratedSpikes->AddInstance(FTransform(FRotator::ZeroRotator, LocalPosition, Scale) * RoomTransform, true);
        }
    }

    // Use one collision volume for the spike bed instead of collision on every visual instance.
    SpikeCollision = NewObject<UBoxComponent>(GetOwner(), NAME_None, RF_Transient | RF_DuplicateTransient);
    GetOwner()->AddInstanceComponent(SpikeCollision);
    SpikeCollision->SetupAttachment(GetOwner()->GetRootComponent());
    SpikeCollision->SetMobility(EComponentMobility::Movable);
    SpikeCollision->InitBoxExtent(FVector(Extent.X * 0.5, Extent.Y * 0.5, SpikeHeight * 0.5));
    SpikeCollision->SetRelativeLocation(FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z + SpikeHeight * 0.5));
    SpikeCollision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    SpikeCollision->SetCollisionObjectType(ECC_WorldDynamic);
    SpikeCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
    SpikeCollision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    SpikeCollision->SetGenerateOverlapEvents(true);
    SpikeCollision->SetCanEverAffectNavigation(false);
    SpikeCollision->SetHiddenInGame(true);
    SpikeCollision->OnComponentBeginOverlap.AddDynamic(this, &UMazeHoleInTheWallComponent::OnSpikeOverlap);

    if (ACharacter* Character = Cast<ACharacter>(ActivePlayer.Get()))
    {
        Character->GetCapsuleComponent()->SetGenerateOverlapEvents(true);
    }
    SpikeCollision->RegisterComponent();
}

void UMazeHoleInTheWallComponent::OnSpikeOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
    UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
    const ACharacter* Character = Cast<ACharacter>(OtherActor);
    if (!IsValid(Character) || !Character->IsPlayerControlled() || OtherComponent != Character->GetCapsuleComponent()
        || Phase == EHoleWallPhase::Idle || Phase == EHoleWallPhase::Failed || bSpikeLossPending || !GetWorld())
    {
        return;
    }

    // Resolve the loss outside collision dispatch so clearing the moving walls is safe.
    bSpikeLossPending = true;
    SpikeLossTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UMazeHoleInTheWallComponent::ResolveSpikeLoss);
}

void UMazeHoleInTheWallComponent::ResolveSpikeLoss()
{
    ABaseGameMode* Mode = Cast<ABaseGameMode>(UGameplayStatics::GetGameMode(this));
    if (Mode && Mode->IsGameOver())
    {
        return;
    }

    if (Phase == EHoleWallPhase::Completed)
    {
        // The puzzle stays completed, but the player still loses by falling into the pit.
        if (Mode)
        {
            Mode->TriggerLose();
        }
        return;
    }
    Fail();
}

bool UMazeHoleInTheWallComponent::FinishIntro()
{
    if (Phase != EHoleWallPhase::Intro || !ActivePlayer.IsValid())
    {
        return false;
    }
    if (!PlatformMesh.IsValid() || !PlatformMesh->GetStaticMesh())
    {
        return false;
    }
    if (FMath::Abs(PlatformMesh->Bounds.GetBox().Max.Z - PlatformCenter->GetComponentLocation().Z) > 50.0f)
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: FinishIntro called before the platform reaches GameplayPlatformCenter."));
        return false;
    }
    RevealSpikes();
    if (!IsValid(GeneratedSpikes) || !IsValid(SpikeCollision))
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: spike generation failed."));
        return false;
    }
    if (bSpikeLossPending)
    {
        return false;
    }
    Phase = EHoleWallPhase::Easy;
    PhaseRemaining = IsStandaloneSuite() ? StandaloneSuiteDuration : EasySeconds;
    WaveElapsed = 0.0f;
    WaveSpawnRetryDelay = 0.0f;
    SetIndicatorsPowered(true);
    UnlockMovement();
    return true;
}

float UMazeHoleInTheWallComponent::GetPlatformHalfWidth(const FVector& Axis) const
{
    if (!PlatformMesh.IsValid())
    {
        return WallWidth * 0.5f;
    }
    const FBox Bounds = PlatformMesh->GetStaticMesh()->GetBoundingBox();
    const FTransform& PlatformTransform = PlatformMesh->GetComponentTransform();
    const FVector Half = Bounds.GetExtent() * PlatformTransform.GetScale3D().GetAbs();
    return FMath::Abs(FVector::DotProduct(Axis, PlatformTransform.GetUnitAxis(EAxis::X))) * Half.X
        + FMath::Abs(FVector::DotProduct(Axis, PlatformTransform.GetUnitAxis(EAxis::Y))) * Half.Y;
}

float UMazeHoleInTheWallComponent::GetWallArrivalSeconds(int32 WallIndex) const
{
    const float StartingSeconds = FMath::Max(0.1f, StartingWallArrivalSeconds);
    const float MinimumSeconds = FMath::Clamp(MinimumWallArrivalSeconds, 0.1f, StartingSeconds);
    const float SecondsDecrease = FMath::Max(0.0f, WallArrivalSecondsDecrease);
    return FMath::Max(MinimumSeconds, StartingSeconds - FMath::Max(0, WallIndex) * SecondsDecrease);
}

float UMazeHoleInTheWallComponent::GetClearanceTravel(const FWall& IncomingWall, const FWall& PreviousWall) const
{
    // Find the first point along the incoming path where the full wall volumes
    // could overlap. The previous wall may move forward, reverse and fall.
    const FVector PreviousRight = FVector(-PreviousWall.Forward.Y, PreviousWall.Forward.X, 0.0);
    const FVector PreviousForwardEnd = PreviousWall.Start + PreviousWall.Forward * PreviousWall.ForwardEnd;
    const double PreviousStartProjection = FVector::DotProduct(PreviousWall.Start - IncomingWall.Start, IncomingWall.Forward);
    const double PreviousEndProjection = FVector::DotProduct(PreviousForwardEnd - IncomingWall.Start, IncomingWall.Forward);
    const double PreviousHalfExtent = FMath::Abs(FVector::DotProduct(PreviousWall.Forward, IncomingWall.Forward)) * WallThickness * 0.5
        + FMath::Abs(FVector::DotProduct(PreviousRight, IncomingWall.Forward)) * WallWidth * 0.5;
    const double ClearanceTravel = FMath::Min(PreviousStartProjection, PreviousEndProjection)
        - PreviousHalfExtent - WallThickness * 0.5 - 5.0;

    return FMath::Clamp(static_cast<float>(ClearanceTravel), 0.0f, IncomingWall.Entry);
}

bool UMazeHoleInTheWallComponent::BuildWallPath(int32 Direction, int32 Group, bool bScare, FWall& NewWall) const
{
    const FDirection& DirectionData = Directions[Direction];
    if (!DirectionData.Spawn.IsValid() || !DirectionData.End.IsValid())
    {
        return false;
    }
    NewWall.Direction = Direction;
    NewWall.Group = Group;
    NewWall.bScare = bScare;
    NewWall.Start = DirectionData.Spawn->GetComponentLocation();
    NewWall.End = DirectionData.End->GetComponentLocation();
    NewWall.Start.Z = PlatformCenter->GetComponentLocation().Z + WallLandingDrop;
    NewWall.End.Z = NewWall.Start.Z;
    NewWall.Forward = (NewWall.End - NewWall.Start).GetSafeNormal2D();
    NewWall.Length = FVector::Dist2D(NewWall.Start, NewWall.End);
    const float CenterTravel = FVector::DotProduct(PlatformCenter->GetComponentLocation() - NewWall.Start, NewWall.Forward);
    const float HalfWidth = GetPlatformHalfWidth(NewWall.Forward);
    NewWall.Entry = FMath::Max(0.0f, CenterTravel - HalfWidth - WallThickness * 0.5f);
    NewWall.Exit = CenterTravel + HalfWidth + WallThickness * 0.5f + 5.0f;
    NewWall.ReverseExit = FMath::Max(0.0f, NewWall.Entry - 5.0f);
    NewWall.Length = FMath::Max(NewWall.Length, NewWall.Exit);
    return !NewWall.Forward.IsNearlyZero() && NewWall.Entry >= 1.0f;
}

bool UMazeHoleInTheWallComponent::SpawnWall(FWall NewWall, int32 SolidMask)
{
    FActorSpawnParameters Params;
    Params.Owner = GetOwner();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AMazeHoleWall* Actor = GetWorld()->SpawnActor<AMazeHoleWall>(AMazeHoleWall::StaticClass(), NewWall.Start, NewWall.Forward.Rotation(), Params);
    if (!Actor)
    {
        return false;
    }
    Actor->Configure(SolidMask, WallWidth, WallHeight, TopHeight, WallThickness, WallMaterial, !NewWall.bScare);
    NewWall.Actor = Actor;
    StartWallSlide();
    Walls.Add(NewWall);
    if (WallSpawnSound)
    {
        UGameplayStatics::PlaySoundAtLocation(this, WallSpawnSound,
            Actor->GetActorLocation() + FVector(0.0, 0.0, WallHeight * 0.5f));
    }
    return true;
}

float UMazeHoleInTheWallComponent::ConfigureWallTimings(TArray<FWall>& PlannedWalls, int32 StartingWallIndex) const
{
    if (PlannedWalls.IsEmpty())
    {
        return -1.0f;
    }

    const float DropSeconds = (WallHeight + 250.0f) / 1900.0f;
    float WaveDuration = 0.0f;
    int32 ArrivalIndex = StartingWallIndex;

    for (int32 GroupIndex = 0; GroupIndex < 2; ++GroupIndex)
    {
        TArray<FWall*> GroupWalls;
        for (FWall& Wall : PlannedWalls)
        {
            if (Wall.Group == GroupIndex)
            {
                GroupWalls.Add(&Wall);
            }
        }
        if (GroupWalls.IsEmpty())
        {
            continue;
        }

        const bool bOpposingPair = GroupWalls.Num() == 2;
        if (bOpposingPair && FVector::DotProduct(GroupWalls[0]->Forward, GroupWalls[1]->Forward) >= -0.99)
        {
            return -1.0f;
        }

        // Both walls in an opposing pair use the same arrival-time target.
        // Each wall's speed is based on its own spawn-to-platform distance.
        const float ArrivalSeconds = GetWallArrivalSeconds(ArrivalIndex);
        float ForwardEndSeconds = 0.0f;
        for (FWall* Wall : GroupWalls)
        {
            Wall->Speed = Wall->Entry / ArrivalSeconds;
            const float CenterTravel = FVector::DotProduct(PlatformCenter->GetComponentLocation() - Wall->Start, Wall->Forward);
            Wall->ForwardEnd = bOpposingPair ? CenterTravel - (WallThickness + 0.5f) * 0.5f : Wall->Length;
            if (Wall->Speed <= KINDA_SMALL_NUMBER || Wall->ForwardEnd <= Wall->Entry || Wall->ForwardEnd > Wall->Length)
            {
                return -1.0f;
            }

            float EarliestEntrySeconds = ArrivalSeconds;
            if (GroupIndex > 0)
            {
                // Incoming walls may already be moving while the previous group
                // leaves the platform, but never enter its possible collision area.
                float ClearanceTravel = Wall->Entry;
                for (const FWall& PreviousWall : PlannedWalls)
                {
                    if (PreviousWall.Group < GroupIndex)
                    {
                        ClearanceTravel = FMath::Min(ClearanceTravel, GetClearanceTravel(*Wall, PreviousWall));
                    }
                }
                EarliestEntrySeconds = FMath::Max(EarliestEntrySeconds, WaveDuration + FMath::Max(0.0f, ReactionBuffer)
                    + (Wall->Entry - ClearanceTravel) / Wall->Speed);
            }

            // Offset the spawn times so opposing walls reach the contact point
            // together without changing their individual speeds.
            ForwardEndSeconds = FMath::Max(ForwardEndSeconds, EarliestEntrySeconds
                + (Wall->ForwardEnd - Wall->Entry) / Wall->Speed);
        }

        float GroupClearSeconds = 0.0f;
        for (FWall* Wall : GroupWalls)
        {
            Wall->SpawnSeconds = FMath::Max(0.0f, ForwardEndSeconds - Wall->ForwardEnd / Wall->Speed);
            Wall->ForwardEndSeconds = ForwardEndSeconds;
            Wall->ReverseEndSeconds = bOpposingPair
                ? ForwardEndSeconds + (Wall->ForwardEnd - Wall->ReverseExit) / Wall->Speed : ForwardEndSeconds;
            Wall->bOpposingPair = bOpposingPair;
            Wall->bImpactLeader = bOpposingPair && Wall == GroupWalls[0];
            GroupClearSeconds = FMath::Max(GroupClearSeconds, Wall->ReverseEndSeconds + DropSeconds);
        }

        // Count both members of a pair toward the next arrival-time reduction.
        ArrivalIndex += GroupWalls.Num();
        WaveDuration = GroupClearSeconds + 0.05f;
    }

    return WaveDuration;
}

bool UMazeHoleInTheWallComponent::IsStandaloneSuite() const
{
    return bStandalone && StandaloneTestMode != EHoleWallStandaloneTestMode::TimedGameplay;
}

bool UMazeHoleInTheWallComponent::BuildStandaloneTestCases()
{
    StandaloneCases.Reset();
    StandaloneCurrentCase = 0;
    StandaloneTotalCases = 0;
    StandaloneSuiteDuration = 0.0f;

    const bool bCoverage = StandaloneTestMode == EHoleWallStandaloneTestMode::Coverage;
    const bool bExhaustive = StandaloneTestMode == EHoleWallStandaloneTestMode::Exhaustive;
    const auto IncludesPattern = [this, bExhaustive](EHoleWallStandaloneTestMode Pattern)
        {
            return bExhaustive || StandaloneTestMode == Pattern;
        };
    const auto AddTestCase = [this](TArray<FStandaloneWall> TestWalls)
        {
            FStandaloneCase TestCase;
            TestCase.Walls = MoveTemp(TestWalls);
            StandaloneCases.Add(MoveTemp(TestCase));
        };

    if (bCoverage)
    {
        // Start with the two rebound tests with middle openings.
        for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
        {
            AddTestCase({ { FirstDirection, 0, 5 }, { FirstDirection ^ 1, 0, 5 } });
        }
        // Try both remaining shared openings for each opposing axis.
        for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
        {
            for (int32 SolidMask : { 3, 6 })
            {
                AddTestCase({ { FirstDirection, 0, SolidMask }, { FirstDirection ^ 1, 0, MirrorLaneMask(SolidMask) } });
            }
        }
        // Test each ordered perpendicular approach while the first wall clears.
        for (int32 FirstDirection = 0; FirstDirection < 4; ++FirstDirection)
        {
            const int32 PerpendicularDirection = 2 * (1 - FirstDirection / 2);
            for (int32 DirectionOffset = 0; DirectionOffset < 2; ++DirectionOffset)
            {
                AddTestCase({ { FirstDirection, 0, 5 }, { PerpendicularDirection + DirectionOffset, 1, 5 } });
            }
        }
        // All legal individual wall arrangements in all four directions.
        for (int32 Direction = 0; Direction < 4; ++Direction)
        {
            for (int32 SolidMask = 1; SolidMask <= 6; ++SolidMask)
            {
                AddTestCase({ { Direction, 0, SolidMask } });
            }
        }
        // Test each direction as the full wall in an opposing collision.
        for (int32 FullWallDirection = 0; FullWallDirection < 4; ++FullWallDirection)
        {
            AddTestCase({ { FullWallDirection, 0, 7 }, { FullWallDirection ^ 1, 0, 5 } });
        }
        // Both opposing axes with either perpendicular singleton.
        for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
        {
            const int32 PerpendicularDirection = 2 * (1 - FirstDirection / 2);
            for (int32 DirectionOffset = 0; DirectionOffset < 2; ++DirectionOffset)
            {
                AddTestCase({ { FirstDirection, 0, 5 }, { FirstDirection ^ 1, 0, 5 },
                    { PerpendicularDirection + DirectionOffset, 1, 5 } });
            }
        }
        // Both possible orders of the two perpendicular opposing pairs.
        for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
        {
            const int32 PerpendicularDirection = 2 * (1 - FirstDirection / 2);
            AddTestCase({ { FirstDirection, 0, 5 }, { FirstDirection ^ 1, 0, 5 },
                { PerpendicularDirection, 1, 5 }, { PerpendicularDirection ^ 1, 1, 5 } });
        }
    }
    else
    {
        TArray<FIntPoint> OpenPairs;
        TArray<FIntPoint> FullPairs;
        for (int32 FirstMask = 1; FirstMask <= 6; ++FirstMask)
        {
            for (int32 SecondMask = 1; SecondMask <= 6; ++SecondMask)
            {
                // Opposite walls use mirrored local lane numbers. They must share
                // at least one opening, just like the procedural wave generator.
                if ((FirstMask | MirrorLaneMask(SecondMask)) != 7)
                {
                    OpenPairs.Add(FIntPoint(FirstMask, SecondMask));
                }
            }
            FullPairs.Add(FIntPoint(7, FirstMask));
            FullPairs.Add(FIntPoint(FirstMask, 7));
        }
        TArray<FIntPoint> AllPairs = OpenPairs;
        AllPairs.Append(FullPairs);

        if (IncludesPattern(EHoleWallStandaloneTestMode::SingleWalls))
        {
            for (int32 Direction = 0; Direction < 4; ++Direction)
            {
                for (int32 SolidMask = 1; SolidMask <= 6; ++SolidMask)
                {
                    AddTestCase({ { Direction, 0, SolidMask } });
                }
            }
        }

        if (IncludesPattern(EHoleWallStandaloneTestMode::OpposingWalls))
        {
            for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
            {
                for (const FIntPoint& Pair : OpenPairs)
                {
                    AddTestCase({ { FirstDirection, 0, Pair.X }, { FirstDirection ^ 1, 0, Pair.Y } });
                }
            }
        }

        if (IncludesPattern(EHoleWallStandaloneTestMode::FullWallCollisions))
        {
            for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
            {
                for (const FIntPoint& Pair : FullPairs)
                {
                    AddTestCase({ { FirstDirection, 0, Pair.X }, { FirstDirection ^ 1, 0, Pair.Y } });
                }
            }
        }

        if (IncludesPattern(EHoleWallStandaloneTestMode::AdjacentWalls))
        {
            for (int32 FirstDirection = 0; FirstDirection < 4; ++FirstDirection)
            {
                const int32 PerpendicularDirection = 2 * (1 - FirstDirection / 2);
                for (int32 DirectionOffset = 0; DirectionOffset < 2; ++DirectionOffset)
                {
                    for (int32 FirstMask = 1; FirstMask <= 6; ++FirstMask)
                    {
                        for (int32 SecondMask = 1; SecondMask <= 6; ++SecondMask)
                        {
                            AddTestCase({ { FirstDirection, 0, FirstMask },
                                { PerpendicularDirection + DirectionOffset, 1, SecondMask } });
                        }
                    }
                }
            }
        }

        if (IncludesPattern(EHoleWallStandaloneTestMode::ThreeWalls))
        {
            for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
            {
                const int32 PerpendicularDirection = 2 * (1 - FirstDirection / 2);
                for (int32 DirectionOffset = 0; DirectionOffset < 2; ++DirectionOffset)
                {
                    for (const FIntPoint& Pair : AllPairs)
                    {
                        for (int32 SolidMask = 1; SolidMask <= 6; ++SolidMask)
                        {
                            AddTestCase({ { FirstDirection, 0, Pair.X }, { FirstDirection ^ 1, 0, Pair.Y },
                                { PerpendicularDirection + DirectionOffset, 1, SolidMask } });
                        }
                    }
                }
            }
        }

        if (IncludesPattern(EHoleWallStandaloneTestMode::FourWalls))
        {
            for (int32 FirstDirection = 0; FirstDirection < 4; FirstDirection += 2)
            {
                const int32 PerpendicularDirection = 2 * (1 - FirstDirection / 2);
                for (const FIntPoint& FirstPair : AllPairs)
                {
                    // Only the first group can contain a full wall in a normal wave.
                    for (const FIntPoint& SecondPair : OpenPairs)
                    {
                        AddTestCase({ { FirstDirection, 0, FirstPair.X }, { FirstDirection ^ 1, 0, FirstPair.Y },
                            { PerpendicularDirection, 1, SecondPair.X }, { PerpendicularDirection ^ 1, 1, SecondPair.Y } });
                    }
                }
            }
        }
    }

    StandaloneTotalCases = StandaloneCases.Num();
    if (StandaloneStartCase < 1 || StandaloneStartCase > StandaloneTotalCases || StandaloneCaseLimit < 0)
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: invalid standalone start case or case limit. Available cases: %d."), StandaloneTotalCases);
        return false;
    }

    StandaloneNextCaseIndex = StandaloneStartCase - 1;
    const int32 AvailableCases = StandaloneTotalCases - StandaloneNextCaseIndex;
    const int32 SelectedCases = StandaloneCaseLimit == 0 ? AvailableCases : FMath::Min(AvailableCases, StandaloneCaseLimit);
    StandaloneEndCaseIndex = StandaloneNextCaseIndex + SelectedCases;

    // Estimate the countdown from the selected cases rather than stopping them
    // when the normal easy or hard timer expires.
    int32 ArrivalIndex = 0;
    StandaloneSuiteDuration = FinalScareSeconds;
    for (int32 CaseIndex = StandaloneNextCaseIndex; CaseIndex < StandaloneEndCaseIndex; ++CaseIndex)
    {
        TArray<FWall> PlannedWalls;
        const bool bValidPaths = BuildStandaloneWallPlan(StandaloneCases[CaseIndex], PlannedWalls);
        const float Duration = bValidPaths ? ConfigureWallTimings(PlannedWalls, ArrivalIndex) : -1.0f;
        if (Duration <= 0.0f)
        {
            UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: standalone case %d has invalid wall paths."), CaseIndex + 1);
            return false;
        }
        StandaloneSuiteDuration += Duration;
        ArrivalIndex += PlannedWalls.Num();
    }

    SecondsRemaining = StandaloneSuiteDuration;
    LastDisplaySeconds = INDEX_NONE;
    UpdateTimer();
    UE_LOG(LogTemp, Display, TEXT("Hole in the Wall: standalone suite ready. Cases %d through %d of %d."), StandaloneStartCase,
        StandaloneEndCaseIndex, StandaloneTotalCases);
    return true;
}

bool UMazeHoleInTheWallComponent::BuildStandaloneWallPlan(const FStandaloneCase& TestCase, TArray<FWall>& PlannedWalls) const
{
    PlannedWalls.Reset();
    for (const FStandaloneWall& TestWall : TestCase.Walls)
    {
        FWall NewWall;
        if (!BuildWallPath(TestWall.Direction, TestWall.Group, false, NewWall))
        {
            return false;
        }
        NewWall.SolidMask = TestWall.SolidMask;
        PlannedWalls.Add(NewWall);
    }
    return !PlannedWalls.IsEmpty();
}

void UMazeHoleInTheWallComponent::QueueWallPlan(TArray<FWall>& PlannedWalls)
{
    PendingWalls = MoveTemp(PlannedWalls);
    PendingWalls.Sort([](const FWall& FirstWall, const FWall& SecondWall)
        {
            return FirstWall.SpawnSeconds < SecondWall.SpawnSeconds;
        });

    ++WaveNumber;
    ScheduledWallCount += PendingWalls.Num();
    WaveElapsed = 0.0f;
    WaveSpawnRetryDelay = 0.0f;
    UpdateIndicators();
}

void UMazeHoleInTheWallComponent::SpawnStandaloneTestCase()
{
    if (StandaloneNextCaseIndex >= StandaloneEndCaseIndex)
    {
        return;
    }

    TArray<FWall> PlannedWalls;
    const FStandaloneCase& TestCase = StandaloneCases[StandaloneNextCaseIndex];
    if (!BuildStandaloneWallPlan(TestCase, PlannedWalls) || ConfigureWallTimings(PlannedWalls, ScheduledWallCount) <= 0.0f)
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: standalone case %d could not be scheduled."), StandaloneNextCaseIndex + 1);
        Fail();
        return;
    }

    StandaloneCurrentCase = StandaloneNextCaseIndex + 1;
    ++StandaloneNextCaseIndex;

    FString Description;
    for (const FStandaloneWall& TestWall : TestCase.Walls)
    {
        if (!Description.IsEmpty())
        {
            Description += TEXT(", ");
        }
        Description += FString::Printf(TEXT("%s mask %d group %d"), DirectionNames[TestWall.Direction], TestWall.SolidMask, TestWall.Group + 1);
    }
    UE_LOG(LogTemp, Display, TEXT("Hole in the Wall: standalone case %d/%d - %s."), StandaloneCurrentCase, StandaloneTotalCases, *Description);

    QueueWallPlan(PlannedWalls);
}

void UMazeHoleInTheWallComponent::SpawnWave(bool bScare)
{
    if (!Walls.IsEmpty() || !PendingWalls.IsEmpty())
    {
        return;
    }
    if (bScare)
    {
        WaveElapsed = 0.0f;
        for (int32 DirectionIndex = 0; DirectionIndex < 4; ++DirectionIndex)
        {
            FWall NewWall;
            if (BuildWallPath(DirectionIndex, 0, true, NewWall))
            {
                SpawnWall(NewWall, 7);
            }
        }
        UpdateIndicators();
        return;
    }

    if (IsStandaloneSuite())
    {
        SpawnStandaloneTestCase();
        return;
    }

    const bool bHard = Phase == EHoleWallPhase::Hard;
    int32 WallCount = WaveNumber == 0 ? 1 : bHard && !bHadHardFour ? 4 : Random.RandRange(1, bHard ? 4 : 2);
    const float Reserve = (bHard || !bHardRun) ? FinalScareSeconds : 0.0f;
    const float AvailableTime = PhaseRemaining - Reserve;

    const int32 FirstDirection = Random.RandRange(0, 3);
    const int32 OppositeDirection = FirstDirection ^ 1;
    const int32 PerpendicularDirection = 2 * (1 - FirstDirection / 2) + Random.RandRange(0, 1);
    const int32 DirectionOrder[] = { FirstDirection, OppositeDirection, PerpendicularDirection, PerpendicularDirection ^ 1 };
    bool bStaggered = WallCount == 2 && Random.RandRange(0, 2) == 0;

    TArray<FWall> PlannedWalls;
    bool bValidPaths = true;
    for (int32 WallIndex = 0; WallIndex < WallCount; ++WallIndex)
    {
        const int32 Direction = bStaggered && WallIndex == 1 ? PerpendicularDirection : DirectionOrder[WallIndex];
        const int32 Group = bStaggered ? WallIndex : WallIndex / 2;
        FWall NewWall;
        if (!BuildWallPath(Direction, Group, false, NewWall))
        {
            bValidPaths = false;
            break;
        }
        PlannedWalls.Add(NewWall);
    }

    const float PlannedDuration = bValidPaths ? ConfigureWallTimings(PlannedWalls, ScheduledWallCount) : -1.0f;
    if (PlannedDuration <= 0.0f || PlannedDuration > AvailableTime)
    {
        // Use a shorter single-wall wave when a larger pattern cannot finish before
        // the difficulty transition or final scare. Never spawn a wall just to park it.
        PlannedWalls.Reset();
        WallCount = 1;
        bStaggered = false;
        for (int32 Direction : DirectionOrder)
        {
            FWall NewWall;
            if (!BuildWallPath(Direction, 0, false, NewWall))
            {
                continue;
            }
            PlannedWalls.Add(NewWall);
            const float SingleDuration = ConfigureWallTimings(PlannedWalls, ScheduledWallCount);
            if (SingleDuration > 0.0f && SingleDuration <= AvailableTime)
            {
                break;
            }
            PlannedWalls.Reset();
        }
        if (PlannedWalls.IsEmpty())
        {
            WaveSpawnRetryDelay = 0.25f;
            return;
        }
    }

    const int32 NextWaveNumber = WaveNumber + 1;
    const int32 FirstGroupLane = Random.RandRange(0, 2);
    const int32 SecondGroupLane = Random.RandRange(0, 2);
    const bool bFull = WallCount >= 2 && !bStaggered && NextWaveNumber > 2 && Random.RandRange(0, bHard ? 2 : 4) == 0;
    const int32 FullWallIndex = bFull ? Random.RandRange(0, 1) : INDEX_NONE;
    for (int32 WallIndex = 0; WallIndex < PlannedWalls.Num(); ++WallIndex)
    {
        const int32 Lane = PlannedWalls[WallIndex].Group == 0 ? FirstGroupLane : SecondGroupLane;
        const int32 LocalLane = !bStaggered && WallIndex % 2 == 1 ? 2 - Lane : Lane;
        PlannedWalls[WallIndex].SolidMask = WallIndex == FullWallIndex ? 7 : RandomPattern(Random, LocalLane);
    }

    QueueWallPlan(PlannedWalls);
    if (bHard && WallCount == 4)
    {
        bHadHardFour = true;
    }
}

void UMazeHoleInTheWallComponent::PlayLanding(const FWall& Wall)
{
    if (LandingSound && Wall.Actor.IsValid())
    {
        UGameplayStatics::PlaySoundAtLocation(this, LandingSound, Wall.Actor->GetActorLocation());
    }
    if (LandingShake && ShakeCooldown <= 0.0f && ActivePlayer.IsValid())
    {
        if (APlayerController* PlayerController = Cast<APlayerController>(ActivePlayer->GetController()))
        {
            PlayerController->ClientStartCameraShake(LandingShake, LandingShakeScale);
            ShakeCooldown = 0.25f;
        }
    }
}

void UMazeHoleInTheWallComponent::StartWallSlide()
{
    if (!WallSlideSound || SlideAudio.IsValid() || !PlatformCenter.IsValid())
    {
        return;
    }

    // One room-wide loop remains active across consecutive waves. Spawn,
    // landing, impact and drop cues still play at their individual walls.
    SlideAudio = UGameplayStatics::SpawnSoundAttached(WallSlideSound, PlatformCenter.Get(),
        NAME_None, FVector(0.0, 0.0, WallHeight * 0.5f), EAttachLocation::KeepRelativeOffset,
        true, 1.0f, 1.0f, 0.0f, nullptr, nullptr, true);
}

void UMazeHoleInTheWallComponent::StopWallSlide(float FadeSeconds)
{
    if (UAudioComponent* Slide = SlideAudio.Get())
    {
        if (FadeSeconds > 0.0f)
        {
            Slide->FadeOut(FadeSeconds, 0.0f);
        }
        else
        {
            Slide->Stop();
        }
    }
    SlideAudio.Reset();
}

bool UMazeHoleInTheWallComponent::PushPlayer(FWall& Wall, float NewTravelDistance, float NewLandingDistance)
{
    ACharacter* Player = Cast<ACharacter>(ActivePlayer.Get());
    AMazeHoleWall* Actor = Wall.Actor.Get();
    if (!Player || !Actor || Wall.bScare || Wall.bDropping)
    {
        return true;
    }
    UCapsuleComponent* Capsule = Player->GetCapsuleComponent();
    const float Radius = Capsule->GetScaledCapsuleRadius();
    const FVector Position = Capsule->GetComponentLocation();
    const FVector Right = Actor->GetActorRightVector();
    const FVector Target = Wall.Start + Wall.Forward * NewTravelDistance - FVector(0, 0, NewLandingDistance);
    const float FootZ = Position.Z - Capsule->GetScaledCapsuleHalfHeight();
    const float HeadZ = Position.Z + Capsule->GetScaledCapsuleHalfHeight();
    if (HeadZ <= Target.Z || FootZ >= Target.Z + WallHeight)
    {
        return true;
    }
    const float Lateral = FVector::DotProduct(Position - Target, Right);
    const float LaneWidth = WallWidth / 3.0f;
    bool bSolid = HeadZ > Target.Z + WallHeight - TopHeight && FMath::Abs(Lateral) < WallWidth * 0.5f + Radius;
    for (int32 Lane = 0; Lane < 3; ++Lane)
    {
        const float LaneCenter = (Lane - 1) * LaneWidth;
        if (Actor->IsLaneSolid(Lane) && FMath::Abs(Lateral - LaneCenter) < LaneWidth * 0.5f + Radius)
        {
            bSolid = true;
        }
    }
    if (!bSolid)
    {
        return true;
    }
    const FVector Direction = Wall.bReverse ? -Wall.Forward : Wall.Forward;
    const float Axial = FVector::DotProduct(Position - Target, Direction);
    const float OldAxial = FVector::DotProduct(Position - Actor->GetActorLocation(), Direction);
    const float Required = WallThickness * 0.5f + Radius + 1.0f;
    if (Axial >= Required || Axial <= -Required || OldAxial < -Required)
    {
        return true;
    }
    const float Push = Required - Axial;
    Capsule->IgnoreActorWhenMoving(Actor, true);
    FHitResult Hit;
    Player->SetActorLocation(Player->GetActorLocation() + Direction * Push, true, &Hit);
    Capsule->IgnoreActorWhenMoving(Actor, false);
    return FVector::DotProduct(Capsule->GetComponentLocation() - Target, Direction) >= Required - 2.0f;
}

void UMazeHoleInTheWallComponent::AdvanceWalls(float DeltaTime)
{
    if (Walls.IsEmpty() && PendingWalls.IsEmpty())
    {
        return;
    }

    WaveElapsed += DeltaTime;
    while (!PendingWalls.IsEmpty() && PendingWalls[0].SpawnSeconds <= WaveElapsed + KINDA_SMALL_NUMBER)
    {
        const FWall NewWall = PendingWalls[0];
        PendingWalls.RemoveAt(0);
        if (!SpawnWall(NewWall, NewWall.SolidMask))
        {
            // Never leave an unpaired full wall if one of its partners failed to spawn.
            ClearWalls();
            UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: scheduled wall could not spawn."));
            if (IsStandaloneSuite())
            {
                Fail();
                return;
            }
            WaveSpawnRetryDelay = 0.5f;
            return;
        }
    }

    for (FWall& Wall : Walls)
    {
        AMazeHoleWall* Actor = Wall.Actor.Get();
        if (!Actor)
        {
            continue;
        }

        if (Wall.bScare)
        {
            const float Progress = FMath::Clamp(1.0f - PhaseRemaining / FMath::Max(0.1f, FinalScareSeconds), 0.0f, 1.0f);
            Wall.Travel = FMath::Max(0.0f, Wall.Entry - 80.0f) * Progress;
        }
        else if (Wall.bDropping)
        {
            Wall.Drop += 1900.0f * DeltaTime;
            if (Wall.Drop >= WallHeight + 250.0f)
            {
                Actor->Destroy();
                Wall.Actor.Reset();
                continue;
            }
        }
        else
        {
            const float EndSeconds = Wall.bReverse ? Wall.ReverseEndSeconds : Wall.ForwardEndSeconds;
            const bool bReachedEnd = WaveElapsed >= EndSeconds - KINDA_SMALL_NUMBER;
            float NewTravelDistance = Wall.Travel;

            if (Wall.bReverse)
            {
                NewTravelDistance = bReachedEnd ? Wall.ReverseExit : FMath::Max(Wall.ReverseExit,
                    Wall.ForwardEnd - FMath::Max(0.0f, WaveElapsed - Wall.ForwardEndSeconds) * Wall.Speed);
            }
            else
            {
                NewTravelDistance = bReachedEnd ? Wall.ForwardEnd : FMath::Min(Wall.ForwardEnd,
                    FMath::Max(0.0f, WaveElapsed - Wall.SpawnSeconds) * Wall.Speed);
            }

            const float EntrySeconds = Wall.SpawnSeconds + Wall.Entry / Wall.Speed;
            if (!Wall.bLanded && WaveElapsed >= EntrySeconds)
            {
                const float LandingProgress = FMath::Clamp((WaveElapsed - EntrySeconds) / FMath::Max(0.01f, LandingSeconds), 0.0f, 1.0f);
                Wall.Landing = WallLandingDrop * LandingProgress;
                if (LandingProgress >= 1.0f)
                {
                    Wall.bLanded = true;
                    PlayLanding(Wall);
                }
            }

            if (!PushPlayer(Wall, NewTravelDistance, Wall.Landing))
            {
                Fail();
                return;
            }
            Wall.Travel = NewTravelDistance;

            if (bReachedEnd)
            {
                if (!Wall.bReverse && Wall.bOpposingPair)
                {
                    // Both walls in a pair reach their contact position on the same
                    // substep. Reverse on the following substep without an impact pause.
                    Wall.bReverse = true;
                    if (Wall.bImpactLeader && WallImpactSound)
                    {
                        UGameplayStatics::PlaySoundAtLocation(this, WallImpactSound,
                            PlatformCenter->GetComponentLocation() + FVector(0.0, 0.0, WallHeight * 0.5f));
                    }
                }
                else
                {
                    Wall.bDropping = true;
                    Actor->DisableWallCollision();
                    if (WallDropSound)
                    {
                        UGameplayStatics::PlaySoundAtLocation(this, WallDropSound, Actor->GetActorLocation());
                    }
                }
            }
        }

        Actor->SetActorLocation(Wall.Start + Wall.Forward * Wall.Travel - FVector(0.0, 0.0, Wall.Landing + Wall.Drop), false);
    }

    const int32 PreviousCount = Walls.Num();
    Walls.RemoveAll([](const FWall& Wall)
        {
            return !Wall.Actor.IsValid();
        });
    if (PreviousCount != Walls.Num())
    {
        UpdateIndicators();
    }
}

float UMazeHoleInTheWallComponent::GetWallStepDuration(float RemainingSeconds) const
{
    float Step = FMath::Min(RemainingSeconds, 1.0f / 120.0f);

    // Split the movement step at each scheduled spawn, impact and reverse exit.
    // This prevents a wall from overshooting its contact point at high speed.
    if (!PendingWalls.IsEmpty())
    {
        const float UntilSpawn = PendingWalls[0].SpawnSeconds - WaveElapsed;
        if (UntilSpawn > KINDA_SMALL_NUMBER)
        {
            Step = FMath::Min(Step, UntilSpawn);
        }
    }

    for (const FWall& Wall : Walls)
    {
        if (!Wall.Actor.IsValid() || Wall.bScare || Wall.bDropping)
        {
            continue;
        }
        const float EndSeconds = Wall.bReverse ? Wall.ReverseEndSeconds : Wall.ForwardEndSeconds;
        const float UntilEnd = EndSeconds - WaveElapsed;
        if (UntilEnd > KINDA_SMALL_NUMBER)
        {
            Step = FMath::Min(Step, UntilEnd);
        }
    }

    return Step;
}

void UMazeHoleInTheWallComponent::ClearWalls(bool bStopSlidingSound)
{
    if (bStopSlidingSound)
    {
        StopWallSlide();
    }
    for (FWall& Wall : Walls)
    {
        if (Wall.Actor.IsValid())
        {
            Wall.Actor->Destroy();
        }
    }
    Walls.Reset();
    PendingWalls.Reset();
    UpdateIndicators();
}

void UMazeHoleInTheWallComponent::StartCompletion()
{
    Phase = EHoleWallPhase::Completion;
    SecondsRemaining = 0.0f;
    UpdateTimer();
    // The scare walls remain visible for the completion sequence. They retract
    // towards their original openings during this phase with collision disabled.
    for (FWall& Wall : Walls)
    {
        if (Wall.Actor.IsValid())
        {
            Wall.Actor->DisableWallCollision();
            if (Wall.Travel > KINDA_SMALL_NUMBER)
            {
                StartWallSlide();
            }
        }
    }
    LockMovement();
    SetIndicatorsPowered(false);
    OnCompletionRequested.Broadcast();
}

bool UMazeHoleInTheWallComponent::FinishCompletion()
{
    if (Phase != EHoleWallPhase::Completion || bSpikeLossPending || !PlatformMesh.IsValid() || !ExitMesh.IsValid())
    {
        return false;
    }
    if (FMath::Abs(PlatformMesh->Bounds.GetBox().Max.Z - PlatformEntryZ) > 35.0f
        || FVector::DistSquared2D(ExitMesh->GetComponentLocation(), ExitRetractedLocation) < FMath::Square(100.0))
    {
        UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: FinishCompletion requires the raised platform and extended bridge."));
        return false;
    }
    ClearWalls();
    if (ExitMesh.IsValid())
    {
        ExitMesh->SetHiddenInGame(false);
        ExitMesh->SetCollisionProfileName(TEXT("BlockAll"));
    }
    bExitReady = true;
    if (!bStandalone)
    {
        UMazePuzzleComponent* Puzzle = GetOwner()->FindComponentByClass<UMazePuzzleComponent>();
        if (!Puzzle || !Puzzle->CompletePuzzle())
        {
            bExitReady = false;
            UE_LOG(LogTemp, Error, TEXT("Hole in the Wall: maze completion registration failed."));
            return false;
        }
    }
    Phase = EHoleWallPhase::Completed;
    UnlockMovement();
    RestoreCards();
    SetComponentTickEnabled(false);
    return true;
}

void UMazeHoleInTheWallComponent::Fail()
{
    if (Phase == EHoleWallPhase::Failed || Phase == EHoleWallPhase::Completed)
    {
        return;
    }
    Phase = EHoleWallPhase::Failed;
    ClearWalls();
    SetIndicatorsPowered(false);
    UnlockMovement();
    RestoreCards();
    SetComponentTickEnabled(false);
    OnFailed.Broadcast();
    if (ABaseGameMode* Mode = Cast<ABaseGameMode>(UGameplayStatics::GetGameMode(this)))
    {
        Mode->TriggerLose();
    }
}

void UMazeHoleInTheWallComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    const ABaseGameMode* Mode = Cast<ABaseGameMode>(UGameplayStatics::GetGameMode(this));
    if (!ActivePlayer.IsValid() || (Mode && Mode->IsGameOver()))
    {
        ClearWalls();
        UnlockMovement();
        RestoreCards();
        SetComponentTickEnabled(false);
        return;
    }
    ShakeCooldown = FMath::Max(0.0f, ShakeCooldown - DeltaTime);
    if (Phase == EHoleWallPhase::Intro)
    {
        return;
    }
    if (Phase == EHoleWallPhase::Completion)
    {
        for (FWall& Wall : Walls)
        {
            if (Wall.Actor.IsValid())
            {
                Wall.Travel = FMath::Max(0.0f, Wall.Travel - 2200.0f * DeltaTime);
                Wall.Actor->SetActorLocation(Wall.Start + Wall.Forward * Wall.Travel, false);
                if (Wall.Travel <= 0.0f)
                {
                    Wall.Actor->Destroy();
                    Wall.Actor.Reset();
                }
            }
        }
        Walls.RemoveAll([](const FWall& Wall)
            {
                return !Wall.Actor.IsValid();
            });
        if (Walls.IsEmpty())
        {
            StopWallSlide(0.08f);
        }
        return;
    }
    if (Phase == EHoleWallPhase::HardTransition)
    {
        TransitionElapsed += DeltaTime;
        const bool bBlink = TransitionElapsed >= 0.25f && TransitionElapsed < 0.45f;
        if (bBlink && !bIndicatorsPowered)
        {
            PlayPowerTest();
        }
        SetIndicatorsPowered(bBlink || TransitionElapsed >= 0.65f);
        if (TransitionElapsed >= 0.65f)
        {
            Phase = EHoleWallPhase::Hard;
            PhaseRemaining = AdditionalHardSeconds;
            WaveElapsed = 0.0f;
            WaveSpawnRetryDelay = 0.0f;
        }
    }
    const ACharacter* Character = Cast<ACharacter>(ActivePlayer.Get());
    const double FeetZ = ActivePlayer->GetActorLocation().Z - (Character ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.0);
    if (Phase == EHoleWallPhase::HardTransition)
    {
        return;
    }
    if (Phase != EHoleWallPhase::Easy && Phase != EHoleWallPhase::Hard && Phase != EHoleWallPhase::FinalScare)
    {
        return;
    }
    const bool bStandaloneSuite = IsStandaloneSuite();
    const float MinimumRemaining = bStandaloneSuite && Phase != EHoleWallPhase::FinalScare ? FinalScareSeconds : 0.0f;
    PhaseRemaining = FMath::Max(MinimumRemaining, PhaseRemaining - DeltaTime);
    SecondsRemaining = PhaseRemaining + (!bStandaloneSuite && Phase == EHoleWallPhase::Easy && bHardRun ? AdditionalHardSeconds : 0.0f);
    UpdateTimer();
    if (!bStandaloneSuite && Phase == EHoleWallPhase::Easy && bHardRun && PhaseRemaining <= 0.0f)
    {
        ClearWalls();
        Phase = EHoleWallPhase::HardTransition;
        TransitionElapsed = 0.0f;
        SetIndicatorsPowered(false);
        return;
    }
    const bool bStandaloneSuiteFinished = bStandaloneSuite && Phase != EHoleWallPhase::FinalScare
        && StandaloneNextCaseIndex >= StandaloneEndCaseIndex && Walls.IsEmpty() && PendingWalls.IsEmpty();
    const bool bTimedRunFinished = !bStandaloneSuite
        && (Phase == EHoleWallPhase::Hard || (Phase == EHoleWallPhase::Easy && !bHardRun)) && PhaseRemaining <= FinalScareSeconds;
    if (bStandaloneSuiteFinished || bTimedRunFinished)
    {
        // The scare starts immediately, so retain the existing movement loop.
        ClearWalls(false);
        Phase = EHoleWallPhase::FinalScare;
        if (bStandaloneSuiteFinished)
        {
            PhaseRemaining = FinalScareSeconds;
            SecondsRemaining = FinalScareSeconds;
            UpdateTimer();
            UE_LOG(LogTemp, Display, TEXT("Hole in the Wall: all selected standalone cases completed."));
        }
        SpawnWave(true);
        if (Walls.IsEmpty())
        {
            StopWallSlide();
        }
    }
    if (Phase == EHoleWallPhase::FinalScare && PhaseRemaining <= 0.0f)
    {
        // A player already falling cannot win by running out the timer.
        if (FeetZ < PlatformCenter->GetComponentLocation().Z - 50.0
            || (Character && !Character->GetCharacterMovement()->IsMovingOnGround()))
        {
            // The final walls are waiting for the player to land or fail.
            // Do not leave the sliding sound running while stationary.
            StopWallSlide();
            return;
        }
        StartCompletion();
        return;
    }
    if (Walls.IsEmpty() && PendingWalls.IsEmpty() && Phase != EHoleWallPhase::FinalScare)
    {
        WaveSpawnRetryDelay = FMath::Max(0.0f, WaveSpawnRetryDelay - DeltaTime);
        if (WaveSpawnRetryDelay <= 0.0f)
        {
            SpawnWave(false);
        }
    }
    // Short substeps keep fast moving solid panels from tunneling through a pawn.
    float Remaining = DeltaTime;
    while (Remaining > KINDA_SMALL_NUMBER && Phase != EHoleWallPhase::Failed)
    {
        const float Step = GetWallStepDuration(Remaining);
        AdvanceWalls(Step);
        Remaining -= Step;
    }
}

void UMazeHoleInTheWallComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(SpikeLossTimer);
    }
    if (IsValid(SpikeCollision))
    {
        SpikeCollision->OnComponentBeginOverlap.RemoveDynamic(this, &UMazeHoleInTheWallComponent::OnSpikeOverlap);
        SpikeCollision->DestroyComponent();
        SpikeCollision = nullptr;
    }
    ClearWalls();
    UnlockMovement();
    RestoreCards();
    if (IsValid(InteractionTarget))
    {
        InteractionTarget->Destroy();
        InteractionTarget = nullptr;
    }
    if (IsValid(GeneratedSpikes))
    {
        GeneratedSpikes->DestroyComponent();
        GeneratedSpikes = nullptr;
    }
    Super::EndPlay(Reason);
}