// Kerfline - the demo's characters: Manny, the Hollows' body (the reptile, or Manny) and Wraith (the player).
#include "KfManny.h"
#include "KfBody.h"
#include "Animation/AnimSequence.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/SkinnedAssetCommon.h"
#include "KfMeshes.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

DEFINE_LOG_CATEGORY_STATIC(LogKfManny, Log, All);

using namespace Kf;

// =================================================================== the open character
namespace KfOpenMan
{
	static KfAnim::FData GData;
	static bool GLoaded = false;
	static const TCHAR* GMesh = TEXT("/Game/Kerfline/Characters/OpenMan/SK_OpenMan");

	bool IsAvailable() { return FPackageName::DoesPackageExist(GMesh); }
	bool IsForced() { return FParse::Param(FCommandLine::Get(), TEXT("KfOpenBody")); }

	const FData& Get()
	{
		check(IsInGameThread());
		if (!GLoaded)
		{
			GLoaded = true;
			if (!IsAvailable()) { GData.Error = TEXT("not in the project"); return GData; }
			KfAnim::FDef Def;
			Def.Name = TEXT("Open character");
			Def.Mesh = TEXT("/Game/Kerfline/Characters/OpenMan/SK_OpenMan.SK_OpenMan");
			Def.SliceLOD = 0;                     // its only LOD
			static TArray<FString> Paths;
			Paths.Reset();
			for (const TCHAR* N : { TEXT("Idle"), TEXT("Walk"), TEXT("Run"), TEXT("RunBack"), TEXT("StrafeL"), TEXT("StrafeR"),
				TEXT("GunIdle"), TEXT("GunRun"), TEXT("GunRunBack"), TEXT("GunStrafeL"), TEXT("GunStrafeR"),
				TEXT("Attack"), TEXT("Attack2"), TEXT("Attack3"), TEXT("ReactFront"), TEXT("ReactBack"), TEXT("ReactLeft"), TEXT("ReactRight") })
				Paths.Add(FString::Printf(TEXT("/Game/Kerfline/Characters/OpenMan/A_OpenMan_%s.A_OpenMan_%s"), N, N));
			for (const FString& P : Paths) Def.Clips.Add(*P);
			check(Def.Clips.Num() == ClipCount);
			Def.Locomotion = { Walk, Run, RunBack, StrafeL, StrafeR, GunRun, GunRunBack, GunStrafeL, GunStrafeR };
			KfAnim::Load(Def, GData);
			if (!GData.bValid) UE_LOG(LogKfManny, Error, TEXT("Open character unavailable: %s"), *GData.Error);
		}
		return GData;
	}
}

// =================================================================== Manny (the Hollows)
namespace KfManny
{
	static KfAnim::FData GData;
	static bool GLoaded = false;

	const FData& Get()
	{
		check(IsInGameThread());
		if (!GLoaded)
		{
			GLoaded = true;
			KfAnim::FDef Def;
			Def.Name = TEXT("Manny");
			Def.Mesh = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
			Def.SliceLOD = SliceLOD;
			Def.Clips = {
				TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle"),
				TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd"),
				TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01.MM_Attack_01"),
				TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Fwd.MF_Unarmed_Jog_Fwd"),
				TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Bwd.MF_Unarmed_Jog_Bwd"),
				TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Left.MF_Unarmed_Jog_Left"),
				TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Right.MF_Unarmed_Jog_Right"),
				TEXT("/Game/Characters/Mannequins/Anims/Pistol/MF_Pistol_Idle_ADS.MF_Pistol_Idle_ADS"),
				TEXT("/Game/Characters/Mannequins/Anims/Pistol/Jog/MF_Pistol_Jog_Fwd.MF_Pistol_Jog_Fwd"),
				TEXT("/Game/Characters/Mannequins/Anims/Pistol/Jog/MF_Pistol_Jog_Bwd.MF_Pistol_Jog_Bwd"),
				TEXT("/Game/Characters/Mannequins/Anims/Pistol/Jog/MF_Pistol_Jog_Left.MF_Pistol_Jog_Left"),
				TEXT("/Game/Characters/Mannequins/Anims/Pistol/Jog/MF_Pistol_Jog_Right.MF_Pistol_Jog_Right"),
			};
			check(Def.Clips.Num() == ClipCount);
			Def.Locomotion = { Walk, JogF, JogB, JogL, JogR, PistolJogF, PistolJogB, PistolJogL, PistolJogR };
			KfAnim::Load(Def, GData);
			if (!GData.bValid) UE_LOG(LogKfManny, Error, TEXT("Manny unavailable: %s"), *GData.Error);
		}
		return GData;
	}

	TSharedPtr<FSlMesh, ESPMode::ThreadSafe> BuildSliceable(const TArray<uint16>& MaterialOfSlot)
	{
		return KfAnim::BuildSliceable(Get(), MaterialOfSlot);
	}
}

