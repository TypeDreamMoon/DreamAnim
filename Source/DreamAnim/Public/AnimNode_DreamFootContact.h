// Copyright DreamMoon. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimNodeBase.h"
#include "AnimNode_DreamFootContact.generated.h"

/** Sole support is tracked in world space. Swing, toe-off and discontinuities release the constraint. */
USTRUCT(BlueprintInternalUseOnly)
struct DREAMANIM_API FAnimNode_DreamFootContact : public FAnimNode_Base
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category=Links)
	FPoseLink Source;
	/** Pass current targets as pose attributes to DreamGroundPelvis and DreamGroundLeg instead of writing bones. */
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault))
	bool RigSolve = false;
	/** The player has yielded to an idle pose. Never seek a new stance during a jump or a turn. */
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault))
	bool Resting = false;
	/** Seconds to left/right strike, plus forward contact offset in cm. Zero disables the phase probe. */
	UPROPERTY(EditAnywhere, Category=Prediction, meta=(PinShownByDefault))
	FVector3f LandingTimes = FVector3f::ZeroVector;
	/** Distances behind foot, beyond ball and across half the outsole, cm. */
	UPROPERTY(EditAnywhere, Category=Contact)
	FVector SoleMargins = FVector(3.,5.,3.);
	UPROPERTY(EditAnywhere, Category=Contact, meta=(ClampMin="0",ClampMax="40"))
	float StanceRange = 24.f;
	/** Resting ankle offsets from the mesh origin, forward and right (cm). */
	UPROPERTY(EditAnywhere, Category=Contact)
	FVector2D StandLeft = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, Category=Contact)
	FVector2D StandRight = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, Category=Rig)
	FName Pelvis = TEXT("pelvis");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName LeftFoot = TEXT("foot_l");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName RightFoot = TEXT("foot_r");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName LeftBall = TEXT("ball_l");
	UPROPERTY(EditAnywhere, Category=Rig)
	FName RightBall = TEXT("ball_r");

	/** Distances in centimetres above the mesh reference plane. */
	UPROPERTY(EditAnywhere, Category=Rig)
	float AnkleHeight = 12.f;
	UPROPERTY(EditAnywhere, Category=Rig)
	float BallHeight = 2.f;
	UPROPERTY(EditAnywhere, Category=Rig)
	float SoleDepth = 0.f;
	UPROPERTY(EditAnywhere, Category=Contact)
	float PlantHeight = 0.32f;
	UPROPERTY(EditAnywhere, Category=Contact)
	float ReleaseHeight = 1.15f;
	UPROPERTY(EditAnywhere, Category=Contact)
	float MaxCorrection = 25.f;
	UPROPERTY(EditAnywhere, Category=Contact)
	float MaxPelvisOffset = 10.f;
	UPROPERTY(EditAnywhere, Category=Contact)
	float MaxSlope = 40.f;
	/** Predict the next tread along the heading. Set to zero to disable preview traces. */
	UPROPERTY(EditAnywhere, Category=Prediction, meta=(ClampMin="0", ClampMax="0.4"))
	float LookAheadSeconds = 0.20f;
	UPROPERTY(EditAnywhere, Category=Prediction, meta=(ClampMin="0"))
	float MaxStepHeight = 40.f;
	UPROPERTY(EditAnywhere, Category=Prediction, meta=(ClampMin="0"))
	float ToeClearance = 5.f;
	/** Reserve knee flexion near full reach. Zero disables the reserve. */
	UPROPERTY(EditAnywhere, Category=Contact, meta=(ClampMin="0", ClampMax="20"))
	float SoftKneeDegrees = 12.f;
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault))
	float StrideScale = 1.f;
	/** Pelvis shift in cm to actor right. The feet retain their pre-shift world goals. */
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault))
	float LateralShift = 0.f;
	/** Turn the horizontal swing trajectory towards travel. Units are degrees. */
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault))
	float SwingYaw = 0.f;
	/** Transition support. 0 keeps standard contact, 0.5 guards a shuffle,
	 * 1 releases a trailing plant when accelerating from a stop. */
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault,ClampMin="0",ClampMax="1"))
	float Transfer = 0.f;
	/** Flat-ground walking stop. Preserve the support and close one shoe at a time. */
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault))
	bool Settle = false;
	UPROPERTY(EditAnywhere, Category=Contact, meta=(PinShownByDefault))
	float Weight = 1.f;

	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	virtual bool HasPreUpdate() const override { return true; }
	virtual void PreUpdate(const UAnimInstance* Instance) override;
private:
	struct FGround
	{
		bool Valid = false;
		FVector Point = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		uint32 Base = 0;
		FTransform Frame = FTransform::Identity;
		bool HasSeat = false;
		FVector Seat = FVector::ZeroVector;
		float NextRise = 0;
		float TimeToLand = 0;
		float StrikeDistance = 0;
		float Ahead = 0;
		float Distance = 0;
		// Short tread profile in world space. Filled on the game thread only.
		FVector Axis = FVector::ZeroVector;
		FVector Origin = FVector::ZeroVector;
		struct FLip { double X, LowXHeight, HighXHeight; };
		FLip Lips[3]{};
		int32 Count = 0;
	};
	struct FSupport
	{
		FVector LastAnkle = FVector::ZeroVector;
		FVector LastBall = FVector::ZeroVector;
		FVector StopBall = FVector::ZeroVector;
		bool History = false;
		bool Planted = false;
		bool Toe = false;
		bool WasSwing = false;
		bool Held = false;
		float ReturnAge = 1.f;
		FVector ReturnFrom = FVector::ZeroVector;
		FVector Anchor = FVector::ZeroVector;
		FVector Residual = FVector::ZeroVector;
		FVector LocalPin = FVector::ZeroVector;
		uint32 BaseId = 0;
		float Clearance = 0;
		FVector FreeAnkle = FVector::ZeroVector;
		float StepAge = 0;
		float StepSpan = 0;
		FVector Departure = FVector::ZeroVector;
		bool Second = false;
	};
	FBoneReference Hips;
	FBoneReference Feet[2], Balls[2];
	FGround Ground[2];
	// Only touched in PreUpdate on the game thread. Never access a primitive in RigVM.
	struct FSeat
	{
		TWeakObjectPtr<UPrimitiveComponent> Surface;
		FVector Local = FVector::ZeroVector;
		FVector Facing = FVector::ZeroVector;
		FVector Previous = FVector::ZeroVector;
	};
	FSeat Seats[2];
	TWeakObjectPtr<UPrimitiveComponent> ShoeBase[2];
	float RestAge = 0.f;
	float StanceLimit = 0.f;
	float Lean = 0.f;
	// CharacterMovement owns transport. The solver only moves the rendered skeleton.
	FTransform SupportFrame = FTransform::Identity;
	uint32 SupportId = 0;
	FSupport Support[2];
	struct FLegHistory
	{
		bool Valid = false;
		float Bend = 0;
		float BendRate = 0;
		FVector Pole = FVector::ZeroVector;
	};
	FLegHistory Legs[2];
	float SettleAge = 0;
	int32 FirstStep = INDEX_NONE;
	float Descent = 0;
	float GroundSpeed = 0;
	FVector RightAxis = FVector::RightVector;
	float PelvisRate = 0;
	FVector PlantBias = FVector::ZeroVector;
	float SmoothedRise = 0;
	float StepOffset = 0;
	FTransform World = FTransform::Identity;
	FVector Previous = FVector::ZeroVector;
	float Dt = 0.f;
	float Height = 0.f;
	bool OnGround = false;
	bool Fresh = true;
};
