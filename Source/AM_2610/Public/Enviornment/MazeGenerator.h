// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "Enviornment/MazeSaveGame.h"
#include "MazeGenerator.generated.h"

class AMazeActors;
class UArrowComponent;
class UBoxComponent;
class UPrimitiveComponent;
class APawn;
class ANavMeshBoundsVolume;
class AAudioVolume;
class UMazePuzzleComponent;
class UNavigationSystemV1;
class UAudioComponent;
class USoundBase;
class USoundAttenuation;
struct FMazeStartRoomSaveData;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnMazeGenerationFinished, AMazeActors*, Room, FName, DoorTag, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnMazeDoorPassed, AMazeActors*, Room, FName, DoorTag, APawn*, Player);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMazePuzzleCompleted, FName, PuzzleId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnAllMazePuzzlesEscaped);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMazeSeedCollectionFinished, bool, bReachedTarget);

UENUM(BlueprintType)
enum class EMazeLoopState : uint8
{
    WaitingForDoor,
    Generating,
    TraversingMaze,
    ChangingRooms,
    Completed
};

// Each difficulty has its own counts and puzzle room assets.
USTRUCT(BlueprintType)
struct AM_2610_API FMazeGeneratorDifficultySettings
{
    GENERATED_BODY()

    // Negative one: Hard uses the existing enemy count map; Easy uses half of Hard (rounded down).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Difficulty", meta = (ClampMin = "-1", ClampMax = "16"))
    int32 HangmanCount = -1;

    // Exact total across the main route AND branches. Negative one keeps the original room selection.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Difficulty", meta = (ClampMin = "-1", ClampMax = "100"))
    int32 TrapRoomCount = -1;

    // Applied only to components that use the pressure plate puzzle.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Difficulty", meta = (ClampMin = "1", ClampMax = "16"))
    int32 PressurePlateWeepingAngelCount = 3;

    // Use the same three stable puzzle IDs in Easy and Hard; assign their matching room assets.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Difficulty")
    TMap<FName, TSubclassOf<AMazeActors>> PuzzleRoomsById;
};

UCLASS()
class AM_2610_API AMazeGenerator : public AActor
{
    GENERATED_BODY()

public:
    AMazeGenerator();

    // Easy defaults to one trap room, half the current Hard hangmen, and one pressure plate Angel.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Difficulty|Easy")
    FMazeGeneratorDifficultySettings EasySettings;

    // Negative one preserves the existing Hard counts. Assign all three Hard puzzle room assets here.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Difficulty|Hard")
    FMazeGeneratorDifficultySettings HardSettings;

    // Match the Hangman type tag already used in EnemyClassesByTag and on its spawn arrows.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Difficulty|Setup")
    FName HangmanEnemyTag = TEXT("EnemyHangman");

    // Assign the common trap room Blueprint (or its parent); child variants also count as traps.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Difficulty|Setup")
    TSubclassOf<AMazeActors> TrapRoomClass;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Difficulty|Active")
    EMazeDifficulty ActiveDifficulty = EMazeDifficulty::Hard;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Difficulty|Active")
    int32 EffectiveHangmanCount = 0;

    // Negative one means the existing random trap room placement is in use.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Difficulty|Active")
    int32 EffectiveTrapRoomCount = -1;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Result")
    int32 SpawnedTrapRoomCount = 0;

    // Derived from the saved run ID. New runs vary; checkpoint retries keep the same choices.
    void SetPuzzleRunSeed(int32 InSeed) { PuzzleRunSeed = InSeed == 0 ? 1 : InSeed; }

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Puzzles")
    int32 PuzzleRunSeed = 0;

    // Enemy hallway Blueprints. The same class can be placed more than once.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies")
    TArray<TSubclassOf<AMazeActors>> EnemyCorridorClasses;

    // First hallway of each type. Keeps the existing Blueprint lookup available.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Enemies")
    TMap<FName, TObjectPtr<AMazeActors>> SpawnedEnemyHallways;

    // All accepted enemy hallways, including repeated enemy types.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Enemies")
    TArray<TObjectPtr<AMazeActors>> SpawnedEnemyHallwayActors;

    // Counts for other hallway enemy tags. Chaser is always one; puzzle Angels are excluded.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies", meta = (ClampMin = "0", ClampMax = "16"))
    TMap<FName, int32> EnemyHallwayCounts;

    // Other enemy hallways can use the main route or a side branch.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies")
    bool bAllowEnemyHallwaysOnBranches = true;

    // Connected ordinary hallways required between any two enemy hallways. Rooms do not count.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies", meta = (ClampMin = "0", ClampMax = "10"))
    int32 MinHallwaysBetweenEnemyHallways = 2;

    // NavMeshBoundsVolume already placed in the level.
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Maze|Navigation")
    TObjectPtr<ANavMeshBoundsVolume> MazeNavBounds = nullptr;

    // Multiplies the completed maze's world X width.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Navigation", meta = (ClampMin = "1.0"))
    float NavBoundsWidthMultiplier = 1.1f;

    // Multiplies the completed maze's world Y length.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Navigation", meta = (ClampMin = "1.0"))
    float NavBoundsLengthMultiplier = 1.1f;

    // Extra clearance on each side after applying the width and length multipliers.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Navigation", meta = (ClampMin = "0.0", Units = "cm"))
    float NavBoundsHorizontalPadding = 100.0f;

    // Extra clearance above and below the completed maze.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Navigation", meta = (ClampMin = "0.0", Units = "cm"))
    float NavBoundsHeightPadding = 200.0f;