// =================================================================== pose helpers
namespace KfPose
{
	TArray<float> UpperBodyMask(const KfAnim::FData& D)
	{
		TArray<float> M;
		M.Init(0.f, D.Skel.Num());
		const int32 Spine = D.Skel.Find(TEXT("spine_01"));
		for (int32 b = 0; b < D.Skel.Num(); ++b)
			for (int32 c = b; c >= 0; c = D.Skel.Parents[c])
				if (c == Spine) { M[b] = 1.f; break; }
		return M;
	}

	void BlendMasked(TArray<FTransform>& A, const TArray<FTransform>& B, float W, const TArray<float>& Mask, float Lower)
	{
		if (W <= 0.f || A.Num() != B.Num()) return;
		for (int32 i = 0; i < A.Num(); ++i)
		{
			const float Wi = W * (Mask.IsValidIndex(i) && Mask[i] > 0.f ? Mask[i] : Lower);
			if (Wi <= 0.f) continue;
			FQuat Qa = A[i].GetRotation(), Qb = B[i].GetRotation();
			if ((Qa | Qb) < 0) Qb = -Qb;
			A[i] = FTransform((Qa * (1.f - Wi) + Qb * Wi).GetNormalized(), FMath::Lerp(A[i].GetTranslation(), B[i].GetTranslation(), (double)Wi));
		}
	}

	// Component-space position of one bone in a local pose.
	static FVector BonePos(const KfAnim::FData& D, const TArray<FTransform>& Local, int32 Bone)
	{
		FTransform G = FTransform::Identity;
		for (int32 c = Bone; c >= 0; c = D.Skel.Parents[c]) G = G * Local[c];
		return G.GetLocation();
	}
}

// =================================================================== the melee minion (a clip source)
namespace KfMinion
{
	static KfAnim::FData GData;
	static bool GLoaded = false;
	static const TCHAR* GMesh = TEXT("/Game/ParagonMinions/Characters/Minions/Down_Minions/Meshes/Minion_Lane_Melee_Dawn");
	const TCHAR* const GClipNames[ClipCount] = {
		TEXT("NonCombat_Idle"),
		TEXT("Attack_A"), TEXT("Attack_B"), TEXT("Attack_C"), TEXT("Attack_D"),
		TEXT("Attack_A_SetA"), TEXT("Attack_B_SetA"), TEXT("Attack_C_SetA"), TEXT("Attack_D_SetA"), TEXT("Attack_E_SetA"),
		TEXT("Attack_A_SetB"), TEXT("Attack_B_SetB"), TEXT("Attack_C_SetB"), TEXT("Attack_D_SetB"), TEXT("Attack_E_SetB"),
		TEXT("HitReact_Front"), TEXT("HitReact_Back"), TEXT("HitReact_Left"), TEXT("HitReact_Right"),
		TEXT("Death_A"), TEXT("Death_B"), TEXT("Death_C"), TEXT("Death_D"), TEXT("Death_E"),
	};

	// -KfNoMinions plays as if the pack were missing (the Hollows fall back to Manny's actions)
	bool IsAvailable() { return !FParse::Param(FCommandLine::Get(), TEXT("KfNoMinions")) && FPackageName::DoesPackageExist(GMesh); }

	const FData& Get()
	{
		check(IsInGameThread());
		if (!GLoaded)
		{
			GLoaded = true;
			if (!IsAvailable()) { GData.Error = TEXT("the Paragon: Minions pack is not in the project"); return GData; }
			static TArray<FString> Paths;
			Paths.Reset();
			for (const TCHAR* N : GClipNames)
				Paths.Add(FString::Printf(TEXT("/Game/ParagonMinions/Characters/Minions/Down_Minions/Animations/Melee/%s.%s"), N, N));
			KfAnim::FDef Def;
			Def.Name = TEXT("Melee minion");
			static const FString Mesh = FString::Printf(TEXT("%s.%s"), GMesh, *FPaths::GetCleanFilename(GMesh));
			Def.Mesh = *Mesh;
			for (const FString& P : Paths) Def.Clips.Add(*P);
			KfAnim::Load(Def, GData);
			if (!GData.bValid) UE_LOG(LogKfManny, Error, TEXT("Melee minion unavailable: %s"), *GData.Error);
		}
		return GData;
	}
}

// =================================================================== the Hollows' body
namespace KfMonster
{
	static KfAnim::FData GReptile;
	static bool GLoaded = false, GIsReptile = false, GIsOpen = false;
	static TArray<int32> GAttackMap;                  // reptile bone -> Manny bone, for the borrowed punch
	static TArray<uint16> GSlots;

