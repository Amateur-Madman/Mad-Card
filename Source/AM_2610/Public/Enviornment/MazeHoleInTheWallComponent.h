// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Utility/Interactable.h"
#include "TimerManager.h"
#include "MazeHoleInTheWallComponent.generated.h"

class ACharacter;
class APawn;
class APlayerController;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UInstancedStaticMeshComponent;
class UBoxComponent;
class USceneComponent;
class USphereComponent;
class UTextRenderComponent;
class USoundBase;
class UAudioComponent;
class UCameraShakeBase;

UENUM(BlueprintType)
enum class EHoleWallPhase : uint8
{
    Idle,
    Intro,
    Easy,
    HardTransition,
    Hard,
    FinalScare,
    Completion,
    Completed,
    Failed
};

UENUM(BlueprintType)
enum class EHoleWallStandaloneTestMode : uint8
{
    Coverage,
    Exhaustive,
    SingleWalls,
    OpposingWalls,
    FullWallCollisions,
    AdjacentWalls,
    ThreeWalls,
    FourWalls,
    TimedGameplay
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FHoleWallSequenceEvent);

UCLASS()
class AM_2610_API AMazeHoleWall : public AActor
{
    GENERATED_BODY()

public:
    AMazeHoleWall();
    void Configure(int32 SolidMask, float Width, float Height, float TopHeight,
        float Thickness, UMaterialInterface* Material, bool bCollides);
    bool IsLaneSolid(int32 Lane) const { return (SolidLaneMask & (1 << Lane)) != 0; }
    void DisableWallCollision();

private:
    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Blocks;
    int32 SolidLaneMask = 0;
};

// An invisible interaction target attaches to the room's existing button mesh.
UCLASS()
class AM_2610_API AMazeHoleWallButton : public AActor, public IInteractable
{
    GENERATED_BODY()

public:
    AMazeHoleWallButton();
    virtual bool CanInteract_Implementation(AActor* Interactor) override;
    virtual FInteractPrompt GetInteractPrompt_Implementation(AActor* Interactor) override;
    virtual void Interact_Implementation(AActor* Interactor) override;
    void SetEnabled(bool bEnabled);

private:
    UPROPERTY()
    TObjectPtr<USphereComponent> Range;
};