    // Maximum time to wait for navigation before reporting generation failure.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Navigation", meta = (ClampMin = "1.0", Units = "s"))
    float NavigationBuildTimeout = 30.0f;

    // Measured world space size of all accepted maze pieces.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Navigation")
    FVector GeneratedMazeSize = FVector::ZeroVector;

    // Final navigation volume size after multipliers and padding.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Navigation")
    FVector GeneratedNavBoundsSize = FVector::ZeroVector;

    // Reuses a placed box AudioVolume, fitting it to each accepted maze before steam starts.
    // Keep reverb settings on the volume. Shares navigation's horizontal/height padding.
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Maze|Audio", meta = (DisplayName = "Maze Reverb Volume"))
    TObjectPtr<AAudioVolume> MazeReverbVolume = nullptr;

    // One safe player capsule position inside each checkpoint room.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Saving")
    FName PlayerRespawnTag = TEXT("PlayerRespawn");

    // First start room already placed in the level.
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Maze|Rooms")
    TObjectPtr<AMazeActors> InitialStartRoom = nullptr;

    // Component tag on BP_Exit.Connection_B.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    FName EndRoomExitTag = TEXT("ToNextStartRoom");

    // Duplicate start room Blueprint.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TSubclassOf<AMazeActors> NextStartRoomClass;

    // Destination room attached to the final maze after the other puzzles have been solved.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TSubclassOf<AMazeActors> BossTransitionRoomClass;

    // Incoming connection tag on BP_Start_Next and BP_Boss_Transition.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    FName NextRoomEntranceDoorTag = TEXT("Door4");

    // Three outgoing choices.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TArray<FName> DoorTags = { FName(TEXT("Door1")), FName(TEXT("Door2")), FName(TEXT("Door3")) };

    // Exactly two outgoing doors unlock after arrival.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TArray<FName> NextRoomUnlockedDoorTags = { FName(TEXT("Door1")), FName(TEXT("Door2")) };

    // Entire player collision must clear the entrance before cleanup.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms", meta = (ClampMin = "0.0"))
    float ArrivalClearance = 25.0f;

    // Entire player collision must clear the chosen door before it locks.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms", meta = (ClampMin = "0.0"))
    float DepartureClearance = 25.0f;

    // Corridor Blueprints available to the generator.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Pieces")
    TArray<TSubclassOf<AMazeActors>> CorridorClasses;

    // Optional end cap with one connection arrow. (Closes unfinished side openings.)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Pieces")
    TSubclassOf<AMazeActors> EndCapClass;

    // Number of hallway pieces along the main route. (Includes turns.)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Layout", meta = (ClampMin = "1", ClampMax = "20"))
    int32 MaxHallwaysForward = 15;

    // Rooms repeat along the main route in array order.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TArray<TSubclassOf<AMazeActors>> RouteRoomClasses;

    // Use random room types instead of repeating the array order.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    bool bRandomizeRouteRooms = true;

    // Zero allows a room at every interval until the route ends.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms", meta = (ClampMin = "0", ClampMax = "20"))
    int32 MaxRouteRooms = 15;

    // Enemy hallways count towards this spacing.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms", meta = (ClampMin = "1", ClampMax = "10"))
    int32 HallwaysBetweenRooms = 2;

    // Side paths can place card and trap rooms using HallwaysBetweenRooms.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Branches")
    bool bAllowRoomsOnBranches = true;

    // Maximum rooms across all side paths. Zero removes this extra limit.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Branches", meta = (ClampMin = "0", ClampMax = "10"))
    int32 MaxBranchRooms = 2;

    // Allow T cross and four way pieces along the main route.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Branches")
    bool bAllowJunctions = true;

    // Minimum preferred spacing between junctions.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Branches", meta = (ClampMin = "1", ClampMax = "10"))
    int32 MinHallwaysBetweenJunctions = 2;

    // Maximum preferred spacing between junctions.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Branches", meta = (ClampMin = "1", ClampMax = "10"))
    int32 MaxHallwaysBetweenJunctions = 4;

    // Maximum number of extra hallway pieces across all side branches.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Branches", meta = (ClampMin = "0", ClampMax = "10"))
    int32 MaxBranchHallways = 8;

    // Attempts per retry batch. The same door request continues until ready or timed out.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Layout", meta = (ClampMin = "1", ClampMax = "20"))
    int32 LayoutAttempts = 20;

    // Maximum candidate actors spawned during one generation frame.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Performance", meta = (ClampMin = "1", ClampMax = "20"))
    int32 MaxCandidateSpawnsPerFrame = 20;

    // Stop starting more generation work after this frame budget is used.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Performance", meta = (ClampMin = "0.1", ClampMax = "10.0"))
    float GenerationTimeBudgetMs = 2.0f;

    // Soft target, including navigation. It never accepts an unfinished maze to meet this time.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Performance", meta = (ClampMin = "0.5", Units = "s"))
    float TargetGenerationSeconds = 5.0f;

    // Gradually raise the frame budget toward this limit as the target approaches.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Performance", meta = (ClampMin = "0.1", ClampMax = "10.0", Units = "ms"))
    float MaxGenerationTimeBudgetMs = 6.0f;

    // Recover inside the same door request. Stop impossible layouts instead of waiting forever.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Performance", meta = (ClampMin = "5.0", Units = "s"))
    float GenerationTimeoutSeconds = 30.0f;