	static void Load()
	{
		check(IsInGameThread());
		if (GLoaded) return;
		GLoaded = true;
		const TCHAR* Pkg = TEXT("/Game/Reptilian_monster/Base_mesh/SK_Reptilian_monster");
		const bool bManny = FParse::Param(FCommandLine::Get(), TEXT("KfManny"));
		if (!bManny && !KfOpenMan::IsForced() && FPackageName::DoesPackageExist(Pkg))
		{
			KfAnim::FDef Def;
			Def.Name = TEXT("Reptilian monster");
			Def.Mesh = TEXT("/Game/Reptilian_monster/Base_mesh/SK_Reptilian_monster.SK_Reptilian_monster");
			Def.SliceLOD = 0;                     // its only LOD
			Def.Clips = {
				TEXT("/Game/Reptilian_monster/Animations/ThirdPersonIdle_Anim.ThirdPersonIdle_Anim"),
				TEXT("/Game/Reptilian_monster/Animations/ThirdPersonWalk_Anim.ThirdPersonWalk_Anim"),
				TEXT("/Game/Reptilian_monster/Animations/ThirdPersonRun_Anim.ThirdPersonRun_Anim"),
			};
			Def.Locomotion = { Walk, Run };
			KfAnim::Load(Def, GReptile);
			if (GReptile.bValid)
			{
				GIsReptile = true;
				const KfAnim::FData& M = KfManny::Get();
				for (int32 b = 0; b < GReptile.Skel.Num(); ++b) GAttackMap.Add(M.bValid ? M.Skel.Find(GReptile.Skel.Names[b]) : -1);
				const TArray<FSkeletalMaterial>& Mats = GReptile.Mesh->GetMaterials();
				for (const FSkeletalMaterial& Sm : Mats)
				{
					const FString N = Sm.MaterialSlotName.ToString().ToLower();
					GSlots.Add(N.Contains(TEXT("eye")) ? KfMat::ReptileEyes : N.Contains(TEXT("head")) ? KfMat::ReptileHead
						: N.Contains(TEXT("arm")) ? KfMat::ReptileArms : N.Contains(TEXT("leg")) ? KfMat::ReptileLegs : KfMat::ReptileBody);
				}
			}
			else UE_LOG(LogKfManny, Error, TEXT("Reptilian monster unavailable (%s): the Hollows use Manny"), *GReptile.Error);
		}
		// the open character (always in the repository) before Manny (an engine template, not shipped)
		if (!GIsReptile && !bManny && KfOpenMan::IsAvailable() && KfOpenMan::Get().bValid) GIsOpen = true;
		if (GIsOpen) GSlots = { (uint16)KfMat::OpenHollow };
		else if (!GIsReptile) GSlots = { (uint16)KfMat::HollowA, (uint16)KfMat::HollowB };
		UE_LOG(LogKfManny, Display, TEXT("Hollows: %s"), BodyName());
	}

	const FData& Get() { Load(); return GIsReptile ? GReptile : GIsOpen ? KfOpenMan::Get() : KfManny::Get(); }
	bool IsReptile() { Load(); return GIsReptile; }
	bool IsOpenMan() { Load(); return GIsOpen; }
	const TCHAR* BodyName() { return GIsReptile ? TEXT("Reptilian monster") : GIsOpen ? TEXT("open character") : TEXT("Manny"); }

	static int32 OpenClip(int32 Clip)
	{
		switch (Clip)
		{
		case Walk: return KfOpenMan::Walk;
		case Run: return KfOpenMan::Run;
		case Attack: return KfOpenMan::Attack;
		default: return KfOpenMan::Idle;
		}
	}

	static int32 MannyClip(int32 Clip)
	{
		switch (Clip)
		{
		case Walk: return KfManny::Walk;
		case Run: return KfManny::JogF;
		case Attack: return KfManny::Attack;
		default: return KfManny::Idle;
		}
	}

	float Length(int32 Clip)
	{
		Load();
		if (GIsOpen) { const KfAnim::FData& O = KfOpenMan::Get(); const int32 C = OpenClip(Clip); return O.Length.IsValidIndex(C) ? O.Length[C] : 1.f; }
		if (GIsReptile && Clip != Attack) return GReptile.Length.IsValidIndex(Clip) ? GReptile.Length[Clip] : 1.f;
		const KfAnim::FData& M = KfManny::Get();
		const int32 C = MannyClip(Clip);
		return M.Length.IsValidIndex(C) ? M.Length[C] : 1.f;
	}

	float GroundSpeed(int32 Clip)
	{
		Load();
		const KfAnim::FData& D = GIsReptile ? GReptile : GIsOpen ? KfOpenMan::Get() : KfManny::Get();
		const int32 C = GIsReptile ? Clip : GIsOpen ? OpenClip(Clip) : MannyClip(Clip);
		return D.GroundSpeed.IsValidIndex(C) ? D.GroundSpeed[C] : 0.f;
	}

