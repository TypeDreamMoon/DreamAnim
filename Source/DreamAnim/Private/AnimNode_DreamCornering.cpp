// Copyright DreamMoon. All Rights Reserved.
#include "AnimNode_DreamCornering.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"

void FAnimNode_DreamCornering::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	Source.Initialize(Context);
}

void FAnimNode_DreamCornering::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	Source.CacheBones(Context);
	const FBoneContainer& Bones = Context.AnimInstanceProxy->GetRequiredBones();
	const FName Names[] = {LowerSpine, UpperSpine, Neck, LeftArm, RightArm};
	for (int I=0; I<UE_ARRAY_COUNT(Links); ++I)
	{
		Links[I].BoneName = Names[I];
		Links[I].Initialize(Bones);
	}
}

void FAnimNode_DreamCornering::PreUpdate(const UAnimInstance* Instance)
{
	const auto* Owner = Instance->TryGetPawnOwner();
	const auto* Mesh = Instance->GetSkelMeshComponent();
	Forward = Owner && Mesh ? Mesh->GetComponentTransform().InverseTransformVectorNoScale(
		Owner->GetActorForwardVector()).GetSafeNormal2D() : FVector::ForwardVector;
}

void FAnimNode_DreamCornering::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	GetEvaluateGraphExposedInputs().Execute(Context);
	Source.Update(Context);
}

void FAnimNode_DreamCornering::Evaluate_AnyThread(FPoseContext& Output)
{
	Source.Evaluate(Output);
	const auto& Bones = Output.Pose.GetBoneContainer();
	const float Alpha = FMath::Clamp(Weight,0.f,1.f);
	if (Alpha <= 0.f || Forward.IsNearlyZero() || !Links[0].IsValidToEvaluate(Bones) ||
		!Links[1].IsValidToEvaluate(Bones)) return;
	// Optional signed credits come from the actual evaluated mix, including
	// clip crossfades. A pose on the way out must not reverse the requested turn.
	auto Remaining = [&Output](float Target, FName Curve)
	{
		const float Credit = Output.Curve.Get(Curve);
		return Target - FMath::Clamp(Credit,FMath::Min(Target,0.f),FMath::Max(Target,0.f));
	};
	const float Roll = Alpha * Remaining(FMath::Clamp(Bank,-24.f,24.f),TEXT("DA_BakedBank"));
	const float Look = Alpha * Remaining(FMath::Clamp(LookYaw,-38.f,38.f),TEXT("DA_BakedLook"));
	const float Twist = Alpha * Remaining(FMath::Clamp(ChestYaw,-24.f,24.f),TEXT("DA_BakedChest"));
	const float Pitch = Alpha * Remaining(FMath::Clamp(Load,-8.f,10.f),TEXT("DA_BakedLoad"));
	const float Trail = Alpha * FMath::Clamp(ArmLag,-12.f,12.f);
	Output.Curve.Set(TEXT("DA_Bank"),Alpha * FMath::Clamp(Bank,-24.f,24.f));
	Output.Curve.Set(TEXT("DA_LeadYaw"),Alpha * FMath::Clamp(LookYaw,-38.f,38.f));
	Output.Curve.Set(TEXT("DA_ResidualBank"),Roll);
	if (FMath::Abs(Roll)+FMath::Abs(Look)+FMath::Abs(Twist)+FMath::Abs(Pitch)+FMath::Abs(Trail) < 0.001f) return;
	FCSPose<FCompactPose> Original;
	Original.InitPose(Output.Pose);
	const FVector Up = FVector::UpVector;
	const FVector Right = FVector::CrossProduct(Up,Forward);
	// Express each additive rotation in the original parent frame. The source
	// still owns breathing, gait phase, forearm motion and the hand pose.
	auto Apply = [&](int I, float Side, float Yaw, float Bow)
	{
		if (!Links[I].IsValidToEvaluate(Bones)) return;
		const auto Bone = Links[I].GetCompactPoseIndex(Bones);
		const auto Parent = Bones.GetParentBoneIndex(Bone);
		if (!Parent.IsValid()) return;
		const FQuat Basis = Original.GetComponentSpaceTransform(Parent).GetRotation();
		const FQuat Delta = FQuat(Up,FMath::DegreesToRadians(Yaw)) *
			FQuat(Forward,FMath::DegreesToRadians(-Side)) * FQuat(Right,FMath::DegreesToRadians(Bow));
		Output.Pose[Bone].SetRotation((Basis.Inverse()*Delta*Basis*Output.Pose[Bone].GetRotation()).GetNormalized());
	};
	Apply(0, Roll*.64f, Twist*.35f, Pitch*.52f);
	Apply(1, Roll*.36f, Twist*.65f, Pitch*.48f);
	Apply(2, -Roll*.65f, Look-Twist, -Pitch*.80f);
	// Let the outside arm open slightly. Keep the inside arm clear of the ribs.
	Apply(3, -Roll*(Roll>0.f ? .45f : .90f), -Trail, -Pitch*.6f);
	Apply(4, -Roll*(Roll<0.f ? .45f : .90f), -Trail, -Pitch*.6f);
}
