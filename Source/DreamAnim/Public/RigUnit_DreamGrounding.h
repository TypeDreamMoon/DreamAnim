// Copyright DreamMoon. All Rights Reserved.
#pragma once
#include "Units/RigUnit.h"
#include "RigUnit_DreamGrounding.generated.h"

/** Apply the current pose's requested hip displacement and counterbalance the upper body. */
USTRUCT(meta=(DisplayName="Dream Ground Pelvis", Category="DreamAnim|Grounding"))
struct DREAMANIM_API FRigUnit_DreamGroundPelvis : public FRigUnitMutable
{
	GENERATED_BODY()
	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta=(Input))
	FRigElementKey Pelvis;
	UPROPERTY(meta=(Input))
	FRigElementKey Spine;
	UPROPERTY(meta=(Input))
	FRigElementKey Chest;
	UPROPERTY(meta=(Input))
	float Balance = 1.f;
};

/** Resolve one limb from component-space targets attached to the incoming pose. */
USTRUCT(meta=(DisplayName="Dream Ground Leg", Category="DreamAnim|Grounding"))
struct DREAMANIM_API FRigUnit_DreamGroundLeg : public FRigUnitMutable
{
	GENERATED_BODY()
	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta=(Input))
	FRigElementKey Thigh;
	UPROPERTY(meta=(Input))
	FRigElementKey Calf;
	UPROPERTY(meta=(Input))
	FRigElementKey Foot;
	UPROPERTY(meta=(Input))
	bool Right = false;
};