	void Sample(int32 Clip, double Time, TArray<FTransform>& Out)
	{
		Load();
		if (GIsOpen) { KfAnim::Sample(KfOpenMan::Get(), OpenClip(Clip), Time, Out); return; }
		if (!GIsReptile) { KfManny::Sample(MannyClip(Clip), Time, Out); return; }
		if (Clip != Attack) { KfAnim::Sample(GReptile, Clip, Time, Out); return; }
		// Manny's punch on the reptile: his local bone rotations, the reptile's own bone lengths
		static TArray<FTransform> Src;
		KfManny::Sample(KfManny::Attack, Time, Src);
		Out = GReptile.RefLocal;
		for (int32 b = 0; b < Out.Num() && b < GAttackMap.Num(); ++b)
			if (Src.IsValidIndex(GAttackMap[b]) && b > 0) Out[b].SetRotation(Src[GAttackMap[b]].GetRotation());
	}

	const TArray<uint16>& SlotMaterials() { Load(); return GSlots; }

	TSharedPtr<FSlMesh, ESPMode::ThreadSafe> BuildSliceable()
	{
		TArray<uint16> M = SlotMaterials();
		return KfAnim::BuildSliceable(Get(), M);
	}

	double MeshYaw()
	{
		// FacingYaw is measured heel to toe; snap it to a quarter turn (the meshes are authored on an axis)
		return -FMath::RoundToDouble(Get().FacingYaw / 90.0) * 90.0;
	}
	// ---- borrowed actions
	struct FActions
	{
		const KfAnim::FData* Src = nullptr;
		KfAnim::FRetarget R;
		FString Name = TEXT("none");
		TArray<int32> Attacks, Deaths, Fall;
		TArray<float> Hit;
		int32 React[4] = { -1, -1, -1, -1 };
		double IdleError = -1;
	};
	static FActions GAct;
	static bool GActBuilt = false;
	static KfAnim::FData GMannyActs;                   // Manny's attacks, flinches and deaths (the fallback)
	static TArray<float> GUpper;