UCLASS(ClassGroup = (Maze), meta = (BlueprintSpawnableComponent))
class AM_2610_API UMazeHoleInTheWallComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UMazeHoleInTheWallComponent();

    // Extra focus space around the visible start button, in world centimeters.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Interaction", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "50.0"))
    float ButtonAimPadding = 15.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Testing")
    bool bAllowStandaloneTesting = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Testing")
    bool bStandaloneHard = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Testing")
    EHoleWallStandaloneTestMode StandaloneTestMode = EHoleWallStandaloneTestMode::Coverage;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Testing", meta = (ClampMin = "1"))
    int32 StandaloneStartCase = 1;

    // Zero runs all cases from the starting case. One isolates a single case.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Testing", meta = (ClampMin = "0"))
    int32 StandaloneCaseLimit = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Testing")
    int32 StandaloneSeed = 1;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Hole In The Wall|Testing")
    int32 StandaloneCurrentCase = 0;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Hole In The Wall|Testing")
    int32 StandaloneTotalCases = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Wall", meta = (ClampMin = "1.0"))
    float WallWidth = 1275.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Wall", meta = (ClampMin = "1.0"))
    float WallHeight = 400.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Wall", meta = (ClampMin = "1.0"))
    float TopHeight = 100.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Wall", meta = (ClampMin = "1.0"))
    float WallThickness = 50.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Wall", meta = (ClampMin = "0.0"))
    float WallLandingDrop = 18.54f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Wall", meta = (ClampMin = "0.01"))
    float LandingSeconds = 0.15f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Wall")
    TObjectPtr<UMaterialInterface> WallMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Difficulty", meta = (ClampMin = "10.0"))
    float EasySeconds = 60.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Difficulty", meta = (ClampMin = "10.0"))
    float AdditionalHardSeconds = 60.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Difficulty", meta = (ClampMin = "0.1"))
    float StartingWallArrivalSeconds = 2.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Difficulty", meta = (ClampMin = "0.1"))
    float MinimumWallArrivalSeconds = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Difficulty", meta = (ClampMin = "0.0"))
    float WallArrivalSecondsDecrease = 0.1f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Difficulty", meta = (ClampMin = "0.0"))
    float ReactionBuffer = 0.8f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Difficulty", meta = (ClampMin = "1.0"))
    float FinalScareSeconds = 3.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Indicators")
    int32 IndicatorMaterialIndex = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Indicators")
    FName IndicatorColorParameter = TEXT("EmissiveColor");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Indicators")
    FName IndicatorIntensityParameter = TEXT("EmissiveIntensity");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Indicators")
    float IndicatorIntensity = 5.0f;
    // Optional material overrides for fixtures whose existing material has no parameters.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Indicators")
    TObjectPtr<UMaterialInterface> RedMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Indicators")
    TObjectPtr<UMaterialInterface> GreenMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Indicators")
    TObjectPtr<UMaterialInterface> OffMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Spikes")
    TObjectPtr<UStaticMesh> SpikeMesh;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Spikes")
    TObjectPtr<UMaterialInterface> SpikeMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Spikes", meta = (ClampMin = "25.0"))
    float SpikeSpacing = 125.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Spikes", meta = (ClampMin = "5.0"))
    float SpikeHeight = 150.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    TObjectPtr<USoundBase> WallSpawnSound;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    TObjectPtr<USoundBase> WallSlideSound;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    TObjectPtr<USoundBase> LandingSound;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    TObjectPtr<USoundBase> WallImpactSound;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    TObjectPtr<USoundBase> WallDropSound;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    TObjectPtr<USoundBase> PowerTestSound;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    TSubclassOf<UCameraShakeBase> LandingShake;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hole In The Wall|Audio")
    float LandingShakeScale = 0.1f;

    UPROPERTY(BlueprintAssignable, Category = "Hole In The Wall|Sequence")
    FHoleWallSequenceEvent OnIntroRequested;

    UPROPERTY(BlueprintAssignable, Category = "Hole In The Wall|Sequence")
    FHoleWallSequenceEvent OnCompletionRequested;

    UPROPERTY(BlueprintAssignable, Category = "Hole In The Wall|Sequence")
    FHoleWallSequenceEvent OnFailed;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Hole In The Wall|State")
    EHoleWallPhase Phase = EHoleWallPhase::Idle;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Hole In The Wall|State")
    float SecondsRemaining = 0.0f;

    bool PrepareRun(int32 Seed, bool bHard);
    bool CanStart(APawn* Player) const;
    bool IsAimingAtButton(APawn* Player) const;
    bool IsReadyToComplete() const { return Phase == EHoleWallPhase::Completion && bExitReady; }

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    bool StartIntro(APawn* Player);

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    void RevealSpikes();

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    void SetIndicatorsPowered(bool bPowered);

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    void PlayPowerTest();

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    bool FinishIntro();

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    void SetGuidesVisible(bool bVisible);

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    void SetExitPathVisible(bool bVisible);

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    void SetPitLightsIntensity(float Intensity);

    UFUNCTION(BlueprintCallable, Category = "Hole In The Wall|Sequence")
    bool FinishCompletion();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    struct FDirection
    {
        TWeakObjectPtr<USceneComponent> Spawn;
        TWeakObjectPtr<USceneComponent> End;
        TWeakObjectPtr<UStaticMeshComponent> Indicator;
        TWeakObjectPtr<UMaterialInstanceDynamic> IndicatorMaterialInstance;
    };
    struct FWall
    {
        TWeakObjectPtr<AMazeHoleWall> Actor;
        FVector Start = FVector::ZeroVector;
        FVector End = FVector::ZeroVector;
        FVector Forward = FVector::ForwardVector;
        float Travel = 0.0f;
        float Length = 0.0f;
        float Entry = 0.0f;
        float Exit = 0.0f;
        float ReverseExit = 0.0f;
        float Landing = 0.0f;
        float Drop = 0.0f;
        float ForwardEnd = 0.0f;
        float Speed = 0.0f;
        float SpawnSeconds = 0.0f;
        float ForwardEndSeconds = 0.0f;
        float ReverseEndSeconds = 0.0f;
        int32 SolidMask = 0;
        int32 Direction = 0;
        int32 Group = 0;
        bool bLanded = false;
        bool bReverse = false;
        bool bDropping = false;
        bool bScare = false;
        bool bImpactLeader = false;
        bool bOpposingPair = false;
    };

    struct FStandaloneWall
    {
        int32 Direction = 0;
        int32 Group = 0;
        int32 SolidMask = 0;
    };
    struct FStandaloneCase
    {
        TArray<FStandaloneWall> Walls;
    };

    FDirection Directions[4];

    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInstanceDynamic>> IndicatorMaterials;
    TArray<FWall> Walls;
    TArray<FWall> PendingWalls;
    TWeakObjectPtr<UAudioComponent> SlideAudio;
    TArray<FStandaloneCase> StandaloneCases;
    int32 StandaloneNextCaseIndex = 0;
    int32 StandaloneEndCaseIndex = 0;
    float StandaloneSuiteDuration = 0.0f;
    TWeakObjectPtr<USceneComponent> PlatformCenter;
    TWeakObjectPtr<UStaticMeshComponent> PlatformMesh;
    TWeakObjectPtr<USceneComponent> ButtonRoot;
    TWeakObjectPtr<UStaticMeshComponent> ButtonMesh;
    TWeakObjectPtr<UStaticMeshComponent> ExitMesh;
    TWeakObjectPtr<APawn> ActivePlayer;
    TWeakObjectPtr<APlayerController> LockedController;

    UPROPERTY(Transient)
    TObjectPtr<AMazeHoleWallButton> InteractionTarget;

    UPROPERTY(Transient)
    TObjectPtr<UInstancedStaticMeshComponent> GeneratedSpikes;

    UPROPERTY(Transient)
    TObjectPtr<UBoxComponent> SpikeCollision;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMesh> DefaultSpikeMesh;
    FRandomStream Random;
    bool bPrepared = false;
    bool bHardRun = false;
    bool bExitReady = false;
    bool bStandalone = false;
    bool bCardsCaptured = false;
    bool bOldCardInput = true;
    bool bOldCardHidden = false;
    bool bIndicatorsPowered = false;
    float PhaseRemaining = 0.0f;
    float TransitionElapsed = 0.0f;
    float WaveElapsed = 0.0f;
    float WaveSpawnRetryDelay = 0.0f;
    float ShakeCooldown = 0.0f;
    int32 LastDisplaySeconds = INDEX_NONE;
    int32 WaveNumber = 0;
    int32 ScheduledWallCount = 0;
    bool bHadHardFour = false;
    bool bSpikeLossPending = false;
    FTimerHandle SpikeLossTimer;
    double PlatformEntryZ = 0.0;
    FVector ExitRetractedLocation = FVector::ZeroVector;

    bool ResolveRoom();
    void UpdateTimer();
    void UpdateIndicators();
    void SetIndicator(int32 Direction, bool bActive);
    void LockMovement();
    void UnlockMovement();
    void RestoreCards();
    void ClearWalls(bool bStopSlidingSound = true);
    void Fail();
    UFUNCTION()
    void OnSpikeOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
        int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
    void ResolveSpikeLoss();
    void StartCompletion();
    void SpawnWave(bool bScare);
    bool BuildWallPath(int32 Direction, int32 Group, bool bScare, FWall& NewWall) const;
    bool SpawnWall(FWall NewWall, int32 SolidMask);
    float ConfigureWallTimings(TArray<FWall>& PlannedWalls, int32 StartingWallIndex) const;
    bool IsStandaloneSuite() const;
    bool BuildStandaloneTestCases();
    bool BuildStandaloneWallPlan(const FStandaloneCase& TestCase, TArray<FWall>& PlannedWalls) const;
    void SpawnStandaloneTestCase();
    void QueueWallPlan(TArray<FWall>& PlannedWalls);
    float GetWallArrivalSeconds(int32 WallIndex) const;
    float GetClearanceTravel(const FWall& IncomingWall, const FWall& PreviousWall) const;
    void AdvanceWalls(float DeltaTime);
    float GetWallStepDuration(float RemainingSeconds) const;
    bool PushPlayer(FWall& Wall, float NewTravelDistance, float NewLandingDistance);
    void PlayLanding(const FWall& Wall);
    void StartWallSlide();
    void StopWallSlide(float FadeSeconds = 0.0f);
    float GetPlatformHalfWidth(const FVector& Axis) const;
    bool IsPlayerOnPlatform(APawn* Player) const;
};