    // Try alternatives at earlier route placements before discarding the whole layout.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Performance", meta = (ClampMin = "0", ClampMax = "256"))
    int32 MaxLocalBacktracks = 96;

    // Batch navigation changes while placing/retrying pieces, then build the final layout.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Performance")
    bool bBatchNavigationBuild = true;

    // Enable only when diagnosing piece alignment; rejected candidates are normal.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Debug")
    bool bLogRejectedCandidates = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Performance")
    float LastGenerationSeconds = 0.0f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Performance")
    int32 LastGenerationAttempts = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Performance")
    int32 LastGenerationBacktracks = 0;

    // PIE only. Use the first room's Door1 once to collect all four start/door setups.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Seeds")
    bool bCollectSeedsInEditor = false;

    // On the next Door1 interaction in PIE, replace all three files and collect the full loop.
    // Consumed once on the running actor. Disable the level/default checkbox to resume next PIE session.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Seeds")
    bool bReplaceSeedBankOnCollection = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Seeds")
    bool bUseSavedSeeds = true;

    // Enable for the deliverable after collecting banks for every reachable start/door setup.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Seeds")
    bool bRequireSavedSeeds = false;

    // Three files per difficulty in MazeSeeds: gen1_easy.txt ... gen3_hard.txt. At least 16 entries per file.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Seeds", meta = (ClampMin = "16", ClampMax = "1000"))
    int32 MaxSavedSeedsPerPuzzle = 50;

    // Optional explicit order: index 0 = gen 1, index 1 = gen 2, index 2 = gen 3.
    // Leave empty to use the three puzzle IDs in alphabetical order.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Seeds")
    TArray<FName> SeedFilePuzzleIds;

    // Zero accepts any successful time. Otherwise slower candidates are skipped.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Seeds", meta = (ClampMin = "0.0", Units = "s"))
    float MaxAcceptedSeedSeconds = 5.0f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    bool bSeedCollectionRunning = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    int32 SavedSeedCount = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    int32 TargetSavedSeedCount = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    int32 TestedSeedCount = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    int32 SeedSetupCount = 0;

    // A bucket is one setup, puzzle, and preceding room history. Every bucket needs coverage.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    int32 CoveredSeedBuckets = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    int32 RequiredSeedBuckets = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    int32 CurrentLayoutSeed = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    FString CurrentSeedBankFile;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Seeds")
    FString SeedCollectionStatus;

    UPROPERTY(BlueprintAssignable, Category = "Maze|Seeds")
    FOnMazeSeedCollectionFinished OnSeedCollectionFinished;

    // Initializes repeatable random choices. Same inputs and seed repeat the layout.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Layout")
    int32 RandomSeed = 0;

    // Allowed error when matching connection arrow positions.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Layout", meta = (ClampMin = "0.1"))
    float ConnectionTolerance = 5.0f;

    // Allowed overlap at seams between MazeBounds boxes.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Layout", meta = (ClampMin = "0.0"))
    float BoundsSeamTolerance = 2.0f;

    // Check ahead of an opening before growing towards another maze piece. Zero disables the radius check.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Layout", meta = (ClampMin = "0.0", ClampMax = "2000.0", Units = "cm"))
    float ConnectionClearanceRadius = 300.0f;

    // Show unfinished side openings with red debug arrows.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Debug")
    bool bDrawOpenConnections = true;

    // Show a button at every puzzle spawn arrow to check their positions.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Debug")
    bool bSpawnAllPuzzleButtons = false;

    // Test every puzzle enemy arrow. Blocked positions fail and are logged.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Debug")
    bool bSpawnAllPuzzleWeepingAngels = false;

    // True when the requested main route is complete. (Does not guarantee branch loops.)
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Result")
    bool bMainRouteComplete = false;

    // Connection position and rotation for the future start room.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Result")
    FTransform StartConnectionTransform;

    // Connection position and rotation for the future end room.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Result")
    FTransform EndConnectionTransform;

    // Number of side openings that have not been connected or capped.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Result")
    int32 UnfinishedBranchOpenings = 0;

    // Start room spawned before the maze.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TSubclassOf<AMazeActors> StartRoomClass;

    // End room attached to the last hallway.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TSubclassOf<AMazeActors> EndRoomClass;

    // The puzzle room's exit connects to hallways before BP_Exit and BP_Start_Next.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Puzzles")
    FName PuzzleRoomExitTag = TEXT("ToMazeExit");

    // Choose a random puzzle position while leaving main route hallways on both sides.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Puzzles", meta = (ClampMin = "1", ClampMax = "100"))
    int32 MinHallwaysBeforePuzzle = 3;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Puzzles", meta = (ClampMin = "1", ClampMax = "100"))
    int32 MinHallwaysAfterPuzzle = 6;

    // Add extra hallways at the end of the route to keep space before the exit/start room pair.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Puzzles", meta = (ClampMin = "1", ClampMax = "20"))
    int32 HallwaysAfterPuzzle = 3;

    // Puzzle only enemy type. Keep its pawn Blueprint assigned in EnemyClassesByTag.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Puzzles")
    FName WeepingAngelEnemyTag = TEXT("EnemyWeepingAngel");

    // BP_Exit forwards this tag to its actual end door Blueprint.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Puzzles")
    FName MazeEndDoorTag = TEXT("EndDoor");

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Puzzles")
    TArray<FName> CompletedPuzzleIds;

    // Permanent within a run. Completed doors keep their puzzle when replayed.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Puzzles")
    TMap<FName, FName> DoorPuzzleAssignments;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Puzzles")
    FName ActivePuzzleId = NAME_None;