	static void BuildActions()
	{
		if (GActBuilt) return;
		GActBuilt = true;
		Load();
		const KfAnim::FData& Dst = Get();
		if (!Dst.bValid) return;
		GUpper = KfPose::UpperBodyMask(Dst);
		int32 SrcIdle = 0;
		if (KfMinion::IsAvailable() && KfMinion::Get().bValid)
		{
			GAct.Src = &KfMinion::Get();
			GAct.Name = TEXT("Paragon melee minion");
			SrcIdle = KfMinion::Idle;
			for (int32 i = 0; i < KfMinion::NumAttacks; ++i) GAct.Attacks.Add(KfMinion::FirstAttack + i);
			for (int32 i = 0; i < 4; ++i) GAct.React[i] = KfMinion::FirstReact + i;
			for (int32 i = 0; i < KfMinion::NumDeaths; ++i) GAct.Deaths.Add(KfMinion::FirstDeath + i);
		}
		else if (GIsOpen)
		{
			// the open character brings its own: the same skeleton, so the transfer below is exact
			GAct.Src = &KfOpenMan::Get();
			GAct.Name = TEXT("the open character itself");
			SrcIdle = KfOpenMan::Idle;
			GAct.Attacks = { KfOpenMan::Attack, KfOpenMan::Attack2, KfOpenMan::Attack3 };
			GAct.React[ReactFront] = KfOpenMan::ReactFront; GAct.React[ReactBack] = KfOpenMan::ReactBack;
			GAct.React[ReactLeft] = KfOpenMan::ReactLeft; GAct.React[ReactRight] = KfOpenMan::ReactRight;
			// no death falls: its ragdoll takes over the moment it dies
		}
		else
		{
			const FString A = TEXT("/Game/Characters/Mannequins/Anims/");
			static TArray<FString> Paths;
			Paths.Reset();
			for (const TCHAR* N : { TEXT("Unarmed/MM_Idle"), TEXT("Unarmed/Attack/MM_Attack_01"), TEXT("Unarmed/Attack/MM_Attack_02"), TEXT("Unarmed/Attack/MM_Attack_03"),
				TEXT("Rifle/HitReact/MM_HitReact_Front_Lgt_01"), TEXT("Rifle/HitReact/MM_HitReact_Back_Med_01"), TEXT("Rifle/HitReact/MM_HitReact_Front_Lgt_02"), TEXT("Rifle/HitReact/MM_HitReact_Front_Lgt_03"),
				TEXT("Death/MM_Death_Front_01"), TEXT("Death/MM_Death_Front_02"), TEXT("Death/MM_Death_Front_03"), TEXT("Death/MM_Death_Back_01"), TEXT("Death/MM_Death_Left_01"), TEXT("Death/MM_Death_Right_01") })
				Paths.Add(A + N + TEXT(".") + FPaths::GetCleanFilename(N));
			KfAnim::FDef Def;
			Def.Name = TEXT("Manny actions");
			Def.Mesh = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
			for (const FString& P : Paths) Def.Clips.Add(*P);
			KfAnim::Load(Def, GMannyActs);
			if (!GMannyActs.bValid) { UE_LOG(LogKfManny, Warning, TEXT("Hollow actions: none (%s)"), *GMannyActs.Error); return; }
			GAct.Src = &GMannyActs;
			GAct.Name = TEXT("Manny");
			GAct.Attacks = { 1, 2, 3 };
			GAct.React[0] = 4; GAct.React[1] = 5; GAct.React[2] = 6; GAct.React[3] = 7;
			GAct.Deaths = { 8, 9, 10, 11, 12, 13 };
		}
		KfAnim::MakeRetarget(*GAct.Src, SrcIdle, Dst, 0, GAct.R);
		if (!GAct.R.IsValid()) { UE_LOG(LogKfManny, Warning, TEXT("Hollow actions: the skeletons share no bones")); GAct.Src = nullptr; return; }
		const KfAnim::FData& S = *GAct.Src;

		// the source's idle carried over must be this skeleton's idle, bone for bone
		{
			TArray<FTransform> A, B, Ga, Gb;
			KfAnim::SampleRetargeted(GAct.R, SrcIdle, 0.0, A);
			KfAnim::Sample(Dst, 0, 0.0, B);
			KfAnim::ComponentSpacePose(Dst, A, Ga);
			KfAnim::ComponentSpacePose(Dst, B, Gb);
			GAct.IdleError = 0;
			for (int32 b = 1; b < Ga.Num(); ++b)
				GAct.IdleError = FMath::Max(GAct.IdleError, FMath::RadiansToDegrees(Ga[b].GetRotation().AngularDistance(Gb[b].GetRotation())));
		}
		// attacks: the blow lands when the faster hand is at its fastest
		const int32 HandL = Dst.Skel.Find(TEXT("hand_l")), HandR = Dst.Skel.Find(TEXT("hand_r"));
		TArray<FTransform> L;
		for (const int32 C : GAct.Attacks)
		{
			const double Len = S.Length[C];
			const int32 Steps = 40;
			double Best = -1, BestT = Len * 0.5;
			FVector PrevL = FVector::ZeroVector, PrevR = FVector::ZeroVector;
			for (int32 i = 0; i <= Steps && HandL >= 0 && HandR >= 0; ++i)
			{
				const double T = Len * i / Steps;
				KfAnim::SampleRetargeted(GAct.R, C, FMath::Min(T, Len - 1e-3), L);
				const FVector Pl = KfPose::BonePos(Dst, L, HandL), Pr = KfPose::BonePos(Dst, L, HandR);
				if (i > 0)
				{
					const double V = FMath::Max(FVector::Dist(Pl, PrevL), FVector::Dist(Pr, PrevR));
					if (V > Best) { Best = V; BestT = T; }
				}
				PrevL = Pl; PrevR = Pr;
			}
			GAct.Hit.Add(Len > 0 ? (float)FMath::Clamp(BestT / Len, 0.2, 0.85) : 0.5f);
		}
		// deaths: keep the ones that end low on the floor (not a stagger, not a launch into the air)
		const int32 Pelvis = Dst.Skel.Find(TEXT("pelvis"));
		const FVector Facing(FMath::Cos(FMath::DegreesToRadians(Dst.FacingYaw)), FMath::Sin(FMath::DegreesToRadians(Dst.FacingYaw)), 0);
		TArray<int32> Keep;
		FString DeathLog;
		for (const int32 C : GAct.Deaths)
		{
			const double Len = S.Length[C];
			if (Pelvis < 0 || Len <= 0) continue;
			KfAnim::SampleRetargeted(GAct.R, C, 0.0, L);
			const FVector P0 = KfPose::BonePos(Dst, L, Pelvis);
			double Top = P0.Z;
			for (int32 i = 1; i <= 16; ++i)
			{
				KfAnim::SampleRetargeted(GAct.R, C, Len * i / 16 - 1e-3, L);
				Top = FMath::Max(Top, KfPose::BonePos(Dst, L, Pelvis).Z);
			}
			const FVector P1 = KfPose::BonePos(Dst, L, Pelvis);
			// a stagger may lift it a little on the way down; a launch ends in the air
			const bool bLow = P1.Z < P0.Z * 0.75 && Top < P0.Z * 1.6;
			const FVector Move = P1 - P0;
			const double Along = FVector::DotProduct(FVector(Move.X, Move.Y, 0), Facing);
			const int32 Fall = FMath::Abs(Along) < P0.Z * 0.25 ? 0 : (Along > 0 ? 1 : -1);
			DeathLog += FString::Printf(TEXT(" %s(%s%s)"), *S.Clips[C]->GetName(), bLow ? TEXT("") : TEXT("skipped "), Fall > 0 ? TEXT("forward") : Fall < 0 ? TEXT("backward") : TEXT("slump"));
			if (!bLow) continue;
			Keep.Add(C); GAct.Fall.Add(Fall);
		}
		GAct.Deaths = Keep;
		UE_LOG(LogKfManny, Display, TEXT("Hollow actions from %s: %d attacks, %d flinches, %d deaths (%s), idle carried over within %.2f deg"),
			*GAct.Name, GAct.Attacks.Num(), GAct.React[0] >= 0 ? 4 : 0, GAct.Deaths.Num(), *DeathLog, GAct.IdleError);
	}

