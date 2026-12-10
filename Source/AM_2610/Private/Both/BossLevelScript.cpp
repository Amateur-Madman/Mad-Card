// Fill out your copyright notice in the Description page of Project Settings.


#include "Both/BossLevelScript.h"
#include "Actors/ChairForHangman.h"
#include "Actors/WrittingBoard.h"
#include "Actors/BaseGameMode.h"
#include "Actors/BasePlayer.h"
#include "Actors/BasePlayerController.h"
#include "Actors/MadMan_Agent.h"
#include "Actors/MadManController.h"
#include "Both/MadManAnimation.h"
#include "GameFramework/GameStateBase.h"
#include "Both/SentenceWordUnderlined.h"
#include "LevelSequence.h"
#include "LevelSequencePlayer.h"
#include "LevelSequenceActor.h"
#include "Components/StaticMeshComponent.h"
#include "Actors/Spawner.h"
#include "Engine/PointLight.h"
#include "Components/PointLightComponent.h"

void ABossLevelScript::BeginPlay()
{
	Super::BeginPlay();

	PlayNextSequence(IntroSequence, true);

	RightSequences.Append(MadManRightSequences);
	RightSequences.Append(LightRightSequences);

	WrongSequences.Append(MadManWrongSequences);
	WrongSequences.Append(LightWrongSequences);
	WrongSequences.Append(WorldWrongSequences);

	if (ChairForHangman && WrittingBoard)
	{
		WrittingBoard->OnRight.AddDynamic(this, &ABossLevelScript::OnCorrectInput);	
		WrittingBoard->OnWrong.AddDynamic(this, &ABossLevelScript::OnIncorrectInput);
		WrittingBoard->OnCanProcess.AddDynamic(this, &ABossLevelScript::EndSequenceNow);
		WrittingBoard->MainTextWidget->OnFailed.AddDynamic(this, &ABossLevelScript::FreePlayerView);
	}

	if(MadMan)
	{
		Player = Cast<ABasePlayer>(GetWorld()->GetFirstPlayerController()->GetPawn());
		if (UMadManAnimation* AnimInstance = Cast<UMadManAnimation>(MadMan->GetMesh()->GetAnimInstance()))
		{
			AnimInstance->OnPointOver.AddDynamic(this, &ABossLevelScript::PresentHangman);
		}
	}
}

void ABossLevelScript::TryLinkActors()
{
	if (ChairForHangman && WrittingBoard)
	{
		ChairForHangman->LinkToWrittingBoard(WrittingBoard);
		ChairForHangman->OnPlayerReady.AddDynamic(WrittingBoard, &AWrittingBoard::DeclarePlayerReady);
	}
}

void ABossLevelScript::RegisterBoard(TObjectPtr<AWrittingBoard> Board)
{
	WrittingBoard = Board;
	TryLinkActors();
}

void ABossLevelScript::RegisterChair(TObjectPtr<AChairForHangman> Chair)
{
	ChairForHangman = Chair;
	TryLinkActors();
}


void ABossLevelScript::OnCorrectInput()
{
	int32 RandIndex = 0;

	if(RightSequences.Num() > 0)
	{
		RandIndex = FMath::RandRange(0, RightSequences.Num() - 1);
		PlayNextSequence(RightSequences[RandIndex], true, true);
	}
}

void ABossLevelScript::OnIncorrectInput()
{
	int32 RandIndex = 0;
	int32 Count = WrittingBoard->MainTextWidget->WrongGuessCount;
	int32 Limit = WrittingBoard->MainTextWidget->WrongGuessLimit;
	HangmsnInputsRemaining = Limit - Count;

	if (HangmsnInputsRemaining <= 2)
	{
		Player->UpdateSightConfig(FloorAheadOfPlayer - ((FloorAheadOfPlayer / 3) * (3 - HangmsnInputsRemaining)), PeripheralAngle);
		Last3WrongInputs();
	}
	else
	{
		if (WrongSequences.Num() > 0)
		{
			RandIndex = FMath::RandRange(0, WrongSequences.Num() - 1);
			PlayNextSequence(WrongSequences[RandIndex], true, true);
		}
	}
}

void ABossLevelScript::Last3WrongInputs()
{
	PlayNextSequence(Last3Sequence, true, true);
	if(Spawners.Num() > 0)
	{
		for(int32 u = 0; u < HangmsnInputsRemaining; u++)
		{
			for (int32 i = 0; i < Spawners.Num(); i++)
			{
				if (Spawners[i])
				{
					Spawners[i]->SpawnAgent();
				}
			}
		}
		if (Lights.Num() > 0 && Lights.IsValidIndex(HangmsnInputsRemaining))
		{
			if(Lights[HangmsnInputsRemaining]->PointLightComponent)
			{
				Lights[HangmsnInputsRemaining]->PointLightComponent->SetVisibility(true);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("PointLightComponent is null for Light at index %d"), HangmsnInputsRemaining);
			}
		}
	}
}