    UPROPERTY(BlueprintAssignable, Category = "Maze|Puzzles")
    FOnMazePuzzleCompleted OnPuzzleCompleted;

    // Fired after solving and escaping the third maze. Bind the win screen here.
    UPROPERTY(BlueprintAssignable, Category = "Maze|Puzzles")
    FOnAllMazePuzzlesEscaped OnAllPuzzlesEscaped;

    // Set this to Door1, Door2, or Door3.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    FName StartDoorTag = TEXT("Door1");

    // Class of player spawned inside the start room.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Rooms")
    TSubclassOf<APawn> PlayerClass;

    // Spawn arrows use these tags to select the enemy pawn Blueprint.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies")
    TMap<FName, TSubclassOf<APawn>> EnemyClassesByTag;

    // Match the enemy type tag used by the Chaser's spawn arrow.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies")
    FName ChaserEnemyTag = FName(TEXT("Chaser"));

    // Box component tag in the Chaser hallway. Entering it starts the countdown once.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies")
    FName ChaserSpawnTriggerTag = TEXT("ChaserSpawnTrigger");

    // Wait this long after the player enters the tagged box before spawning the Chaser.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Enemies", meta = (ClampMin = "0.0", Units = "s"))
    float ChaserSpawnDelay = 10.0f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    EMazeLoopState LoopState = EMazeLoopState::WaitingForDoor;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    TObjectPtr<AMazeActors> CurrentRoom = nullptr;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    TObjectPtr<AMazeActors> NextRoom = nullptr;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    TArray<FName> UnlockedDoorTags;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    FName CurrentRoomEntranceTag = NAME_None;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    FName ChosenDoorTag = NAME_None;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    FName NextRoomEntranceTag = NAME_None;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Maze|Loop")
    int32 RoomsCompleted = 0;

    // Both start room types use this feedback at the selected doorway's tagged arrow.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio")
    bool bEnableDoorGenerationAudio = true;

    // One non looping heavy lock/bolt clip. Every playback gets a new pitch.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (DisplayName = "Mechanical Lock Sound"))
    TObjectPtr<USoundBase> GenerationClickSound = nullptr;

    // One non looping airlock release. Pitch changes on each successful generation.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (DisplayName = "Airlock Steam Sound"))
    TObjectPtr<USoundBase> GenerationReadySteamSound = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.25", ClampMax = "2.0"))
    float GenerationClickMinPitch = 0.85f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.25", ClampMax = "2.0"))
    float GenerationClickMaxPitch = 1.15f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.25", ClampMax = "2.0"))
    float GenerationSteamMinPitch = 0.9f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.25", ClampMax = "2.0"))
    float GenerationSteamMaxPitch = 1.1f;

    // Random silence after the pitched click finishes, so full clips do not overlap.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.0", ClampMax = "5.0", Units = "s"))
    float GenerationClickMinGap = 0.1f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.0", ClampMax = "5.0", Units = "s"))
    float GenerationClickMaxGap = 0.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.0", ClampMax = "2.0"))
    float GenerationClickVolume = 0.7f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Maze|Door Audio", meta = (ClampMin = "0.0", ClampMax = "2.0"))
    float GenerationSteamVolume = 0.9f;

    // Success follows the start of the airlock hiss; steam continues while the door opens.
    UPROPERTY(BlueprintAssignable, Category = "Maze|Loop")
    FOnMazeGenerationFinished OnMazeGenerationFinished;

    // Close the chosen source door only after the player has fully passed into the maze.
    // Bind before ChooseDoor, and route the matching event to the door's closing Timeline.
    UPROPERTY(BlueprintAssignable, Category = "Maze|Doors")
    FOnMazeDoorPassed OnMazeDoorPassed;

    // True means the door can open now. A new request starts generation and returns false.
    // Bind OnMazeGenerationFinished before calling this for a new door choice.
    UFUNCTION(BlueprintCallable, Category = "Maze|Doors")
    bool ChooseDoor(AMazeActors* Room, FName DoorTag);

    // Rebuild the chosen route for testing. True means the request was queued.
    UFUNCTION(BlueprintCallable, Category = "Maze|Debug")
    bool RebuildMazeAtChosenDoor();

    // Spawn the boss transition directly while testing in the editor.
    UFUNCTION(CallInEditor, Category = "Cheats", meta = (DisplayName = "Spawn Boss Transition"))
    void SpawnBossTransitionCheat();

    // Simulate the first two escapes and generate the final maze while testing.
    UFUNCTION(CallInEditor, Category = "Cheats", meta = (DisplayName = "Skip To Third Maze"))
    void SkipToThirdMazeCheat();

    // Permit a test save only after the boss transition has been reached.
    UPROPERTY(EditAnywhere, Category = "Cheats", meta = (DisplayName = "Allow Cheat Checkpoint Saves"))
    bool bAllowCheatCheckpointSaves = false;

    UFUNCTION(BlueprintPure, Category = "Maze|Doors")
    bool IsDoorUnlocked(AMazeActors* Room, FName DoorTag) const;

    // Future puzzles can unlock another outgoing door.
    UFUNCTION(BlueprintCallable, Category = "Maze|Doors")
    bool SetDoorUnlocked(AMazeActors* Room, FName DoorTag, bool bUnlocked);

    // Called after the player has fully entered the next destination room.
    UFUNCTION(BlueprintCallable, Category = "Maze|Loop")
    bool PlayerEnteredNextRoom(AMazeActors* Room, APawn* Player);

