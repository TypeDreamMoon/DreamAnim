// Copyright DreamMoon. All Rights Reserved.
#include "AnimNode_DreamFootContact.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "TwoBoneIK.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/AttributeTypes.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarDreamGroundRig(TEXT("a.DreamAnim.GroundRig"),1,
	TEXT("0: legacy contact. 1: use rig planning on opted-in graphs."));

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
	RightAxis = World.InverseTransformVectorNoScale(Owner->GetActorRightVector()).GetSafeNormal2D();
	OnGround = Owner->GetCharacterMovement()->IsMovingOnGround();
	if (!OnGround)
	{
		RestAge=0.f;
		for (auto& Seat : Seats) Seat = FSeat();
		return;
	}
	const auto* Base = Cast<UPrimitiveComponent>(Owner->GetMovementBaseObject());
	const bool Carried = Base && Base->Mobility == EComponentMobility::Movable;
	SupportId = Carried ? Base->GetUniqueID() : 0;
	SupportFrame = Carried ? Base->GetComponentTransform() : FTransform::Identity;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DreamFootContact), false, Owner);
	const FVector Velocity = Owner->GetCharacterMovement()->Velocity;
	const double Speed = Velocity.Size2D();
	GroundSpeed = float(Speed);
	const bool Plan = RigSolve && CVarDreamGroundRig.GetValueOnGameThread()!=0;
	const bool Stand = Plan && Resting && !Fresh && Speed<185. && Dt>0.f && Dt<.08f &&
		FVector::DistSquared(Previous,World.GetLocation())<FMath::Square(40.);
	RestAge = Stand ? RestAge+Dt : 0.f;
	const FVector Ahead = Velocity.GetSafeNormal2D();
	const double MinZ = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(MaxSlope, 0.f, 80.f)));
	auto Trace = [&](FVector Start, FHitResult& Hit)
	{
		Start.Z = World.GetLocation().Z;
		return Mesh->GetWorld()->LineTraceSingleByChannel(Hit, Start + FVector::UpVector * 48.0,
			Start - FVector::UpVector * 58.0, ECC_Visibility, Params) && Hit.ImpactNormal.Z >= MinZ;
	};
	for (int32 I = 0; I < 2; ++I)
	{
		// A planted foot can still be on the previous tread while the capsule has stepped up.
		const FSupport& Pin = Support[I];
		const FVector Foot = Mesh->GetSocketLocation(I == 0 ? LeftFoot : RightFoot);
		auto& Seat = Seats[I];
		if (!Stand) Seat=FSeat();
		FVector Probe = Foot;
		if (!Fresh && Pin.Planted && (World.GetLocation() - Previous).Size2D() < 90.0)
		{
			Probe = Pin.Anchor;
			const auto* PreviousBase = ShoeBase[I].Get();
			if (Plan && Pin.BaseId && PreviousBase && PreviousBase->GetUniqueID()==Pin.BaseId)
			{
				const FVector CarriedPoint = PreviousBase->GetComponentTransform().TransformPosition(Pin.LocalPin);
				if (FVector::DistSquared(CarriedPoint,Pin.Anchor)<FMath::Square(75.)) Probe=CarriedPoint;
			}
			else if (Pin.BaseId && Pin.BaseId == SupportId)
				Probe = SupportFrame.TransformPosition(Pin.LocalPin);
		}
		FHitResult Hit;
		auto& G = Ground[I];
		G = FGround();
		G.Valid = Trace(Probe, Hit);
		if (G.Valid)
		{
			auto SetBase = [&](UPrimitiveComponent* Primitive)
			{
				// Do not pull the player onto a moving step while standing on the station.
				const bool Mobile = SupportId && Primitive && Primitive->Mobility==EComponentMobility::Movable;
				G.Base=Mobile ? Primitive->GetUniqueID() : 0;
				G.Frame=Mobile ? Primitive->GetComponentTransform() : FTransform::Identity;
				ShoeBase[I]=Mobile ? Primitive : nullptr;
			};
			if (Plan) SetBase(Hit.GetComponent());
			G.Point = Hit.ImpactPoint;
			G.Normal = Hit.ImpactNormal;
			if (LookAheadSeconds <= 0.f || MaxStepHeight <= 0.f) continue;
			const FVector Ball = Mesh->GetSocketLocation(I == 0 ? LeftBall : RightBall);
			G.Axis = (Ball - Foot).GetSafeNormal2D();
			// A toe pointing straight down has a nearly arbitrary horizontal axis.
			// Follow the direction of travel through that part of the swing.
			if (Speed >= 20.0 && (G.Axis.Dot(Ahead) < 0.65 || (Ball - Foot).Size2D() < 7.0))
				G.Axis = Ahead;
			G.Origin = Foot;
			// Sample both ends of a shoe. A single centre ray misses a toe on a
			// higher tread or a heel still on the ledge while descending.
			FHitResult Low;
			double Begin = -25.0;
			bool HasLow = Trace(Foot + G.Axis * Begin, Low);
			for (double End : {0.0, 25.0, 50.0})
			{
				FHitResult High;
				const bool HasHigh = Trace(Foot + G.Axis * End, High);
				if (HasLow && HasHigh && Low.ImpactNormal.Z > 0.98 && High.ImpactNormal.Z > 0.98)
				{
					const double Difference = High.ImpactPoint.Z - Low.ImpactPoint.Z;
					if (FMath::Abs(Difference) > 2.0 && FMath::Abs(Difference) <= MaxStepHeight + 0.1)
					{
						double A = Begin, B = End;
						for (int Refinement = 0; Refinement < 4; ++Refinement)
						{
							const double Mid = 0.5 * (A + B);
							FHitResult Test;
							if (!Trace(Foot + G.Axis * Mid, Test)) break;
							if (FMath::Abs(Test.ImpactPoint.Z - Low.ImpactPoint.Z) < 1.0) A = Mid;
							else B = Mid;
						}
						G.Lips[G.Count++] = {0.5 * (A + B), Low.ImpactPoint.Z, High.ImpactPoint.Z};
					}
				}
				Begin = End;
				HasLow = HasHigh;
				Low = High;
			}
			if (Stand && Pin.History && RestAge>0.f &&
				(G.Count || Seat.Surface.IsValid() || FMath::Abs(G.Point.Z-World.GetLocation().Z+SoleDepth)>3.))
			{
				// The foot shape is measured along the actual boot direction. Reject a
				// footprint straddling two treads even when the two bone centres look safe.
				const FVector Axis=Owner->GetActorForwardVector().GetSafeNormal2D();
				const FVector Side=FVector::CrossProduct(FVector::UpVector,Axis);
				const double Length=FMath::Clamp((Ball-Foot).Size2D(),11.5,18.);
				const FVector2D Rest = I ? StandRight : StandLeft;
				const FVector Origin = Rest.IsNearlyZero() ? World.TransformPosition(Pin.FreeAnkle) :
					World.GetLocation()+Axis*Rest.X+Side*Rest.Y+Ahead*(.5*Speed*Speed/1100.);
				// Bias toward the current tread when a boot is already there.
				// The target is latched in its component's own frame below.
				auto Accept = [&](FVector Point)
				{
					FHitResult Center;
					if (!Trace(Point,Center) || !Center.GetComponent() || Center.ImpactNormal.Z<.99 ||
						FMath::Abs(Center.ImpactPoint.Z-World.GetLocation().Z+SoleDepth)>StanceRange) return false;
					const auto Check=[&](double X,double Y)
					{
						FHitResult Sample;
						if (!Trace(Point + Axis*X + Side*Y,Sample) || !Sample.GetComponent() || Sample.ImpactNormal.Z<.99) return false;
						const bool Same=Sample.GetComponent()==Center.GetComponent();
						if (!Same && (SupportId || Sample.GetComponent()->Mobility==EComponentMobility::Movable)) return false;
						return FMath::Abs(Sample.ImpactPoint.Z-Center.ImpactPoint.Z)<.65;
					};
					for (double Offset : {-SoleMargins.Z,SoleMargins.Z})
						if (!Check(-SoleMargins.X,Offset*.7) || !Check(Length,Offset) ||
							!Check(Length+SoleMargins.Y,Offset*.7)) return false;
					auto* Component=Center.GetComponent();
					G.HasSeat=true;
					G.Seat=Center.ImpactPoint;
					SetBase(Component);
					Seat.Surface=Component;
					Seat.Local=Component->GetComponentTransform().InverseTransformPosition(G.Seat);
					Seat.Facing=Axis;
					Seat.Previous=G.Seat;
					return true;
				};
				if (auto* Old=Seat.Surface.Get())
				{
					const FVector Stored=Old->GetComponentTransform().TransformPosition(Seat.Local);
					if ((Stored-Seat.Previous).Size()<40. && (Stored-Origin).Size2D()<25. &&
						Seat.Facing.Dot(Axis)>.97) Accept(Stored);
				}
				if (!G.HasSeat)
				{
					Seat=FSeat();
					if (!Accept(Origin))
					{
						const double Direction=(Foot-Origin).Dot(Axis)>0. ? 1. : -1.;
						for (int D=2;D<=18;D+=2)
							if (Accept(Origin+Axis*(D*Direction)) || Accept(Origin-Axis*(D*Direction))) break;
					}
				}
			}
			if (Speed < 20.0) continue;
			// The input available at PreUpdate is the previous evaluation. Advance
			// its strike clock once. On a belt velocity is already base-relative.
			const float Seconds=(I ? LandingTimes.Y : LandingTimes.X)-Dt;
			if (Plan && Seconds>0.f && Seconds<=LookAheadSeconds && LandingTimes.Z>0.f)
			{
				const double Distance=FMath::Min(90.,Speed*Seconds+LandingTimes.Z);
				const FVector Forecast=Foot+Ahead*(Distance-(Foot-World.GetLocation()).Dot(Ahead));
				FHitResult Future;
				if (Trace(Forecast,Future) && Future.ImpactNormal.Z>.98)
				{
					const double Delta=Future.ImpactPoint.Z-G.Point.Z;
					if (FMath::Abs(Delta)<=MaxStepHeight)
					{
						G.NextRise=float(Delta);
						G.TimeToLand=Seconds;
						G.StrikeDistance=float(Distance);
					}
				}
			}
			const double Lead = FMath::Clamp(Speed * LookAheadSeconds, 12.0, 90.0);
			const double Forward = (Foot - World.GetLocation()).Dot(Ahead);
			// Use the first reachable height change. Never jump across a void or infer
			// a step from a continuous ramp.
			for (double D : {Lead * 0.48, Lead})
			{
				FHitResult Next;
				if (!Trace(Foot + Ahead * (D - Forward), Next)) break;
				const double Delta = (Next.ImpactPoint - G.Point).Dot(G.Normal);
				if (FMath::Abs(Delta) < 2.0) continue;
				if (FMath::Abs(Delta) <= MaxStepHeight && D - Forward > 0.0)
				{
					G.Ahead = float(Delta);
					G.Distance = float(D);
				}
				break;
			}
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
		Legs[0] = Legs[1] = FLegHistory();
		PelvisRate = 0.f;
		PlantBias = FVector::ZeroVector;
		SmoothedRise = StepOffset = Descent = 0.f;
		FirstStep = INDEX_NONE;
		StanceLimit = MaxPelvisOffset;
		Lean = 0.f;
		Previous = World.GetLocation();
		Height = 0.f;
		Fresh = false;
	}
	const bool Plan = RigSolve && CVarDreamGroundRig.GetValueOnAnyThread()!=0;
	auto Send = [&](FName Name, const FTransform& Value)
	{
		const UE::Anim::FAttributeId Key(Name,FCompactPoseBoneIndex(0));
		Output.CustomAttributes.FindOrAdd<FTransformAnimationAttribute>(Key)->Value = Value;
	};
	const float RiseDelta = float(World.GetLocation().Z - Previous.Z);
	Previous = World.GetLocation();
	const float Alpha = FMath::Clamp(Weight, 0.f, 1.f);
	// A braking clip has little time to catch the free leg. Slow its fold
	// while the supporting leg keeps a soft knee through the heel strike.
	const bool Braking = Output.Curve.Get(TEXT("DA_PlantL")) > .01f ||
		Output.Curve.Get(TEXT("DA_PlantR")) > .01f;
	const float ShortStride=Plan ? FMath::Clamp(Output.Curve.Get(TEXT("DA_ShortStride")),0.f,1.f) : 0.f;
	const float Stair = FMath::Clamp(Output.Curve.Get(TEXT("DA_Stair")),-1.f,1.f);
	// A cycle may start with full terrain weight. Ramp the extra compression
	// independently so that the pelvis cannot lose an entire riser in one tick.
	Descent = FMath::FInterpConstantTo(Descent,FMath::Max(0.f,-Stair),Dt,10.f);
	const float Downhill = Descent*FMath::SmoothStep(250.f,535.f,GroundSpeed);
	const auto Flat = [&](int32 I)
	{
		const auto& G = Ground[I];
		return G.Valid && !G.Count && G.Normal.Z > .997 && FMath::Abs(G.Ahead)<2.f && Support[I].History;
	};
	if (!Settle || SupportId || !Flat(0) || !Flat(1) || GroundSpeed>210.f)
		FirstStep = INDEX_NONE;
	else
	{
		if (FirstStep == INDEX_NONE)
		{
			// Commit to the shoe already travelling. When both heels are down,
			// let the trailing foot close first instead of swapping the feet.
			for (auto& S : Support) S.StopBall = S.LastBall;
			const auto& L = Support[0];
			const auto& R = Support[1];
			const double Lead = World.InverseTransformVector(L.LastBall-R.LastBall).Dot(
				FVector::CrossProduct(RightAxis,FVector::UpVector));
			// A long split at heel strike can still report the trailing toe as
			// planted. Release that toe before the knee runs out of reach.
			FirstStep = FMath::Abs(Lead)<40. && L.Planted != R.Planted ? int32(L.Planted) : int32(Lead>0.);
			SettleAge = 0.f;
		}
		SettleAge += Dt;
	}
	const bool MoveRightFirst = Support[0].Planted && !Support[1].Planted;
	const float Request = FMath::Clamp(LateralShift,-6.f,6.f);
	const float BakedShift = FMath::Clamp(Output.Curve.Get(TEXT("DA_BakedShift")),
		FMath::Min(0.f,Request),FMath::Max(0.f,Request));
	const FVector Shift = RightAxis * (Alpha * (Request-BakedShift));
	const FQuat Steering(FVector::UpVector,FMath::DegreesToRadians(FMath::Clamp(SwingYaw,-20.f,20.f)));
	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	const auto PelvisIdx = Hips.GetCompactPoseIndex(Bones);
	const FVector Origin = CS.GetComponentSpaceTransform(PelvisIdx).GetLocation();
	struct FJob
	{
		bool Valid = false;
		FCompactPoseBoneIndex Foot, Knee, Hip;
		FTransform A, B, C;
		FVector Target, Contact, FootToBall, RollOffset = FVector::ZeroVector;
		double DepartureLift = 0;
		double Error = 0;
		double Upper = 0, Lower = 0;
		bool OnStep = false;
		float Grip = 0;
	};
	FJob Jobs[2];
	float Desired = 0.f;
	const bool Seating = Plan && Resting && (Ground[0].HasSeat || Ground[1].HasSeat);
	// Keep the extended travel budget through lift-off instead of popping
	// the hips to the regular clamp on the first movement tick.
	StanceLimit = Seating ? FMath::Max(MaxPelvisOffset,StanceRange) :
		FMath::Max(MaxPelvisOffset,StanceLimit-Dt*80.f);
	FVector Stance = FVector::ZeroVector;
	for (int32 I = 0; I < 2; ++I)
	{
		auto& S = Support[I];
		auto& J = Jobs[I];
		const auto& G = Ground[I];
		if (!G.Valid || !Feet[I].IsValidToEvaluate(Bones) || !Balls[I].IsValidToEvaluate(Bones))
		{
			S = FSupport();
			Legs[I] = FLegHistory();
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
		J.FootToBall = Ball - Ankle;
		const double HeelLift = Ankle.Z - AnkleHeight;
		const double ToeLift = Ball.Z - BallHeight;
		const double Lift = FMath::Min(HeelLift, ToeLift);
		// Low shuffles and toe pivots may only clear the floor by millimetres.
		// An authored swing explicitly releases them, even under a crossfade.
		const bool Restart = Transfer > .75f && !SupportId;
		const bool Retain = Restart && S.Planted && GroundSpeed < 205.f && Lift <= PlantHeight;
		const bool Swing = !Retain && Output.Curve.Get(I ? TEXT("DA_SwingR") : TEXT("DA_SwingL")) > 0.35f;
		const bool Toe = ToeLift + (S.Toe ? -0.35 : 0.35) < HeelLift;
		const FVector Contact = World.TransformPosition(Toe ? Ball : Ankle);
		const FVector Last = World.TransformPosition(S.Toe ? Ball : Ankle);
		S.FreeAnkle=Ankle;
		const uint32 FootBase=Plan ? G.Base : SupportId;
		const FTransform& FootFrame=Plan ? G.Frame : SupportFrame;
		if (S.Planted && S.BaseId != FootBase)
		{
			// A handoff keeps the last world pin. Never replay the departing
			// step's transform or restart the swing at each tread.
			S.BaseId = FootBase;
		}
		else if (S.Planted && FootBase)
		{
			const FVector CarriedPin = FootFrame.TransformPosition(S.LocalPin);
			if (FVector::DistSquared(CarriedPin,S.Anchor) < FMath::Square(90.0))
				S.Anchor = CarriedPin;
			else
				S = FSupport();
		}
		// Transfer the world pin to the other support point when the shoe rolls.
		if (S.Planted && Toe != S.Toe) S.Anchor += Contact - Last;
		S.Toe = Toe;
		J.Contact = Contact;
		FVector Warp = Ankle - Origin;
		Warp.Z = 0;
		Warp = Steering.RotateVector(Warp)*FMath::Clamp(StrideScale,0.7f,1.25f) - Warp;
		const bool Plant = Retain || (!Swing && Output.Curve.Get(I ? TEXT("DA_PlantR") : TEXT("DA_PlantL")) > .01f);
		// An explicit plant can extend an existing lock through a blend.
		// Do not plant an airborne foot before it actually comes down.
		const bool Hold = Plant && S.Planted && Lift < 4.0 &&
			(S.Held || !Toe || Lift <= PlantHeight);
		if (!Restart && GroundSpeed > 80.f && S.ReturnAge < .20f) S.ReturnAge = 1.f;
		// Give up a departing anchor before it pulls the rear knee
		// completely straight. The foot pays back the correction in flight.
		const bool PushOff = Restart && S.Planted && !Plant && GroundSpeed > 230.f &&
			(S.Anchor-World.TransformPosition(Origin)).Size2D()>27. && S.Residual.Size2D()>10.;
		if (PushOff || (S.Held && !Plant) || Swing || (Lift > ReleaseHeight && !Hold))
		{
			S.Planted = false;
			S.WasSwing = true;
		}
		if (!PushOff && !Swing && !S.Planted && Lift <= PlantHeight && S.ReturnAge >= .19f && !(S.Held && !Plant))
		{
			S.Anchor = Contact + World.TransformVector(Warp) + (S.WasSwing ? FVector::ZeroVector : S.Residual);
			S.WasSwing = false;
			S.Planted = true;
			S.BaseId = FootBase;
		}
		if (S.Planted && FootBase) S.LocalPin = FootFrame.InverseTransformPosition(S.Anchor);
		const FVector Gap = S.Anchor - Contact;
		const double Drift = Gap.Size2D();
		// A rapidly travelling foot crossing the floor during an inertial blend
		// is not a new support. Avoid pinning it for a single frame.
		const float Budget = Hold ? MaxCorrection * 2.f : MaxCorrection;
		if (Drift > Budget * 1.45 ||
			(!Hold && S.Planted && Drift > 10.0 && (Gap - S.Residual).Size2D() > 5.0 + 550.0 * Dt))
		{
			S.Planted = false;
			S.WasSwing = true;
		}
		const float Reach = 1.f - FMath::SmoothStep(1.f, 20.f, float(Lift));
		if (S.Planted)
		{
			J.Grip = Hold ? 1.f : 1.f - FMath::SmoothStep(PlantHeight, ReleaseHeight, float(Lift));
			const FVector Aim = FVector(Gap.X, Gap.Y, 0).GetClampedToMaxSize(Budget);
			const FVector Release = S.Residual * FMath::Exp(-Dt * 23.f);
			S.Residual = FMath::Lerp(Release, Aim, J.Grip);
			S.ReturnAge = 1.f;
			J.Error = Drift;
		}
		else
		{
			if ((PushOff || S.Held) && S.Residual.Size2D() > 5.0)
			{
				S.ReturnAge = 0.f;
				S.ReturnFrom = S.Residual;
			}
			S.ReturnAge += Dt*(Restart ? FMath::Clamp(1.5f+GroundSpeed/430.f,1.5f,2.9f) : 1.f);
			if (S.ReturnAge < .20f)
				S.Residual = S.ReturnFrom * (1.f - FMath::SmoothStep(0.f,.20f,S.ReturnAge));
			else
				S.Residual *= FMath::Exp(-Dt * 23.f);
		}
		S.Held = S.Planted && Plant && (Hold || Lift <= PlantHeight);
		// For a late braking phase, sit back over the pinned heel. Otherwise
		// it would trail beyond the leg's reach before the catch foot arrives.
		if (FirstStep==INDEX_NONE && S.Held && Drift > 12.0)
		{
			const FVector Pull = World.InverseTransformVector(S.Residual);
			Stance += Pull.GetSafeNormal2D() * FMath::Min(9., (Drift-12.)*.38) * Alpha;
		}
		FVector XY = S.Residual + World.TransformVector(Warp) * (1.f-J.Grip);
		if (Transfer>0.f && S.History && !SupportId && Dt>0 && Dt<.08f && Lift<10. && !S.Held)
		{
			// Do not instantly acquire a new pin across a foot swap.
			const FVector Motion = World.TransformPosition(Ankle)+XY-S.LastAnkle;
			const double MaxTravel=Dt*(FMath::Clamp(260.f+GroundSpeed,300.f,920.f)+FMath::Max(0.,Lift)*38.);
			if (Motion.Size2D()>MaxTravel)
			{
				const FVector Bias=Motion.GetSafeNormal2D()*(MaxTravel-Motion.Size2D());
				XY+=Bias;
				S.Residual+=Bias;
				S.Planted=false;
				S.WasSwing=true;
				J.Grip=0.f;
			}
		}
		const bool Departure = ShortStride>.05f && Transfer>0.f && Transfer<.75f && S.History &&
			!SupportId && Dt>.0001f && Dt<.08f && !G.Count && GroundSpeed>1.f;

		if (Departure)
		{
			const FVector Advance=World.TransformPosition(Ball)+XY-S.LastBall;
			const double Travel=Advance.Size2D();
			// Roll the shoe free before repaying the launch offset in air.
			const double LastGap = S.LastBall.Z-G.Point.Z-SoleDepth-BallHeight;
			const double Limit=Dt*FMath::Lerp(96.,300.+GroundSpeed+FMath::Clamp(Lift,0.,15.)*44.,
				FMath::SmoothStep(.45,3.5,LastGap));
			if (Travel>Limit)
			{
				const FVector Bias=Advance.GetSafeNormal2D()*(Limit-Travel);
				XY+=Bias;
				S.Residual+=Bias;
				S.Planted=false;
				S.WasSwing=true;
				J.Grip=0.f;
			}
			J.DepartureLift=FMath::SmoothStep(65.,240.,Travel/Dt)*2.75;
		}
		const FVector FloorSample = Contact + XY * Alpha;
		const double FloorZ = G.Point.Z - ((FloorSample.X - G.Point.X)*G.Normal.X +
			(FloorSample.Y - G.Point.Y)*G.Normal.Y) / FMath::Max(G.Normal.Z, 0.25);
		const double Dz = FMath::Clamp(FloorZ - World.GetLocation().Z + SoleDepth, -35.0, 35.0);
		J.OnStep = G.Count > 0 || FMath::Abs(Dz) > 4. || FMath::Abs(G.Ahead) > 2.f;
		double Surface = FMath::Max(Dz * Reach, Dz - Lift);
		// A positive riser needs early clearance. On descent, lower the foot only
		// once it has cleared the current ledge. Do not push a planted shoe.
		const float SwingAlpha = S.Planted ? 0.f : FMath::SmoothStep(0.35f, 6.f, float(Lift));
		const float Obstacle = G.Ahead > 0.f ? FMath::Max(0.f, float(Dz) + G.Ahead + ToeClearance - float(Lift)) : 0.f;
		// At running speed the sampled profile already clears both shoe ends.
		// Adding the next riser a second time creates a second arc just before impact.
		float Adjust = Obstacle * SwingAlpha * (G.Count ? 1.f-FMath::SmoothStep(240.f,470.f,GroundSpeed) : 1.f);
		if (G.Ahead < -2.f && Dz < -2.0 && !S.Planted)
			Adjust = FMath::Max(-7.f, G.Ahead * 0.3f) * SwingAlpha * Reach;
		if (Plan && G.TimeToLand>0.f && G.NextRise>2.f && !S.Planted && GroundSpeed<240.f)
		{
			const float Arc=FMath::Sin(UE_PI*G.TimeToLand/LookAheadSeconds);
			Adjust=FMath::Max(Adjust,Arc*SwingAlpha*FMath::Min(G.NextRise*.25f,ToeClearance));
		}
		Output.Curve.Set(I ? TEXT("DA_StrikeR") : TEXT("DA_StrikeL"),Plan ? G.StrikeDistance : 0.f);
		S.Clearance = S.Planted ? 0.f : FMath::Lerp(S.Clearance, Adjust, 1.f - FMath::Exp(-Dt * 29.f));
		Surface = FMath::Max(Dz - Lift, Surface + S.Clearance);
		if (J.DepartureLift>0.)
			Surface=FMath::Max(Surface,Dz+J.DepartureLift-Lift);
		if (S.ReturnAge < .20f)
		{
			// Keep the released shoe in swing until its horizontal correction
			// is paid back. Replanting it on the very next tick causes a snap.
			Surface += FMath::Sin(UE_PI*S.ReturnAge/.20f) * FMath::Min(3., S.ReturnFrom.Size2D()*.085);
		}
		if (G.Count)
		{
			// Query the current pose against the sampled profile, including the
			// horizontal IK correction. Anticipate an up-step on the swing only.
			const double Travel = (World.TransformPosition(Ankle) - G.Origin).Dot(G.Axis);
			const double Advance = FMath::Clamp(Travel * 0.065 / FMath::Max(0.001f, Dt), 0., 25.);
			const double Sweeping = S.Planted ? 0. : FMath::SmoothStep(1.5, 10.0, Advance);
			auto HeightAt = [&](const FVector& Bone, double Margin)
			{
				const double X = (World.TransformPosition(Bone) + XY*Alpha - G.Origin).Dot(G.Axis);
				double Floor = G.Lips[0].LowXHeight;
				for (int32 N = 0; N < G.Count; ++N)
				{
					const auto& Lip = G.Lips[N];
					const bool Rising = Lip.HighXHeight > Lip.LowXHeight;
					const double Border = Lip.X + (Rising ? -Margin : Margin);
					const double Pad = 1.0 + (Rising ? (29.0 + Advance) * FMath::Max(double(SwingAlpha),Sweeping) : 2.0);
					if (X < Border - Pad) break;
					const double T = FMath::SmoothStep(Border-Pad, Border+0.4, X);
					Floor = FMath::Lerp(Lip.LowXHeight, Lip.HighXHeight, T);
				}
				return Floor - World.GetLocation().Z + SoleDepth;
			};
			const double HeelFloor = HeightAt(Ankle, 4.0);
			const double BallFloor = HeightAt(Ball, 3.0);
			Surface = FMath::Max3(Surface, HeelFloor - HeelLift, BallFloor - ToeLift);
		}
		if (FirstStep != INDEX_NONE)
		{
			const bool First = FirstStep == I;
			const float T = FMath::Clamp((SettleAge-(First ? 0.f : .235f))/(First ? .225f : .205f),0.f,1.f);
			const float WeightToPose = FMath::SmoothStep(0.f,1.f,T);
			const FVector Raw = World.TransformPosition(Ball);
			const FVector Delta = S.StopBall-Raw;
			const float Arc = FMath::Sin(UE_PI*T);
			const double StepHeight = FMath::Clamp((S.StopBall-World.GetLocation()).Size2D()*.16,2.5,7.);
			const double FromZ = S.StopBall.Z - FloorZ - SoleDepth - BallHeight;
			XY = FVector(Delta.X,Delta.Y,0.)*(1.f-WeightToPose);
			if (First)
			{
				// If the swinging foot already passed its landing point, let it
				// finish the step instead of pulling it all the way back in flight.
				const FVector Axis = World.TransformVectorNoScale(FVector::CrossProduct(RightAxis,FVector::UpVector));
				XY += Axis * (FMath::Clamp(Delta.Dot(Axis),0.,12.)*WeightToPose);
			}
			// The loaded foot can arrive heel first. Keep the horizontal
			// anchor while its sole rolls down to the actual floor plane.
			const double Arrival = 1.-FMath::SmoothStep(0.,.067,double(SettleAge));
			Surface = Dz + FMath::Max(-Lift, (FromZ-ToeLift)*Arrival+Arc*StepHeight);
			S.ReturnAge = 1.f;
			S.Planted = T==0.f || T==1.f;
			if (T==1.f && SettleAge-Dt >= (First ? .225f : .44f))
				XY = FVector(S.LastBall.X-Raw.X,S.LastBall.Y-Raw.Y,0.);
			S.Residual = XY;
			S.Anchor = Contact+XY;
			S.Held = false;
			S.WasSwing = !S.Planted;
			J.Grip = S.Planted ? 1.f-FMath::SmoothStep(.4f,2.f,float(Surface-Dz+Lift)) : 0.f;
		}
		if (Downhill>.5f && S.History && !S.Planted && !SupportId && Dt>0 && Dt<.08f)
		{
			// After toe-off the rear shoe still clears the previous tread.
			// Descending the next riser belongs to the leading shoe only.
			const FVector Axis = World.TransformVectorNoScale(FVector::CrossProduct(RightAxis,FVector::UpVector));
			const FVector Point = World.TransformPosition(Ball);
			const double Behind = (World.TransformPosition(Origin)-Point-XY).Dot(Axis);
			const double Floor = S.LastBall.Z-Point.Z-Dt*55.;
			// Release the old tread before the shoe sweeps under the hip.
			const double Trail = FMath::SmoothStep(18.,35.,Behind);
			const double Low = 1.-FMath::SmoothStep(10.,26.,Lift);
			Surface += Trail*Low*FMath::Clamp(Floor-Surface,0.,9.);
		}
		Output.Curve.Set(I ? TEXT("DA_StepR") : TEXT("DA_StepL"), G.Ahead);
		Output.Curve.Set(I ? TEXT("DA_LeadR") : TEXT("DA_LeadL"), G.Distance);
		Output.Curve.Set(I ? TEXT("DA_LiftR") : TEXT("DA_LiftL"), S.Clearance);
		Output.Curve.Set(I ? TEXT("DA_BaseR") : TEXT("DA_BaseL"), FootBase ? 1.f : 0.f);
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
		float Correction=0.f;
		if (Seating && G.HasSeat)
		{
			const FVector Destination=World.InverseTransformPosition(G.Seat);
			const FVector Landing(Destination.X,Destination.Y,Destination.Z+AnkleHeight+SoleDepth);
			const FVector Free=Landing-Ankle;
			if (S.StepAge==0.f)
			{
				FVector From = S.LastAnkle;
				// Capture the start height relative to the moving tread, not
				// the overshoot from an unreachable ankle on the previous tick.
				const bool SameHeight = FMath::Abs(G.Point.Z-G.Seat.Z)<2.;
				if (SameHeight)
					From.Z=FMath::Min(From.Z,G.Point.Z+AnkleHeight+SoleDepth+1.);
				S.Departure=FootFrame.InverseTransformPosition(From);
				S.StepSpan=float((G.Seat-From).Size2D());
				S.Second=Ground[1-I].HasSeat && (MoveRightFirst ? I==0 : I==1);
				if (SameHeight && S.StepSpan<2.) S.StepAge=.22f;
			}
			S.StepAge+=Dt;
			const float Delay=S.Second && S.StepSpan>2.f ? .19f : 0.f;
			const FVector Start=World.InverseTransformPosition(FootFrame.TransformPosition(S.Departure));
			const bool Descending=Start.Z-Landing.Z>8.;
			const bool Ascending=Landing.Z-Start.Z>8.;
			const float T=FMath::Clamp((S.StepAge-Delay)/((Descending || Ascending) ? .34f : .22f),0.f,1.f);
			// Travel over the lip before lowering the heel. Reverse the two
			// intervals on ascent to lift the toe before it crosses the riser.
			const double Mix=FMath::SmoothStep(Ascending ? .35 : 0.,Descending ? .64 : 1.,double(T));
			const double Vertical=FMath::SmoothStep(Descending ? .55 : 0.,Ascending ? .45 : 1.,double(T));
			const double Arc=FMath::Sin(UE_PI*T)*FMath::Min(5.f,S.StepSpan*.35f);
			FVector Requested=FMath::Lerp(Start,Landing,Mix);
			Requested.Z=FMath::Lerp(Start.Z,Landing.Z,Vertical)+Arc;
			J.Target=FMath::Lerp(J.Target,Requested,double(Alpha));
			// Roll towards a flat sole without changing the length of the foot.
			const FVector Delta=Ball-Ankle;
			const double Drop=FMath::Min(Delta.Size(),double(AnkleHeight-BallHeight));
			const FVector Level=Delta.GetSafeNormal2D()*FMath::Sqrt(FMath::Max(0.,Delta.SizeSquared()-Drop*Drop))-FVector(0,0,Drop);
			const FQuat Roll=FQuat::Slerp(FQuat::Identity,FQuat::FindBetweenVectors(Delta,Level),Alpha*Mix);
			J.C.SetRotation((Roll*J.C.GetRotation()).GetNormalized());
			J.RollOffset=Roll.RotateVector(Delta)-Delta;
			// Both endpoints must clear the destination until the sole finishes rolling.
			const double SoleDrop=FMath::Max(0.,(Ankle.Z-Ball.Z-J.RollOffset.Z)-(AnkleHeight-BallHeight));
			J.Target.Z=FMath::Max(J.Target.Z,FMath::Lerp(Start.Z,Landing.Z,Vertical)+SoleDrop);
			S.Residual=World.TransformVector(FVector(Free.X,Free.Y,0.))*Mix;
			S.Held=false;
			S.WasSwing=T<1.f;
			S.Planted=T>=1.f;
			S.Anchor=Contact+S.Residual;
			S.BaseId=FootBase;
			if (FootBase) S.LocalPin=FootFrame.InverseTransformPosition(S.Anchor);
			J.Grip=S.Planted ? 1.f : 0.f;
			Correction=float(Free.Size2D());
		}
		else
		{
			S.StepAge=S.StepSpan=0.f;
		}
		Output.Curve.Set(I ? TEXT("DA_CorrectR") : TEXT("DA_CorrectL"),Correction);
		// Offset the pelvis just enough for the lower target to remain reachable without stretching.
		J.Upper = FVector::Dist(J.A.GetLocation(), J.B.GetLocation());
		J.Lower = FVector::Dist(J.B.GetLocation(), Ankle);
		const double Length = J.Upper + J.Lower;
		const FVector ToHip = J.A.GetLocation() + Shift + PlantBias - J.Target;
		const double LimitZ = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Length-(Seating ? 1.8 : .65)) - ToHip.SizeSquared2D()));
		const float Load = Seating && G.HasSeat ? 1.f : FMath::SmoothStep(0.12f,0.8f,Reach);
		Desired = FMath::Min(Desired, float(LimitZ - ToHip.Z)*Load);
		if (Seating && G.HasSeat)
		{
			const FVector RestHip=J.A.GetLocation()+Shift+PlantBias-World.InverseTransformPosition(G.Seat);
			const double Z=FMath::Sqrt(FMath::Max(0.,FMath::Square(Length-1.8)-RestHip.SizeSquared2D()));
			Desired=FMath::Min(Desired,float(Z+AnkleHeight+SoleDepth-RestHip.Z));
		}
	}
	Desired = FMath::Clamp(Desired, -StanceLimit, 0.f);
	// Critically damp the pelvis correction. A newly lifted foot must not
	// cause the other leg to snap to full extension in one update.
	const float Omega = Seating ? 36.f : 23.f;
	const float Decay = FMath::Exp(-Dt*Omega);
	const float Temp = (PelvisRate + Omega*(Height-Desired))*Dt;
	Height = Desired + (Height-Desired+Temp)*Decay;
	PelvisRate = (PelvisRate-Omega*Temp)*Decay;
	// Reject the high-frequency part of capsule stair travel. The displacement
	// is measured in world space, so a constant platform velocity passes through.
	const float BiasLimit = MaxPelvisOffset * 0.9f;
	const bool Climbing = GroundSpeed > 20.f && (Jobs[0].OnStep || Jobs[1].OnStep);
	if (Dt > UE_SMALL_NUMBER)
	{
		const float RiseSpeed = Climbing ? RiseDelta / Dt : 0.f;
		SmoothedRise = FMath::Lerp(SmoothedRise, RiseSpeed, 1.f - FMath::Exp(-Dt*12.f));
		const float Impulse = Climbing ? Dt*SmoothedRise - RiseDelta : 0.f;
		StepOffset = FMath::Clamp(StepOffset*FMath::Exp(-Dt*14.f) + Impulse,-BiasLimit,BiasLimit);
	}
	PlantBias = FMath::Lerp(PlantBias,Stance.GetClampedToMaxSize(9.),1.f-FMath::Exp(-Dt*(Stance.IsNearlyZero() ? 14.f : 32.f)));
	const FVector Offset = Shift + PlantBias + FVector(0,0,FMath::Clamp(Height + Alpha*StepOffset - Shift.Size2D()*.34 - 6.5*Downhill,
		-double(StanceLimit),double(BiasLimit)));
	const auto Parent = Bones.GetParentBoneIndex(PelvisIdx);
	const FTransform ParentTM = Parent.IsValid() ? CS.GetComponentSpaceTransform(Parent) : FTransform::Identity;
	if (Plan)
	{
		const float Grade=Seating && Ground[0].HasSeat && Ground[1].HasSeat ?
			float(Ground[0].Seat.Z-Ground[1].Seat.Z) : 0.f;
		Lean=FMath::Lerp(Lean,FMath::Clamp(Grade*.13f,-3.f,3.f),1.f-FMath::Exp(-Dt*12.f));
		const FVector Forward=FVector::CrossProduct(RightAxis,FVector::UpVector);
		Send(TEXT("DA_GroundOffset"),FTransform(FQuat(Forward,FMath::DegreesToRadians(Lean)),Offset));
	}
	else Output.Pose[PelvisIdx].AddToTranslation(ParentTM.InverseTransformVector(Offset));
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
		auto& H = Legs[I];
		const FVector Hip = J.A.GetLocation();
		const FVector Axis = (J.C.GetLocation() - Hip).GetSafeNormal();
		const FVector OriginalPole = FVector::VectorPlaneProject(J.B.GetLocation() - Hip, Axis);
		FVector BendDir = OriginalPole.GetSafeNormal();
		if (H.Valid)
		{
			const FVector Prev = FVector::VectorPlaneProject(H.Pole, Axis).GetSafeNormal();
			const double Mix = 1.0 - FMath::Exp(-Dt*FMath::Lerp(6.0, 112.0, FMath::SmoothStep(1.0, 11.0, OriginalPole.Size())));
			if (!Prev.IsNearlyZero()) BendDir = FMath::Lerp(Prev, BendDir, Mix).GetSafeNormal();
		}
		if (BendDir.IsNearlyZero()) BendDir = FVector::VectorPlaneProject(FVector::RightVector, Axis).GetSafeNormal();
		const FVector Pole = Hip + BendDir*100.;
		const float TToStrike = I ? LandingTimes.Y : LandingTimes.X;
		const float Interval = FMath::Abs(LandingTimes.X-LandingTimes.Y);
		const float Until = Interval>.1f ? TToStrike/Interval : 0.f;
		const float Free = ShortStride*FMath::Max(0.f,Stair)*FMath::SmoothStep(.18f,.50f,Until)*
			(1.f-FMath::SmoothStep(1.04f,1.45f,Until));
		const double SumSq = J.Upper*J.Upper + J.Lower*J.Lower;
		const double Product = FMath::Max(2.*J.Upper*J.Lower, 0.001);
		auto Flexion = [&](FVector End) {
			return float(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(((End-Hip).SizeSquared()-SumSq)/Product,-1.,1.))));
		};
		bool LimitedLift = false;
		if (Downhill>0.f && !Support[I].Planted)
		{
			// At a fast descent the capsule can drop past the returning ankle.
			// Reserve a minimum hip/ankle span before choosing the bend plane.
			const double Minimum = SumSq + Product * FMath::Cos(FMath::DegreesToRadians(134.));
			const double Z2 = Minimum - (J.Target-Hip).SizeSquared2D();
			if (Z2>0.)
			{
				const double Limit = Hip.Z-FMath::Sqrt(Z2);
				J.Target.Z -= Downhill * FMath::Max(0.,J.Target.Z-Limit);
				LimitedLift = true;
			}
		}
		if (J.Target.Z < Hip.Z && SoftKneeDegrees > 0.f)
		{
			// Preserve horizontal pinning and avoid the two-bone singularity.
			const float Wanted = Flexion(J.Target);
			const float Catch = Braking && !J.OnStep ? 7.5f * FMath::SmoothStep(220.f,475.f,GroundSpeed) : 0.f;
			const float Spring = ShortStride*FMath::Max(0.f,Stair)*
				FMath::SmoothStep(1.02f,1.36f,Until)*(1.f-FMath::SmoothStep(1.5f,1.88f,Until));
			const float Slack = FMath::Clamp(SoftKneeDegrees + Catch, 0.f, 20.f)+Downhill*28.f+Spring*8.f;
			float Flex = Wanted >= 2*Slack ? Wanted : Slack + Wanted*Wanted/(4.f*Slack);
			if (H.Valid && Dt > 0.f && Dt < 0.08f)
			{
				// Allow the authored push-off to straighten the leg before the capsule
				// leaves the ground. A stationary jump must not inherit walk damping.
				const float Fast = FMath::SmoothStep(170.f,550.f,GroundSpeed);
				// A short uphill stride can turn over faster than horizontal speed
				// suggests. The difference of the next two strike times is one
				// half-cycle. Allow the knee to open in time for the landing,
				// without accelerating the fold or relaxing the soft knee limit.
				const float StepSeconds = FMath::Abs(LandingTimes.X-LandingTimes.Y);
				const float Cadence = Plan && Stair>.5f && LandingTimes.Z>0.f && StepSeconds>.12f ?
					FMath::SmoothStep(2.95f,5.3f,1.f/StepSeconds)*Stair : 0.f;
				const float Release = FMath::Max(Fast,Cadence);
				const float MaxOpen = J.OnStep ? FMath::Lerp(430.f, 940.f, Release) : (Braking ? 810.f : 1080.f);
				const float RateLimit = J.OnStep ? FMath::Lerp(14500.f,31000.f,Release) : (Braking ? 23800.f : 33500.f);
				const float Speed = FMath::Max(-MaxOpen, H.BendRate - RateLimit*Dt);
				const float Carry = J.OnStep && !Support[I].Planted ? 230.f : 0.f;
				Flex = FMath::Max(Flex, H.Bend + FMath::Min(Carry, Speed)*Dt);
				if (!Support[I].Planted && (J.OnStep || GroundSpeed > 10.f))
				{
					const float MaxFold = J.OnStep ? FMath::Lerp(490.f,1120.f,FMath::Max(Fast,.47f*Free)) : (Braking ? 790.f : 1240.f);
					const float FoldRate = FMath::Clamp(H.BendRate + (J.OnStep ? 17000.f : Braking ? 24000.f : 35000.f)*Dt, 285.f, MaxFold);
					const float UpperBound = H.Bend + FoldRate*Dt;
					if (Flex > UpperBound) { Flex = UpperBound; LimitedLift = true; }
				}
			}
			const double VerticalSq = SumSq + Product * FMath::Cos(FMath::DegreesToRadians(double(Flex))) -
				(J.Target-Hip).SizeSquared2D();
			if (VerticalSq > 0.)
			{
				double Rise = Hip.Z - FMath::Sqrt(VerticalSq) - J.Target.Z;
				// If swing travel was softened, retain the minimum safe height. At
				// an edge the endpoint pass below checks each side of the riser.
				if (LimitedLift && !Ground[I].Count)
				{
					const double Floor = Ground[I].Point.Z - World.GetLocation().Z + SoleDepth;
					Rise = FMath::Max(Rise, Floor + J.DepartureLift + FMath::Max(double(AnkleHeight), BallHeight-J.FootToBall.Z) - J.Target.Z);
				}
				if (!LimitedLift) Rise = FMath::Max(0.,Rise);
				J.Target.Z += Rise*Alpha;
				J.Grip *= 1.f - FMath::SmoothStep(0.5f, 4.f, float(Rise));
			}
		}
		// Predict only the reachable endpoint for the planner's history. On
		// the rig path the joint rotations are solved once, in the Forward event.
		auto Place = [&](const FVector& Target)
		{
			if (Plan) J.C.SetLocation(Hip+(Target-Hip).GetClampedToMaxSize(J.Upper+J.Lower));
			else AnimationCore::SolveTwoBoneIK(J.A, J.B, J.C, Pole, Target, false, 1.0, 1.0);
		};
		Place(J.Target);
		// A descending swing can run out of reach. The first solve may pull
		// the heel back over the lip. Recheck the actual endpoints once.
		const auto& G = Ground[I];
		if (G.Count && (LimitedLift || (J.C.GetLocation()-J.Target).SizeSquared2D() > 0.01))
		{
			auto Deficit = [&](const FVector& Bone, double CentreHeight)
			{
				const FVector Point = World.TransformPosition(Bone);
				const double X = (Point - G.Origin).Dot(G.Axis);
				double Floor = G.Lips[0].LowXHeight;
				for (int32 N = 0; N < G.Count; ++N)
				{
					const auto& Lip = G.Lips[N];
					// Keep a small sole margin across the binary-search uncertainty.
					if (X < Lip.X + (Lip.LowXHeight > Lip.HighXHeight ? 2.0 : -2.0)) break;
					Floor = Lip.HighXHeight;
				}
				// The knee slew limiter can undercut an authored swing.
				// Keep the travelling shoe above the intermediate tread only.
				const double Buffer = !Support[I].Planted ? FMath::Min(ToeClearance,3.f)*Free : 0.;
				return Floor + CentreHeight + SoleDepth + Buffer - Point.Z;
			};
			const FVector Heel = J.C.GetLocation();
			const double Raise = FMath::Max(Deficit(Heel, AnkleHeight), Deficit(Heel + J.FootToBall + J.RollOffset, BallHeight));
			if (Raise > 0.05)
			{
				const FVector Corrected = Heel + FVector(0,0,Raise * Alpha);
				Place(Corrected);
			}
		}
		Support[I].LastAnkle=World.TransformPosition(J.C.GetLocation());
		Support[I].LastBall=World.TransformPosition(J.C.GetLocation()+J.FootToBall+J.RollOffset);
		Support[I].History=true;
		const float Actual = Flexion(J.C.GetLocation());
		H.BendRate = H.Valid && Dt > 0.0001f ? FMath::Clamp((Actual-H.Bend)/Dt, -1200.f,1200.f) : 0.f;
		H.Bend = Actual;
		H.Pole = BendDir;
		H.Valid = true;
		if (Plan)
		{
			Send(I ? TEXT("DA_TargetR") : TEXT("DA_TargetL"),J.C);
			Send(I ? TEXT("DA_PoleR") : TEXT("DA_PoleL"),FTransform(Pole));
		}
		else
		{
			Output.Pose[J.Hip] = J.A.GetRelativeTransform(HipParent);
			Output.Pose[J.Knee] = J.B.GetRelativeTransform(J.A);
			Output.Pose[J.Foot] = J.C.GetRelativeTransform(J.B);
		}
		const FVector Solved = J.Contact + World.TransformVector(J.C.GetLocation() - OldFoot + J.RollOffset);
		Output.Curve.Set(I ? TEXT("DA_LockR") : TEXT("DA_LockL"), J.Grip);
		Output.Curve.Set(I ? TEXT("DA_ToeR") : TEXT("DA_ToeL"), Support[I].Toe ? 1.f : 0.f);
		Output.Curve.Set(I ? TEXT("DA_BeforeR") : TEXT("DA_BeforeL"), float(J.Error));
		Output.Curve.Set(I ? TEXT("DA_AfterR") : TEXT("DA_AfterL"),
			Support[I].Planted ? float((Solved - Support[I].Anchor).Size2D()) : 0.f);
	}
	Output.Curve.Set(TEXT("DA_Pelvis"), float(Offset.Z));
}
