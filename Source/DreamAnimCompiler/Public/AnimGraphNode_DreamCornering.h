// Copyright DreamMoon. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_Base.h"
#include "AnimNode_DreamCornering.h"
#include "AnimGraphNode_DreamCornering.generated.h"

UCLASS()
class DREAMANIMCOMPILER_API UAnimGraphNode_DreamCornering : public UAnimGraphNode_Base
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category=Settings)
	FAnimNode_DreamCornering Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type) const override
	{
		return NSLOCTEXT("DreamAnim", "Cornering", "Dream Cornering");
	}
	virtual FString GetNodeCategory() const override { return TEXT("Dream Anim"); }
	virtual FText GetTooltipText() const override
	{
		return NSLOCTEXT("DreamAnim", "CorneringHelp", "Bank the torso and lead a turn without changing root motion.");
	}
};