	const TCHAR* ActionSource() { BuildActions(); return *GAct.Name; }
	int32 NumAttacks() { BuildActions(); return GAct.Src ? GAct.Attacks.Num() : 1; }
	float AttackLength(int32 I)
	{
		BuildActions();
		return GAct.Src && GAct.Attacks.IsValidIndex(I) ? GAct.Src->Length[GAct.Attacks[I]] : Length(Attack);
	}
	float AttackHit(int32 I) { BuildActions(); return GAct.Hit.IsValidIndex(I) ? GAct.Hit[I] : 0.55f; }
	void SampleAttack(int32 I, double T, TArray<FTransform>& Out)
	{
		BuildActions();
		if (GAct.Src && GAct.Attacks.IsValidIndex(I)) KfAnim::SampleRetargeted(GAct.R, GAct.Attacks[I], FMath::Min(T, (double)AttackLength(I) - 1e-3), Out);
		else Sample(Attack, T, Out);
	}
	bool HasReacts() { BuildActions(); return GAct.Src && GAct.React[0] >= 0; }
	float ReactLength(int32 Dir) { BuildActions(); return HasReacts() ? GAct.Src->Length[GAct.React[Dir & 3]] : 0.f; }
	void SampleReact(int32 Dir, double T, TArray<FTransform>& Out)
	{
		if (!HasReacts()) { Sample(Idle, 0, Out); return; }
		KfAnim::SampleRetargeted(GAct.R, GAct.React[Dir & 3], FMath::Min(T, (double)ReactLength(Dir) - 1e-3), Out);
	}
	int32 NumDeaths() { BuildActions(); return GAct.Src ? GAct.Deaths.Num() : 0; }
	float DeathLength(int32 I) { BuildActions(); return GAct.Src && GAct.Deaths.IsValidIndex(I) ? GAct.Src->Length[GAct.Deaths[I]] : 0.f; }
	int32 DeathFall(int32 I) { BuildActions(); return GAct.Fall.IsValidIndex(I) ? GAct.Fall[I] : 0; }
	void SampleDeath(int32 I, double T, TArray<FTransform>& Out)
	{
		if (NumDeaths() == 0 || !GAct.Deaths.IsValidIndex(I)) { Sample(Idle, 0, Out); return; }
		KfAnim::SampleRetargeted(GAct.R, GAct.Deaths[I], FMath::Clamp(T, 0.0, (double)DeathLength(I) - 1e-3), Out);
	}
	const TArray<float>& UpperBodyMask() { BuildActions(); return GUpper; }
	double RetargetIdleError() { BuildActions(); return GAct.IdleError; }

	UPhysicsAsset* PhysicsAsset()
	{
		static UPhysicsAsset* PA = nullptr;
		static bool bTried = false;
		if (bTried) return PA;
		bTried = true;
		const KfAnim::FData& D = Get();
		if (!D.bValid) return nullptr;
		PA = D.Mesh ? D.Mesh->GetPhysicsAsset() : nullptr;
		if (!PA && GIsReptile)   // the pack ships one, but its mesh does not point at it
			PA = LoadObject<UPhysicsAsset>(nullptr, TEXT("/Game/Reptilian_monster/Base_mesh/Reptilian_monster_PhysicsAsset.Reptilian_monster_PhysicsAsset"));
		if (!PA) { UE_LOG(LogKfManny, Warning, TEXT("Hollows: no physics asset, no ragdolls")); return nullptr; }
		PA->AddToRoot();
		int32 Matched = 0;
		for (const USkeletalBodySetup* B : PA->SkeletalBodySetups) if (B && D.Skel.Find(B->BoneName) >= 0) ++Matched;
		UE_LOG(LogKfManny, Display, TEXT("Hollow ragdoll: %s, %d bodies (%d on this skeleton), %d joints"),
			*PA->GetName(), PA->SkeletalBodySetups.Num(), Matched, PA->ConstraintSetup.Num());
		return PA;
	}
}