    // The boss portal may only travel after the final maze has been escaped.
    UFUNCTION(BlueprintPure, Category = "Maze|Boss")
    bool CanEnterBossMap(AMazeActors* Room) const;

    // Called when the chosen start door finishes closing behind the player.
    UFUNCTION(BlueprintCallable, Category = "Maze|Loop")
    bool PlayerEnteredMaze(AMazeActors* Room, FName DoorTag, APawn* Player);

    // Save/restore the current start room or completed boss transition room.
    bool CaptureStartRoomState(FMazeStartRoomSaveData& Data) const;
    bool RestoreStartRoomState(const FMazeStartRoomSaveData& Data);
    bool CanSaveAtCurrentStartRoom(APawn* Player) const;

    // The puzzle component calls this after its actual puzzle is solved.
    bool RegisterPuzzleCompleted(AMazeActors* Room);

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    EMazeDifficulty ResolveRunDifficulty() const;
    const FMazeGeneratorDifficultySettings& GetActiveDifficultySettings() const;
    const TMap<FName, TSubclassOf<AMazeActors>>& GetActivePuzzleRooms() const;
    const TCHAR* GetSeedDifficultySuffix() const;
    bool ApplyDifficultySettings();
    int32 GetActiveEnemyHallwayCount(FName EnemyTag) const;
    bool IsTrapRoomClass(TSubclassOf<AMazeActors> RoomClass) const;
    int32 CountSpawnedTrapRooms() const;
    TArray<TSubclassOf<AMazeActors>> GetSelectableRouteRooms(const UClass* PreviousRoomClass, int32 PreviousRoomCount) const;

    struct FSeedBankEntry
    {
        FName PuzzleId = NAME_None;
        FString Profile;
        FString PreviousRoomClass;
        int32 PreviousRoomCount = 0;
        int32 Seed = 0;
        float Seconds = 0.0f;
    };

    struct FSeedCollectionSetup
    {
        TWeakObjectPtr<AMazeActors> Room;
        FName DoorTag = NAME_None;
        FName EntranceDoorTag = NAME_None;
        FString Profile;
    };

    struct FSeedCollectionBucket
    {
        int32 SetupIndex = INDEX_NONE;
        FName PuzzleId = NAME_None;
        TWeakObjectPtr<UClass> PreviousRoomClass;
        int32 PreviousRoomCount = 0;
        int32 Target = 0;
        int32 Saved = 0;
    };

    TArray<FSeedBankEntry> SeedBankEntries;
    TArray<FSeedCollectionBucket> SeedCollectionBuckets;
    TArray<FSeedCollectionSetup> SeedCollectionSetups;

    // The live room stays in place while a separate next room preview is tested in PIE.
    UPROPERTY(Transient)
    TObjectPtr<AMazeActors> SeedCollectionSourceRoom = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<AMazeActors> SeedCollectionPreviewRoom = nullptr;

    FName SeedCollectionSourceDoorTag = NAME_None;
    FName SeedCollectionSourceEntranceTag = NAME_None;
    FName SeedCollectionOriginalPuzzleId = NAME_None;

    UPROPERTY(Transient)
    TSubclassOf<AMazeActors> SeedCollectionOriginalPuzzleClass;

    FRandomStream SeedCollectionOriginalRandomStream;
    FTransform SeedCollectionOriginalNavTransform = FTransform::Identity;
    TArray<int32> SavedSeedCandidates;
    TMap<FString, int32> LastUsedBankSeeds;
    FString SeedBankProfile;
    FName SeedBankFilePuzzleId = NAME_None;
    FString RuntimeSeedBucketKey;
    int32 SavedSeedCandidateIndex = 0;
    int32 SeedCollectionBucketIndex = -1;
    int32 NextSeedToTest = 1;
    bool bSeedAttemptUsesBank = false;
    bool bSeedCollectionEnding = false;
    bool bSeedCollectionInternalCleanup = false;
    bool bSeedCollectionReachedTarget = false;
    bool bSeedSessionPrepared = false;
    UPROPERTY(Transient)
    TSubclassOf<AMazeActors> SeedCollectionOriginalRoomClass;
    int32 SeedCollectionOriginalRoomCount = 0;

    bool PrepareSeedSession(AMazeActors* Room, FName DoorTag);
    FString BuildSeedBankProfile(AMazeActors* Room, FName DoorTag, FName EntranceDoorTag = NAME_None) const;
    TArray<FName> GetSeedFilePuzzleIds() const;
    bool SetSeedBankPuzzleFile(FName PuzzleId);
    bool LoadPuzzleSeedBankFile(bool bRequired);
    bool LoadSeedBankFile(bool bRequired);
    bool SaveSeedBankFile();
    bool WriteSeedBankFile();
    bool PrepareSeedCollectionSetups(AMazeActors* Room, FName DoorTag);
    bool PrepareSeedCollectionBuckets();
    void UpdateSeedCollectionCoverage();
    bool PrepareLayoutSeed();
    bool HandleSeedAttemptCleanup(bool bRetry);
    bool HandleSeedAttemptFinished(bool bSuccess);
    void QueueSeedCollectionCleanup(bool bContinue);
    void FinishSeedCollection();
    void ResetSeedSession();

    enum class EGenerationStage : uint8
    {
        Idle,
        Cleanup,
        StartAttempt,
        MainRoute,
        PuzzleRoom,
        ExitHallways,
        EndRoom,
        NextRoom,
        Branches,
        Caps,
        PuzzleButtons,
        NavigationBounds,
        Navigation,
        Enemies,
        PuzzleEnemies,
        Complete
    };

