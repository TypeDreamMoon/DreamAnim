// Copyright DreamMoon. All Rights Reserved.
#include "AnimNode_DreamFootContact.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "TwoBoneIK.h"

void FAnimNode_DreamFootContact::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	Source.Initialize(Context);
	Fresh = true;
	Height = 0;
}

void FAnimNode_DreamFootContact::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	Source.CacheBones(Context);
	const FBoneContainer& Bones = Context.AnimInstanceProxy->GetRequiredBones();
	Hips.BoneName = Pelvis;
	Hips.Initialize(Bones);
	Feet[0].BoneName = LeftFoot;
	Feet[1].BoneName = RightFoot;
	Balls[0].BoneName = LeftBall;
	Balls[1].BoneName = RightBall;
	for (int32 I = 0; I < 2; ++I)
	{
		Feet[I].Initialize(Bones);
		Balls[I].Initialize(Bones);
	}
	Fresh = true;
}

void FAnimNode_DreamFootContact::PreUpdate(const UAnimInstance* Instance)
{
	OnGround = false;
	const auto* Mesh = Instance->GetSkelMeshComponent();
	const auto* Owner = Cast<ACharacter>(Instance->TryGetPawnOwner());
	if (!Mesh || !Owner || !Owner->GetCharacterMovement() || !Mesh->GetWorld()) return;
	World = Mesh->GetComponentTransform();
	OnGround = Owner->GetCharacterMovement()->IsMovingOnGround();
	if (!OnGround) return;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DreamFootContact), false, Owner);
	for (int32 I = 0; I < 2; ++I)
	{
		// Last evaluated contacts provide the horizontal probe origins. All queries stay on the game thread.
		FVector Probe = Mesh->GetSocketLocation(I == 0 ? LeftFoot : RightFoot);
		Probe.Z = World.GetLocation().Z;
		FHitResult Hit;
		auto& G = Ground[I];
		G.Valid = Mesh->GetWorld()->LineTraceSingleByChannel(Hit, Probe + FVector::UpVector * 48.0,
			Probe - FVector::UpVector * 58.0, ECC_Visibility, Params) && Hit.ImpactNormal.Z >= FMath::Cos(FMath::DegreesToRadians(MaxSlope));
		if (G.Valid)
		{
			G.Point = Hit.ImpactPoint;
			G.Normal = Hit.ImpactNormal;
		}
	}
}

void FAnimNode_DreamFootContact::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	GetEvaluateGraphExposedInputs().Execute(Context);
	Dt = Context.GetDeltaTime();
	Source.Update(Context);
}