// =================================================================== Wraith (the player)
namespace KfWraith
{
	static KfAnim::FData GData;
	static FMuzzle GMuzzle;
	static int32 GGunSlot = -1;
	static bool GLoaded = false;

	const FData& Get()
	{
		check(IsInGameThread());
		if (!GLoaded)
		{
			GLoaded = true;
			const FString A = TEXT("/Game/ParagonWraith/Characters/Heroes/Wraith/Animations/");
			static TArray<FString> Paths;
			Paths.Reset();
			for (const TCHAR* N : { TEXT("Locomotion_Combat/Idle_Combat"), TEXT("Locomotion_Combat/Jog_Fwd_Combat"), TEXT("Locomotion_Combat/Jog_Bwd_Combat"),
				TEXT("Locomotion_Combat/Jog_Left_Combat"), TEXT("Locomotion_Combat/Jog_Right_Combat"),
				TEXT("Idle_NonCombat"), TEXT("Jog_Fwd"), TEXT("Jog_Bwd"), TEXT("Jog_Left"), TEXT("Jog_Right"),
				TEXT("Jump_Start"), TEXT("Jump_Apex"), TEXT("Jump_Land"),
				TEXT("Locomotion_Combat/Jump_Start_Combat"), TEXT("Locomotion_Combat/Jump_Apex_Combat"), TEXT("Locomotion_Combat/Jump_Land_Combat"),
				TEXT("HitReact_Front"), TEXT("HitReact_Back"), TEXT("HitReact_Left"), TEXT("HitReact_Right"),
				TEXT("Death_Forward"), TEXT("Death_Backward") })
			{
				const FString Leaf = FPaths::GetCleanFilename(N);
				Paths.Add(A + N + TEXT(".") + Leaf);
			}
			KfAnim::FDef Def;
			Def.Name = TEXT("Wraith");
			Def.Mesh = TEXT("/Game/ParagonWraith/Characters/Heroes/Wraith/Meshes/Wraith.Wraith");
			for (const FString& P : Paths) Def.Clips.Add(*P);
			check(Def.Clips.Num() == ClipCount);
			Def.Locomotion = { JogF, JogB, JogL, JogR, RelaxJogF, RelaxJogB, RelaxJogL, RelaxJogR };
			KfAnim::Load(Def, GData);
			if (!GData.bValid) { UE_LOG(LogKfManny, Error, TEXT("Wraith unavailable: %s"), *GData.Error); return GData; }

			GGunSlot = KfAnim::FindSlot(GData, TEXT("weapon"));
			if (const USkeletalMeshSocket* S = GData.Mesh->FindSocket(TEXT("Muzzle_01")))
			{
				GMuzzle.Bone = GData.Skel.Find(S->BoneName);
				GMuzzle.Offset = FVector3d(S->RelativeLocation);
				GMuzzle.Axis = FVector3d(S->RelativeRotation.RotateVector(FVector::ForwardVector));
			}
			UE_LOG(LogKfManny, Display, TEXT("Wraith rifle: material slot %d, muzzle on bone %s"), GGunSlot,
				GMuzzle.Bone >= 0 ? *GData.Skel.Names[GMuzzle.Bone].ToString() : TEXT("(none)"));
		}
		return GData;
	}

	const FMuzzle& Muzzle() { Get(); return GMuzzle; }
	int32 GunSlot() { Get(); return GGunSlot; }

	float TakeOff(int32 StartClip)
	{
		static TMap<int32, float> Cache;
		if (const float* F = Cache.Find(StartClip)) return *F;
		const FData& D = Get();
		float Best = 0.f;
		const int32 Pelvis = D.Skel.Find(TEXT("pelvis"));
		if (D.bValid && Pelvis >= 0 && D.Length.IsValidIndex(StartClip) && D.Length[StartClip] > 0)
		{
			TArray<FTransform> L;
			double MinZ = DBL_MAX;
			for (int32 i = 0; i <= 24; ++i)
			{
				const double T = D.Length[StartClip] * 0.7 * i / 24;   // the crouch is in the first part
				KfAnim::Sample(D, StartClip, T, L);
				const double Z = KfPose::BonePos(D, L, Pelvis).Z;
				if (Z < MinZ) { MinZ = Z; Best = (float)T; }
			}
		}
		Cache.Add(StartClip, Best);
		return Best;
	}

	static KfAnim::FRetarget GSwingR;
	static TArray<FSwing> GSwings;
	static TArray<float> GUpper, GSwingMask;
	static bool GSwingsBuilt = false;

