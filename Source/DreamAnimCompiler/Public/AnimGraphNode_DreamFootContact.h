// Copyright DreamMoon. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "AnimGraphNode_Base.h"
#include "AnimNode_DreamFootContact.h"
#include "AnimGraphNode_DreamFootContact.generated.h"

UCLASS()
class DREAMANIMCOMPILER_API UAnimGraphNode_DreamFootContact : public UAnimGraphNode_Base
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category=Settings)
	FAnimNode_DreamFootContact Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type) const override
	{
		return NSLOCTEXT("DreamAnim", "FootContact", "Dream Foot Contact");
	}
	virtual FString GetNodeCategory() const override { return TEXT("Dream Anim"); }
	virtual FText GetTooltipText() const override
	{
		return NSLOCTEXT("DreamAnim", "FootContactHelp", "World-space heel and toe support, stride and two-bone placement.");
	}
};