    enum class EAttachmentResult : uint8
    {
        Pending,
        Succeeded,
        Failed
    };

    // Each side opening keeps its own spacing and previous room choices.
    struct FBranchRoomState
    {
        int32 HallwaysSinceRoom = 0;
        TWeakObjectPtr<UClass> LastRoomClass;
        int32 ConsecutiveRooms = 0;
    };

    TMap<TWeakObjectPtr<UArrowComponent>, FBranchRoomState> BranchRoomStates;

    // Only layout geometry is cached. Tags/bounds must be fixed while a request is generating.
    struct FCachedPieceGeometry
    {
        FTransform Transform = FTransform::Identity;
        TArray<FBox> Boxes;
        TArray<TWeakObjectPtr<UArrowComponent>> Connections;
        bool bConnectionsCached = false;
        bool bBoundsCached = false;
    };

    struct FPieceClassMetadata
    {
        int32 ConnectionCount = 0;
        int32 EnemySpawnCount = 0;
        FName EnemyType = NAME_None;
        bool bValidBounds = false;
    };

    struct FRouteChoice
    {
        TWeakObjectPtr<UClass> PieceClass;
        FName EntranceName = NAME_None;
    };

    // A checkpoint precedes one accepted route piece. Failed suffixes can be discarded locally.
    struct FRouteCheckpoint
    {
        EGenerationStage Stage = EGenerationStage::Idle;
        int32 ActorCount = 0;
        int32 HallwayIndex = 0;
        int32 ExitHallwayIndex = 0;
        int32 RouteRoomCount = 0;
        int32 HallwaysSinceRoom = 0;
        int32 NextJunctionAt = 0;
        int32 ConsecutiveRooms = 0;
        TWeakObjectPtr<UClass> LastRoomClass;
        TWeakObjectPtr<UArrowComponent> PreviousExit;
        TWeakObjectPtr<UArrowComponent> End;
        FTransform EndTransform = FTransform::Identity;
        TWeakObjectPtr<AMazeActors> PuzzleRoom;
        TArray<TWeakObjectPtr<UArrowComponent>> Openings;
        TArray<TWeakObjectPtr<UArrowComponent>> BlockedOpenings;
        TMap<TWeakObjectPtr<UArrowComponent>, FBranchRoomState> BranchStates;
        TArray<TWeakObjectPtr<AMazeActors>> EnemyHallways;
        TArray<FName> RemainingEnemies;
        TMap<TWeakObjectPtr<AMazeActors>, TArray<TWeakObjectPtr<AMazeActors>>> PieceLinks;
        TSet<TWeakObjectPtr<AMazeActors>> HallwayPieces;
        TArray<FRouteChoice> RejectedChoices;
        FRouteChoice Choice;
    };

    mutable TMap<TWeakObjectPtr<AMazeActors>, FCachedPieceGeometry> PieceGeometryCache;
    TMap<TWeakObjectPtr<UClass>, FPieceClassMetadata> PieceClassMetadata;
    TArray<FRouteCheckpoint> RouteCheckpoints;
    FRouteCheckpoint PendingRouteCheckpoint;
    TArray<FRouteChoice> RejectedRouteChoices;
    bool bRouteCheckpointPending = false;
    int32 LocalBacktracksThisAttempt = 0;
    int32 TotalGenerationAttempts = 0;
    int32 TotalGenerationBacktracks = 0;
    double GenerationStartedAt = 0.0;
    double NavigationStartedAt = 0.0;
    bool bGenerationTargetLogged = false;
    bool bGenerationTimedOut = false;
    TWeakObjectPtr<UNavigationSystemV1> GenerationNavigationLockOwner;

    TArray<UArrowComponent*> GetSortedConnections(AMazeActors* Piece) const;
    void DiscardMazePiece(AMazeActors* Piece);
    void CaptureRouteCheckpoint();
    void RememberRoutePlacement(AMazeActors* Piece, UArrowComponent* Entrance);
    bool IsRejectedRouteChoice(AMazeActors* Piece, UArrowComponent* Entrance) const;
    bool TryBacktrackRoute();
    void ResetRouteSearch();
    void LockGenerationNavigation();
    void UnlockGenerationNavigation();
    FBranchRoomState GenerationBranchRoomState;
    int32 GenerationBranchRoomCount = 0;
    bool bTryingBranchRoom = false;
    bool bCappingBranch = false;

    // Cache the end cap's footprint once so future openings keep enough space to close.
    TArray<FVector> EndCapFootprintCorners;
    FVector EndCapEntranceLocation = FVector::ZeroVector;
    FVector EndCapEntranceForward = FVector::ForwardVector;
    FVector EndCapScale = FVector::OneVector;

    EGenerationStage GenerationStage = EGenerationStage::Idle;

    UPROPERTY(Transient)
    TObjectPtr<AMazeActors> SpawnedPuzzleRoom = nullptr;

    UPROPERTY(Transient)
    TSubclassOf<AMazeActors> ActivePuzzleRoomClass;

    bool bCurrentPuzzleCompleted = false;
    bool bPuzzlePrepared = false;
    bool bRebuildingPuzzle = false;

    // Keep cheat progress out of checkpoints unless explicitly enabled for a boss test.
    bool bCheatProgressActive = false;
    bool bCheatCheckpointSavesEnabled = false;

