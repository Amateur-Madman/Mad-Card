// Fill out your copyright notice in the Description page of Project Settings.


#include "Actors/ChairForHangman.h"
#include "Both/BossLevelScript.h"
#include "Actors/BasePlayer.h"
#include "Actors/BasePlayerController.h"
#include "Actors/WrittingBoard.h"
#include "EngineUtils.h"
#include "Both/CharacterAnimation.h" 
#include "GameFramework/GameStateBase.h"
#include "Components/BoxComponent.h"
#include "../AM_2610.h"

AChairForHangman::AChairForHangman()
{
	bRequiresInteract = true;

    ChildActorComponent = CreateDefaultSubobject<UChildActorComponent>(TEXT("ChildActorComponent"));
    if (ChildActorComponent)
    {
        ChildActorComponent->SetupAttachment(GetRootComponent());
    }
}

void AChairForHangman::EnablePhysics()
{
    if (BoxCollision)
    {
        BoxCollision->SetSimulatePhysics(true);
    }
}

void AChairForHangman::HandlePickup(AActor* OtherActor, const FHitResult& SweepResult)
{
	if (OtherActor && OtherActor != this)
	{
		if (ABasePlayer* OtherCharacter = Cast<ABasePlayer>(OtherActor))
		{
            CaughtPlayer = OtherCharacter;
            CaughtPlayer->SetCardsSuspended(true); // no card casts or card UI while seated for Hangman
            CaughtPlayer->SetActorLocation(ChildActorComponent->GetComponentLocation());
            if(WrittingBoard)
            {
                OtherCharacter->BeginViewLock(WrittingBoard, FVector(0.0f, 0.0f, 0.0f));
                if(UCharacterAnimation* OtherCharacterAnim = Cast<UCharacterAnimation>(OtherCharacter->GetMesh()->GetAnimInstance()))
                {
                    OtherCharacterAnim->SitAnimation();
                    if (UWorld* World = GetWorld())
                    {
                        World->GetTimerManager().SetTimer(SitEndedTimerHandle, this, &AChairForHangman::HandlePlayerReady, 2.23f, false);
                    }
				}
			}
			//BoxCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
}

void AChairForHangman::BeginPlay()
{
	Super::BeginPlay();

    if (UWorld* World = GetWorld())
    {
        if (ABossLevelScript* LevelScript = Cast<ABossLevelScript>(World->GetLevelScriptActor()))
        {
            LevelScript->RegisterChair(this);
        }
    }
}

void AChairForHangman::PostPickup()
{
    //Empty; Do nothing after "picked up"
}

void AChairForHangman::HandlePlayerReady()
{
    if (CaughtPlayer)
    {
        OnPlayerReady.Broadcast();
		UE_LOG(LogTemp, Warning, TEXT("AChairForHangman::HandlePlayerReady - Player is ready for Hangman."));
	}
    else
    {
		UE_LOG(Game, Warning, TEXT("AChairForHangman::HandlePlayerReady Player is null"));
    }
}