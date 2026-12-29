// Copyright DreamMoon. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNodeBase.h"
#include "AnimNode_DreamCornering.generated.h"

/** Add turn response to the incoming stride. Positive bank and gaze turn to actor right. */
USTRUCT(BlueprintInternalUseOnly)
struct DREAMANIM_API FAnimNode_DreamCornering : public FAnimNode_Base
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category=Links)
	FPoseLink Source;
	UPROPERTY(EditAnywhere, Category=Rig)
	FName LowerSpine = TEXT("spine_01");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName UpperSpine = TEXT("spine_03");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName Neck = TEXT("neck_01");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName LeftArm = TEXT("upperarm_l");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName RightArm = TEXT("upperarm_r");
	UPROPERTY(EditAnywhere, Category=Cornering, meta=(PinShownByDefault))
	float Bank = 0.f;
	UPROPERTY(EditAnywhere, Category=Cornering, meta=(PinShownByDefault))
	float LookYaw = 0.f;
	UPROPERTY(EditAnywhere, Category=Cornering, meta=(PinShownByDefault))
	float ChestYaw = 0.f;
	UPROPERTY(EditAnywhere, Category=Cornering, meta=(PinShownByDefault))
	float Load = 0.f;
	UPROPERTY(EditAnywhere, Category=Cornering, meta=(PinShownByDefault))
	float ArmLag = 0.f;
	UPROPERTY(EditAnywhere, Category=Cornering, meta=(PinShownByDefault))
	float Weight = 1.f;

	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	virtual bool HasPreUpdate() const override { return true; }
	virtual void PreUpdate(const UAnimInstance* Instance) override;
private:
	FBoneReference Links[5];
	FVector Forward = FVector::ForwardVector;
};