    bool CanWriteMazeCheckpoint() const;

    bool SelectPuzzleRoom(FName DoorTag = NAME_None);
    TArray<FName> GetRemainingPuzzleIds() const;
    UMazePuzzleComponent* GetPuzzleComponent() const;

    // Saved work allows generation to continue on the following frame.
    int32 GenerationSerial = 0;
    int32 GenerationAttempt = 0;
    int32 GenerationAttemptLimit = 0;
    int32 GenerationHallwayIndex = 0;
    int32 GenerationHallwayCount = 0;
    // Insert the puzzle after this many main route hallways without using a hallway slot.
    int32 GenerationPuzzleHallwayIndex = 0;
    int32 GenerationExitHallwayCount = 0;
    int32 GenerationExitHallwayIndex = 0;
    int32 GenerationNextJunctionAt = 0;
    int32 GenerationMinJunctionSpacing = 0;
    int32 GenerationMaxJunctionSpacing = 0;
    int32 GenerationBranchCount = 0;
    int32 GenerationBranchLimit = 0;
    int32 GenerationCapIndex = -1;
    int32 CandidateSpawnsThisFrame = 0;

    bool bRetryAfterCleanup = false;
    bool bTryingMainJunction = false;
    bool bAttachmentPending = false;

    TArray<FName> PreviousUnlockedDoorTags;
    TArray<TWeakObjectPtr<UArrowComponent>> BlockedConnections;
    TWeakObjectPtr<UArrowComponent> GenerationPreviousExit;
    TWeakObjectPtr<UArrowComponent> GenerationTarget;

    UPROPERTY(Transient)
    TArray<TSubclassOf<AMazeActors>> PendingAttachmentClasses;

    int32 PendingAttachmentClassIndex = 0;
    int32 PendingMinConnections = 0;
    int32 PendingMaxConnections = 0;
    FVector PendingTargetPosition = FVector::ZeroVector;
    FVector PendingTargetForward = FVector::ForwardVector;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AMazeActors>> SpawnedMazeActors;

    UPROPERTY(Transient)
    TObjectPtr<AMazeActors> SpawnedEndRoom = nullptr;

    // Matches SpawnedEnemyHallwayActors by index. Null means this spawn is pending.
    UPROPERTY(Transient)
    TArray<TObjectPtr<APawn>> SpawnedEnemies;

    // Keep the history from before this layout when rebuilding it for testing.
    UPROPERTY(Transient)
    TSubclassOf<AMazeActors> RouteRoomClassBeforeMaze;

    int32 ConsecutiveRouteRoomsBeforeMaze = 0;

    // Track accepted rooms so one type cannot appear three times in a row.
    UPROPERTY(Transient)
    TSubclassOf<AMazeActors> LastRouteRoomClass;
    int32 ConsecutiveRouteRooms = 0;

    // Failed attempts must not change the saved room history.
    UPROPERTY(Transient)
    TSubclassOf<AMazeActors> GenerationLastRouteRoomClass;

    int32 GenerationConsecutiveRouteRooms = 0;

    TArray<TWeakObjectPtr<UArrowComponent>> OpenConnections;
    TWeakObjectPtr<UArrowComponent> StartArrow;
    TWeakObjectPtr<UArrowComponent> EndArrow;

    TWeakObjectPtr<UBoxComponent> PendingArrivalTrigger;
    TWeakObjectPtr<APawn> PendingArrivalPlayer;

    FTimerHandle ArrivalCheckTimer;
    FTimerHandle ChaserSpawnTimer;

    TWeakObjectPtr<UBoxComponent> ChaserSpawnTrigger;
    int32 ChaserSpawnHallwayIndex = INDEX_NONE;
    bool bChaserCountdownStarted = false;

    bool PrepareChaserSpawnTrigger(int32 HallwayIndex);
    void EnableChaserSpawnTrigger();
    void ClearChaserSpawnTrigger();

    UFUNCTION()
    void OnChaserSpawnTriggerBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

    // Audio never consumes the layout RNG or FMath's global random sequence.
    FRandomStream DoorAudioRandomStream;
    FTimerHandle DoorGenerationClickTimer;
    FTimerHandle DoorGenerationReadyTimer;
    FTimerHandle DoorPassageTimer;
    TWeakObjectPtr<AMazeActors> DoorPassageRoom;
    FName DoorPassageTag = NAME_None;
    bool bWatchingDoorPassage = false;
    TWeakObjectPtr<AMazeActors> DoorGenerationReadyRoom;
    FName DoorGenerationReadyDoorTag = NAME_None;
    bool bWaitingForDoorGenerationSteam = false;
    double DoorGenerationSteamReleaseAt = 0.0;
    TWeakObjectPtr<UAudioComponent> DoorGenerationClickAudio;
    TWeakObjectPtr<UAudioComponent> DoorGenerationSteamAudio;

    UPROPERTY(Transient)
    TObjectPtr<USoundAttenuation> DefaultDoorGenerationAttenuation = nullptr;

    FVector DoorGenerationAudioLocation = FVector::ZeroVector;
    bool bDoorGenerationAudioActive = false;

    void StartDoorGenerationAudio();
    void StopDoorGenerationAudio();
    void PlayNextDoorGenerationClick();
    void PlayDoorGenerationSteam(const FVector& Location);
    void CheckDoorGenerationSteamLeadIn();
    void CancelDoorGenerationReady(bool bStopSteam = true);
    USoundAttenuation* GetDoorGenerationAttenuation();
    void StartDoorPassageCheck();
    void CheckDoorPassage();
    void StopDoorPassageCheck();
    bool HasPlayerClearedSourceDoor(APawn* Player) const;