	static void BuildSwings()
	{
		if (GSwingsBuilt) return;
		GSwingsBuilt = true;
		const FData& D = Get();
		if (!D.bValid) return;
		GUpper = KfPose::UpperBodyMask(D);
		GSwingMask = GUpper;
		if (const int32 Cl = D.Skel.Find(TEXT("clavicle_l")); Cl >= 0)
			for (int32 b = 0; b < D.Skel.Num(); ++b)
				for (int32 c = b; c >= 0; c = D.Skel.Parents[c])
					if (c == Cl) { GSwingMask[b] = 0.33f; break; }
		if (!KfMinion::IsAvailable() || !KfMinion::Get().bValid) return;
		const FData& S = KfMinion::Get();
		KfAnim::MakeRetarget(S, KfMinion::Idle, D, RelaxIdle, GSwingR);
		if (!GSwingR.IsValid()) return;
		const int32 HandL = D.Skel.Find(TEXT("hand_l")), HandR = D.Skel.Find(TEXT("hand_r"));
		if (HandL < 0 || HandR < 0) return;
		const FRotator ToActor = KfAnim::FaceForward(D);
		TArray<FTransform> L;
		FString Log;
		for (int32 i = 0; i < KfMinion::NumAttacks; ++i)
		{
			const int32 C = KfMinion::FirstAttack + i;
			const double Len = S.Length[C];
			const int32 Steps = 48;
			TArray<FVector> PR; TArray<double> VR, VL;
			FVector PrevL = FVector::ZeroVector;
			for (int32 k = 0; k <= Steps; ++k)
			{
				KfAnim::SampleRetargeted(GSwingR, C, FMath::Min(Len * k / Steps, Len - 1e-3), L);
				const FVector Pl = KfPose::BonePos(D, L, HandL);
				PR.Add(KfPose::BonePos(D, L, HandR));
				if (k > 0) { VR.Add(FVector::Dist(PR[k], PR[k - 1])); VL.Add(FVector::Dist(Pl, PrevL)); }
				PrevL = Pl;
			}
			int32 Peak = 0;
			for (int32 k = 1; k < VR.Num(); ++k) if (VR[k] > VR[Peak]) Peak = k;
			double PeakL = 0;
			for (const double V : VL) PeakL = FMath::Max(PeakL, V);
			if (VR[Peak] < PeakL * 0.8) continue;           // a left-hand blow: Wraith holds the sword in his right
			int32 A = Peak, B = Peak;
			while (A > 0 && VR[A - 1] > VR[Peak] * 0.35) --A;
			while (B < VR.Num() - 1 && VR[B + 1] > VR[Peak] * 0.35) ++B;
			const double Dt = Len / Steps;
			const FVector Travel = ToActor.RotateVector(PR[B + 1] - PR[A]);
			const FVector2D Dir(Travel.Y, Travel.Z);
			if (Dir.Size() < 20.0) continue;
			FSwing Sw;
			Sw.Clip = C;
			Sw.Start = (float)FMath::Max(0.0, A * Dt - 0.1);
			Sw.End = (float)FMath::Min(Len, (B + 1) * Dt + 0.15);
			Sw.Hit = (float)FMath::Clamp(((Peak + 0.5) * Dt - Sw.Start) / FMath::Max(Sw.End - Sw.Start, 0.05f), 0.15, 0.85);
			Sw.Dir = Dir.GetSafeNormal();
			GSwings.Add(Sw);
			Log += FString::Printf(TEXT(" %s(%+.0f deg)"), KfMinion::GClipNames[C], FMath::RadiansToDegrees(FMath::Atan2(Sw.Dir.Y, Sw.Dir.X)));
		}
		UE_LOG(LogKfManny, Display, TEXT("Wraith sword strikes from the melee minion: %d:%s"), GSwings.Num(), *Log);
	}

	const TArray<FSwing>& Swings() { BuildSwings(); return GSwings; }
	int32 PickSwing(const FVector2D& Dir)
	{
		BuildSwings();
		int32 Best = -1;
		double BestDot = -2;
		const FVector2D U = Dir.GetSafeNormal();
		for (int32 i = 0; i < GSwings.Num(); ++i)
		{
			const double Dot = FVector2D::DotProduct(GSwings[i].Dir, U);
			if (Dot > BestDot) { BestDot = Dot; Best = i; }
		}
		return Best;
	}
	void SampleSwing(int32 Swing, double T, TArray<FTransform>& Out)
	{
		BuildSwings();
		if (!GSwings.IsValidIndex(Swing)) { Sample(RelaxIdle, 0, Out); return; }
		const FSwing& Sw = GSwings[Swing];
		KfAnim::SampleRetargeted(GSwingR, Sw.Clip, FMath::Clamp(T, 0.0, (double)KfMinion::Get().Length[Sw.Clip] - 1e-3), Out);
	}
	const TArray<float>& UpperBodyMask() { BuildSwings(); return GUpper; }
	const TArray<float>& SwingMask() { BuildSwings(); return GSwingMask; }
}
