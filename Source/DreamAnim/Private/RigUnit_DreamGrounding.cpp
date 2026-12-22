// Copyright DreamMoon. All Rights Reserved.
#include "RigUnit_DreamGrounding.h"
#include "Animation/AttributeTypes.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Rigs/RigHierarchy.h"
#include "TwoBoneIK.h"

namespace DreamGrounding
{
	static const FTransform* Read(const FControlRigExecuteContext& Context, FName Name)
	{
		auto* Data = Context.UnitContext.AnimAttributeContainer;
		if (!Data) return nullptr;
		const UE::Anim::FAttributeId Key(Name,FCompactPoseBoneIndex(0));
		const auto* Attribute = Data->Find<FTransformAnimationAttribute>(Key);
		return Attribute ? &Attribute->Value : nullptr;
	}
}

FRigUnit_DreamGroundPelvis_Execute()
{
	auto* Rig = ExecuteContext.Hierarchy;
	const auto* Shift = DreamGrounding::Read(ExecuteContext,TEXT("DA_GroundOffset"));
	if (!Shift || !Rig || !Rig->Contains(Pelvis)) return;
	auto Hip = Rig->GetGlobalTransform(Pelvis);
	Hip.AddToTranslation(Shift->GetLocation());
	Rig->SetGlobalTransform(Pelvis,Hip);
	// Offset the spine in component space, then restore most of the chest
	// orientation so the head remains steady over the loaded foot.
	if (!Shift->GetRotation().IsIdentity() && Rig->Contains(Spine) && Rig->Contains(Chest))
	{
		const FQuat Lean = FQuat::Slerp(FQuat::Identity,Shift->GetRotation(),FMath::Clamp(Balance,0.f,1.f));
		auto Lower = Rig->GetGlobalTransform(Spine);
		Lower.SetRotation((Lean*Lower.GetRotation()).GetNormalized());
		Rig->SetGlobalTransform(Spine,Lower);
		auto Upper = Rig->GetGlobalTransform(Chest);
		Upper.SetRotation((FQuat::Slerp(FQuat::Identity,Lean.Inverse(),.8)*Upper.GetRotation()).GetNormalized());
		Rig->SetGlobalTransform(Chest,Upper);
	}
}

FRigUnit_DreamGroundLeg_Execute()
{
	auto* Rig = ExecuteContext.Hierarchy;
	const auto* Target = DreamGrounding::Read(ExecuteContext,Right ? TEXT("DA_TargetR") : TEXT("DA_TargetL"));
	const auto* Pole = DreamGrounding::Read(ExecuteContext,Right ? TEXT("DA_PoleR") : TEXT("DA_PoleL"));
	if (!Target || !Pole || !Rig || !Rig->Contains(Thigh) || !Rig->Contains(Calf) || !Rig->Contains(Foot)) return;
	auto A = Rig->GetGlobalTransform(Thigh);
	auto B = Rig->GetGlobalTransform(Calf);
	auto C = Rig->GetGlobalTransform(Foot);
	C.SetRotation(Target->GetRotation());
	AnimationCore::SolveTwoBoneIK(A,B,C,Pole->GetLocation(),Target->GetLocation(),false,1.,1.);
	Rig->SetGlobalTransform(Thigh,A);
	Rig->SetGlobalTransform(Calf,B);
	Rig->SetGlobalTransform(Foot,C);
	if (Right)
	{
		const FRigElementKey Marker(TEXT("DA_RigSolved"),ERigElementType::Curve);
		if (Rig->Contains(Marker)) Rig->SetCurveValue(Marker,1.f);
	}
}