void FAnimNode_DreamFootContact::Evaluate_AnyThread(FPoseContext& Output)
{
	Source.Evaluate(Output);
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	if (!OnGround || Weight <= 0.f || Dt > 0.15f || !Hips.IsValidToEvaluate(Bones) ||
		ReleaseHeight <= PlantHeight || MaxCorrection <= 0.f || MaxPelvisOffset < 0.f)
	{
		Fresh = true;
		Height = 0.f;
		return;
	}
	if (Fresh || (World.GetLocation() - Previous).SizeSquared() > FMath::Square(90.0))
	{
		Support[0] = Support[1] = FSupport();
		Height = 0.f;
		Fresh = false;
	}
	Previous = World.GetLocation();
	const float Alpha = FMath::Clamp(Weight, 0.f, 1.f);
	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	const auto PelvisIdx = Hips.GetCompactPoseIndex(Bones);
	const FVector Origin = CS.GetComponentSpaceTransform(PelvisIdx).GetLocation();
	struct FJob
	{
		bool Valid = false;
		FCompactPoseBoneIndex Foot, Knee, Hip;
		FTransform A, B, C;
		FVector Target, Contact, RollOffset = FVector::ZeroVector;
		double Error = 0;
		float Grip = 0;
	};
	FJob Jobs[2];
	float Desired = 0.f;
	for (int32 I = 0; I < 2; ++I)
	{
		auto& S = Support[I];
		auto& J = Jobs[I];
		const auto& G = Ground[I];
		if (!G.Valid || !Feet[I].IsValidToEvaluate(Bones) || !Balls[I].IsValidToEvaluate(Bones))
		{
			S = FSupport();
			continue;
		}
		J.Foot = Feet[I].GetCompactPoseIndex(Bones);
		J.Knee = Bones.GetParentBoneIndex(J.Foot);
		if (!J.Knee.IsValid()) continue;
		J.Hip = Bones.GetParentBoneIndex(J.Knee);
		if (!J.Hip.IsValid() || !Bones.GetParentBoneIndex(J.Hip).IsValid()) continue;
		auto Ancestor = Bones.GetParentBoneIndex(J.Hip);
		while (Ancestor.IsValid() && Ancestor != PelvisIdx) Ancestor = Bones.GetParentBoneIndex(Ancestor);
		if (!Ancestor.IsValid() || Bones.GetParentBoneIndex(Balls[I].GetCompactPoseIndex(Bones)) != J.Foot)
			continue;
		J.Valid = true;
		J.A = CS.GetComponentSpaceTransform(J.Hip);
		J.B = CS.GetComponentSpaceTransform(J.Knee);
		J.C = CS.GetComponentSpaceTransform(J.Foot);
		const FVector Ankle = J.C.GetLocation();
		const FVector Ball = CS.GetComponentSpaceTransform(Balls[I].GetCompactPoseIndex(Bones)).GetLocation();
		const double HeelLift = Ankle.Z - AnkleHeight;
		const double ToeLift = Ball.Z - BallHeight;
		const double Lift = FMath::Min(HeelLift, ToeLift);
		// Low shuffles and toe pivots may only clear the floor by millimetres.
		// An authored swing explicitly releases them, even under a crossfade.
		const bool Swing = Output.Curve.Get(I ? TEXT("DA_SwingR") : TEXT("DA_SwingL")) > 0.35f;
		const bool Toe = ToeLift + (S.Toe ? -0.35 : 0.35) < HeelLift;
		const FVector Contact = World.TransformPosition(Toe ? Ball : Ankle);
		const FVector Last = World.TransformPosition(S.Toe ? Ball : Ankle);
		// Transfer the world pin to the other support point when the shoe rolls.
		if (S.Planted && Toe != S.Toe) S.Anchor += Contact - Last;
		S.Toe = Toe;
		J.Contact = Contact;
		FVector Warp = Ankle - Origin;
		Warp.Z = 0;
		Warp *= FMath::Clamp(StrideScale, 0.7f, 1.25f) - 1.f;
		if (Swing || Lift > ReleaseHeight)
		{
			S.Planted = false;
			S.WasSwing = true;
		}
		if (!Swing && !S.Planted && Lift <= PlantHeight)
		{
			S.Anchor = Contact + World.TransformVector(Warp) + (S.WasSwing ? FVector::ZeroVector : S.Residual);
			S.WasSwing = false;
			S.Planted = true;
		}
		const FVector Gap = S.Anchor - Contact;
		const double Drift = Gap.Size2D();
		if (Drift > MaxCorrection * 1.45)
		{
			S.Planted = false;
			S.WasSwing = true;
		}
		const float Reach = 1.f - FMath::SmoothStep(1.f, 20.f, float(Lift));
		if (S.Planted)
		{
			J.Grip = 1.f - FMath::SmoothStep(PlantHeight, ReleaseHeight, float(Lift));
			S.Residual = FVector(Gap.X, Gap.Y, 0).GetClampedToMaxSize(MaxCorrection);
			J.Error = Drift;
		}
		else
		{
			S.Residual *= FMath::Exp(-Dt * 36.f);
		}
		const FVector XY = S.Planted ? FMath::Lerp(World.TransformVector(Warp), S.Residual, J.Grip)
			: S.Residual + World.TransformVector(Warp);
		const FVector FloorSample = Contact + XY * Alpha;
		const double FloorZ = G.Point.Z - ((FloorSample.X - G.Point.X)*G.Normal.X +
			(FloorSample.Y - G.Point.Y)*G.Normal.Y) / FMath::Max(G.Normal.Z, 0.25);
		const double Dz = FMath::Clamp(FloorZ - World.GetLocation().Z + SoleDepth, -35.0, 35.0);
		const double Surface = FMath::Max(Dz * Reach, Dz - Lift);
		J.Target = Ankle + World.InverseTransformVector(FVector(XY.X, XY.Y, Surface)) * Alpha;
		if (Reach > 0.f)
		{
			const FQuat Tilt = FQuat::FindBetweenNormals(FVector::UpVector,
				World.InverseTransformVectorNoScale(G.Normal));
			const FQuat Delta = FQuat::Slerp(FQuat::Identity, Tilt, Reach*Alpha);
			J.C.SetRotation(Delta * J.C.GetRotation());
			if (Toe)
			{
				// Rotate around the planted ball instead of dragging it around the ankle on slopes.
				J.RollOffset = Delta.RotateVector(Ball - Ankle) - (Ball - Ankle);
				J.Target -= J.RollOffset;
			}
		}
		// Offset the pelvis just enough for the lower target to remain reachable without stretching.
		const double Length = FVector::Dist(J.A.GetLocation(), J.B.GetLocation()) +
			FVector::Dist(J.B.GetLocation(), Ankle);
		const FVector ToHip = J.A.GetLocation() - J.Target;
		const double LimitZ = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Length-0.2) - ToHip.SizeSquared2D()));
		if (Reach > 0.2f) Desired = FMath::Min(Desired, float(LimitZ - ToHip.Z));
	}
	Desired = FMath::Clamp(Desired, -MaxPelvisOffset, 0.f);
	Height = FMath::Lerp(Height, Desired, 1.f - FMath::Exp(-Dt * 25.f));
	const FVector Offset(0,0,Height);
	const auto Parent = Bones.GetParentBoneIndex(PelvisIdx);
	const FTransform ParentTM = Parent.IsValid() ? CS.GetComponentSpaceTransform(Parent) : FTransform::Identity;
	Output.Pose[PelvisIdx].AddToTranslation(ParentTM.InverseTransformVector(Offset));
	for (int32 I = 0; I < 2; ++I)
	{
		FJob& J = Jobs[I];
		if (!J.Valid) continue;
		FTransform HipParent = CS.GetComponentSpaceTransform(Bones.GetParentBoneIndex(J.Hip));
		HipParent.AddToTranslation(Offset);
		J.A.AddToTranslation(Offset);
		J.B.AddToTranslation(Offset);
		const FVector OldFoot = J.C.GetLocation();
		J.C.AddToTranslation(Offset);
		const FVector Pole = J.B.GetLocation() + (J.B.GetLocation() - (J.A.GetLocation() + J.C.GetLocation()) * 0.5) * 3.0;
		AnimationCore::SolveTwoBoneIK(J.A, J.B, J.C, Pole, J.Target, false, 1.0, 1.0);
		Output.Pose[J.Hip] = J.A.GetRelativeTransform(HipParent);
		Output.Pose[J.Knee] = J.B.GetRelativeTransform(J.A);
		Output.Pose[J.Foot] = J.C.GetRelativeTransform(J.B);
		const FVector Solved = J.Contact + World.TransformVector(J.C.GetLocation() - OldFoot + J.RollOffset);
		Output.Curve.Set(I ? TEXT("DA_LockR") : TEXT("DA_LockL"), J.Grip);
		Output.Curve.Set(I ? TEXT("DA_ToeR") : TEXT("DA_ToeL"), Support[I].Toe ? 1.f : 0.f);
		Output.Curve.Set(I ? TEXT("DA_BeforeR") : TEXT("DA_BeforeL"), float(J.Error));
		Output.Curve.Set(I ? TEXT("DA_AfterR") : TEXT("DA_AfterL"),
			Support[I].Planted ? float((Solved - Support[I].Anchor).Size2D()) : 0.f);
	}
	Output.Curve.Set(TEXT("DA_Pelvis"), Height);
}