    FRandomStream RandomStream;

    bool ValidateRoom(AMazeActors* Room, FName IncomingDoorTag = NAME_None) const;
    void InitializeRoom(AMazeActors* Room);
    void ApplyDoorLocks(AMazeActors* Room, const TArray<FName>& AllowedDoors);

    UArrowComponent* FindTaggedConnection(AMazeActors* MazeActor, const FName& RequiredTag) const;
    UBoxComponent* FindArrivalTrigger(AMazeActors* Room) const;

    UFUNCTION()
    void OnRoomArrivalBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

    UFUNCTION()
    void OnRoomArrivalEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex);

    void CheckPendingArrival();
    void ClearPendingArrival();
    bool HasPlayerClearedEntrance(APawn* Player) const;

    bool GenerateMaze();
    void ClearGeneratedLayout();
    void StepGeneration();
    void StepMainRoute();
    void StepBranches();
    void StepCaps();
    void BeginGenerationCleanup(bool bRetry);
    void FinishGeneration(bool bSuccess);
    void CancelGeneration();
    bool SpawnEndRoom();
    bool ShouldSpawnBossTransitionRoom() const;
    bool IsBossTransitionRoom(AMazeActors* Room) const;
    bool SpawnNextRoom();
    bool PrepareEnemyTypes();
    bool PrepareEnemyHallways();
    FName ChooseEnemyHallwayType(UArrowComponent* Opening, int32 RemainingHallways);
    bool RegisterEnemyHallway(AMazeActors* Piece, FName EnemyType);
    void TrackMazeConnections(AMazeActors* Piece, bool bHallway);
    void GetHallwayDistances(AMazeActors* From, TMap<TWeakObjectPtr<AMazeActors>, int32>& Distances) const;
    bool ValidateEnemyHallwaySpacing() const;
    bool SpawnEnemyInHallway(int32 HallwayIndex, bool bSpawnImmediately = false);
    void SpawnDelayedChaser(int32 HallwayIndex);
    UArrowComponent* FindEnemySpawnPoint(AMazeActors* Piece) const;
    FName FindEnemyTypeForSpawnPoint(UArrowComponent* SpawnPoint) const;
    TSubclassOf<APawn> FindEnemyClassForSpawnPoint(UArrowComponent* SpawnPoint) const;
    bool IsEnemyCorridorClass(TSubclassOf<AMazeActors> PieceClass) const;
    bool UpdateMazeNavigationBounds();
    void UpdateMazeReverbVolume();
    void StepNavigation();
    int32 GenerationRouteRoomCount = 0;
    int32 GenerationHallwaysSinceRoom = 0;
    bool IsRouteRoomClass(TSubclassOf<AMazeActors> PieceClass) const;
    bool ShouldPlaceRouteRoom() const;
    bool ShouldPlaceBranchRoom(const FBranchRoomState& State) const;

    void StartAttachment(const FVector& TargetPosition, const FVector& TargetForward, int32 MinConnections, int32 MaxConnections, bool bCap, FName EnemyType = NAME_None, bool bRouteRoom = false, TSubclassOf<AMazeActors> ForcedClass = nullptr);
    EAttachmentResult StepAttachment(AMazeActors*& Piece, UArrowComponent*& Entrance);

    bool GetFootprints(AMazeActors* Piece, TArray<FBox>& Boxes) const;
    bool OverlapsMaze(AMazeActors* Piece, UArrowComponent* IgnoredOpening = nullptr) const;
    bool FootprintsOverlap(const TArray<FBox>& A, const TArray<FBox>& B) const;
    bool IsBoundsSeamAllowed(AMazeActors* First, AMazeActors* Second, const FBox& Overlap) const;
    bool PrepareEndCapFootprint();
    bool GetEndCapFootprints(UArrowComponent* Connection, TArray<FBox>& Boxes) const;
    void GetReservedCapFootprints(TArray<FBox>& Boxes, UArrowComponent* IgnoredOpening = nullptr) const;
    bool CanReserveEndCaps(AMazeActors* Piece, UArrowComponent* Entrance, UArrowComponent* ReservedExit) const;
    bool IsConnectionCrowded(UArrowComponent* Connection) const;
    TArray<UArrowComponent*> GetRouteExits(AMazeActors* Piece, UArrowComponent* Entrance) const;
    bool ConnectionsMatch(UArrowComponent* A, UArrowComponent* B) const;
    void JoinMatchingOpenConnections();
    void AddUnusedConnections(AMazeActors* Piece, UArrowComponent* Entrance, UArrowComponent* ReservedExit);

    // Main route and branch placements share the same remaining enemy counts.
    TArray<FName> GenerationEnemyTypes;
    TArray<FName> GenerationRemainingEnemyTypes;

    // Real connections keep spacing correct across junctions and joined branches.
    TMap<TWeakObjectPtr<AMazeActors>, TArray<TWeakObjectPtr<AMazeActors>>> GenerationPieceLinks;
    TSet<TWeakObjectPtr<AMazeActors>> GenerationHallwayPieces;
    // Enemy type required by the current attachment.
    FName PendingEnemyType = NAME_None;
    // Continue enemy spawning across frames within the generation budget.
    int32 GenerationEnemySpawnIndex = 0;
    // Start time for the navigation build timeout.
    double NavigationWaitStartedAt = 0.0;
};