// Sequence handling
void ABossLevelScript::PlayNextSequence(class ULevelSequence* SequenceToPlay, bool BindBoss, bool BindPlayer)
{
	FMovieSceneSequencePlaybackSettings PlaybackSettings;

	if (SequenceActor)
	{
		SequenceActor->Destroy();
		SequenceActor = nullptr;
	}

	SequencePlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(
		GetWorld(), 
		SequenceToPlay, 
		PlaybackSettings, 
		SequenceActor);

	if(SequencePlayer)
	{
		if (BindBoss)
		{
			SequencePlayer->OnFinished.AddDynamic(this, &ABossLevelScript::OnSequenceFinishedBoss);
		}
		if (BindPlayer)
		{
			SequencePlayer->OnFinished.AddDynamic(this, &ABossLevelScript::OnSequenceFinishedPlayer);
		}
		FocusBasedOnSequence(SequenceToPlay);
		SequencePlayer->Play();
	}
}

void ABossLevelScript::OnSequenceFinishedBoss()
{
	MadMan->SetFoucsForRotation(Player);
}

void ABossLevelScript::OnSequenceFinishedPlayer()
{
	Player->BeginViewLock(WrittingBoard);
}

void ABossLevelScript::PresentHangman()
{
	MadMan->SetFoucsForRotation(WrittingBoard);
	PlayNextSequence(PresentHangmanSequence, true);

	TRange<FFrameNumber> PlaybackRange = PresentHangmanSequence->GetMovieScene()->GetPlaybackRange();
	FFrameRate TickResolution = PresentHangmanSequence->GetMovieScene()->GetTickResolution();
	float LengthInSeconds = TickResolution.AsSeconds(PlaybackRange.Size<FFrameNumber>());

	GetWorld()->GetTimerManager().SetTimer(PhysicsTimer, this, &ABossLevelScript::EnablePhysicsOn, LengthInSeconds, false);
}

void ABossLevelScript::EndSequenceNow()
{
	if (SequencePlayer && SequencePlayer->IsPlaying())
	{
		SequencePlayer->Stop();
	}
}

SequenceType ABossLevelScript::CheckSequenceKind(ULevelSequence* Sequence)
{
	if (CheckSequenceContainer(Sequence, MadManRightSequences))
	{
		return SequenceType::BossRight;
	}

	if (CheckSequenceContainer(Sequence, MadManWrongSequences))
	{
		return SequenceType::BossWrong;
	}

	if (CheckSequenceContainer(Sequence, LightRightSequences))
	{
		return SequenceType::LightRight;
	}

	if (CheckSequenceContainer(Sequence, LightWrongSequences))
	{
		return SequenceType::LightWrong;
	}

	if (CheckSequenceContainer(Sequence, WorldWrongSequences))
	{
		return SequenceType::WorldWrong;
	}

	if(Sequence == Last3Sequence)
	{
		return SequenceType::Final3Inputs;
	}

	return SequenceType::None_OR_Empty;
}

bool ABossLevelScript::CheckSequenceContainer(ULevelSequence* Sequence, TArray<class ULevelSequence*>& Container)
{
	if (Container.Num() > 0)
	{
		for (int32 i = 0; i < Container.Num(); i++)
		{
			if (Sequence == Container[i])
			{
				return true;
			}
		}
	}
	return false;
}

void ABossLevelScript::FocusBasedOnSequence(ULevelSequence* Sequence)
{
	switch (CheckSequenceKind(Sequence))
	{
		case SequenceType::LightWrong:
			Player->BeginViewLock(WrittingBoard, FVector(0.0f, 0.0f, 100.0f), 6.f, true);
			break;
		case SequenceType::LightRight:
			Player->BeginViewLock(WrittingBoard, FVector(0.0f, 0.0f, 100.0f), 6.f, true);
			break;
		case SequenceType::BossWrong:
			Player->BeginViewLock(MadMan, FVector::ZeroVector, 6.f, true);
			break;
		case SequenceType::BossRight:
			Player->BeginViewLock(MadMan, FVector::ZeroVector, 6.f, true);
			break;
		case SequenceType::WorldWrong:
			Player->BeginViewLock(WrittingBoard, FVector(0.0f, 0.0f, -100.0f), 6.f, true);
			break;
		case SequenceType::Final3Inputs:
			if(FloorSections.Num() > 0)
			{
				Player->BeginViewLock(FloorSections[0], FVector::ZeroVector, 6.f, true);
			}
			break;
	}
}

void ABossLevelScript::FreePlayerView()
{
	Player->EndViewLock();
}

void ABossLevelScript::EnablePhysicsOn()
{
	ChairForHangman->EnablePhysics();
}