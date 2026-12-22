// Kerfline - Hollow enemy: AI, procedural animation, posed-space dismemberment.
#include "KfHollow.h"
#include "KfProfile.h"
#include "KfGameMode.h"
#include "KfSliceSubsystem.h"
#include "KfMeshes.h"
#include "KfDebris.h"
#include "KfPlayer.h"
#include "KfManny.h"
#include "KfGpuSkin.h"
#include "Engine/DamageEvents.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/CommandLine.h"
#include "Components/PoseableMeshComponent.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "KfSlicerSettings.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "ProceduralMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "EngineUtils.h"
#include "KfBlood.h"
#include "Algo/Sort.h"
#include "KfGrabComponent.h"
#include "KfHealthComponent.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"

using namespace Kf;

static constexpr double KfHalfHeight = 92.0;
static constexpr double KfCrawlHalfHeight = 30.0;
// damage of a cut: every cut hurts, losing a part hurts more
static constexpr float KfCutDamage = 10.f, KfHeadDamage = 60.f, KfArmDamage = 25.f, KfLegDamage = 20.f;

namespace
{
	// One sliceable body per process (the monster's slicing LOD, its materials); every Hollow shares it.
	TSharedPtr<FSlMesh, ESPMode::ThreadSafe> HollowMesh()
	{
		static TSharedPtr<FSlMesh, ESPMode::ThreadSafe> M;
		if (!M.IsValid()) M = KfMonster::BuildSliceable();
		return M;
	}
	FQuat4d QA(const FVector3d& Axis, double A) { return FQuat4d(Axis.GetSafeNormal(), A); }
}

AKfHollow::AKfHollow()
{
	PrimaryActorTick.bCanEverTick = true;
	GetCapsuleComponent()->InitCapsuleSize(30.f, (float)KfHalfHeight);
	// loose pieces block the player, not the Hollows: they walk straight at you and would stick on crates
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
	if (UKfSlicerSettings::Get().bUseFreshPieceChannel) GetCapsuleComponent()->SetCollisionResponseToChannel(UKfSlicerSettings::Get().FreshPieceChannel, ECR_Ignore);
	GetMesh()->SetVisibility(false);
	// health: every cut and blow costs some, and each limb lost costs more (the head most)
	Life = CreateDefaultSubobject<UKfHealthComponent>(TEXT("Health"));
	Life->MaxHealth = MaxHealth;
	Life->bApplyActorDamage = false;   // Take Damage below decides what a hit costs
	Life->AddPart(TEXT("arm_l"), TEXT("Arm"), KfArmDamage);
	Life->AddPart(TEXT("arm_r"), TEXT("Arm"), KfArmDamage);
	Life->AddPart(TEXT("leg_l"), TEXT("Leg"), KfLegDamage);
	Life->AddPart(TEXT("leg_r"), TEXT("Leg"), KfLegDamage);
	Life->AddPart(TEXT("head"), TEXT("Head"), KfHeadDamage);
	// the mannequin skeletons face +Y in their own space: turned to face the actor's +X (PlaceBody sets
	// the exact yaw and height once the monster is known)
	Puppet = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Puppet"));
	Puppet->SetupAttachment(GetCapsuleComponent());
	Puppet->SetRelativeLocationAndRotation(FVector(0, 0, -KfHalfHeight), FRotator(0, -90, 0));
	Puppet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Puppet->SetCastShadow(true);
	Body = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(GetCapsuleComponent());
	Body->SetRelativeLocationAndRotation(FVector(0, 0, -KfHalfHeight), FRotator(0, -90, 0));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(true);
	Body->SetVisibility(false);

	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0, 220, 0);
	Move->MaxWalkSpeed = 190.f;
}

const USceneComponent* AKfHollow::DrawnBody() const
{
	if ((bRagdoll || bWasRagdoll) && Ragdoll) return Ragdoll;
	return bIntact || bGpuBody ? (const USceneComponent*)Puppet : (const USceneComponent*)Body;
}

FVector AKfHollow::ChestWorld() const
{
	if (bRagdoll && Ragdoll)
	{
		for (const TCHAR* B : { TEXT("spine_03"), TEXT("spine_02"), TEXT("pelvis") })
			if (const int32 I = Ragdoll->GetBoneIndex(B); I != INDEX_NONE) return Ragdoll->GetBoneTransform(I).GetLocation();
	}
	const FTransform Xf = BodyTransform();
	for (const TCHAR* B : { TEXT("spine_03"), TEXT("spine_02"), TEXT("pelvis") })
		if (const int32 I = Rig.Bone(B); I >= 0) return Xf.TransformPosition(Rig.BonePos(I));
	return GetActorLocation();
}

void AKfHollow::AddBleed(const FVector& P, const FVector& Dir, int32 Beats)
{
	if (!KfBlood::IsAvailable() || Rig.Skel.Num() == 0) return;
	const FTransform Xf = BodyTransform();
	int32 Best = -1;
	double BestD = DBL_MAX;
	for (int32 b = 0; b < Rig.Skel.Num(); ++b)
	{
		const double D = FVector::DistSquared(Xf.TransformPosition(Rig.BonePos(b)), P);
		if (D < BestD) { BestD = D; Best = b; }
	}
	if (Best < 0) return;
	if (Bleeds.Num() >= 4) Bleeds.RemoveAt(0);
	const FTransform BoneW = Rig.BoneTransform(Best) * Xf;
	FBleed& B = Bleeds.AddDefaulted_GetRef();
	B.Bone = Best;
	B.Local = BoneW.InverseTransformPosition(P);
	B.LocalDir = BoneW.InverseTransformVectorNoScale(Dir.GetSafeNormal());
	B.T = 0.12f;
	B.Left = Beats;
}

void AKfHollow::TickBleeds(float Dt)
{
	if (Bleeds.Num() == 0) return;
	const FTransform Xf = BodyTransform();
	for (int32 i = Bleeds.Num() - 1; i >= 0; --i)
	{
		FBleed& B = Bleeds[i];
		B.T -= Dt;
		if (B.T > 0.f) continue;
		if (B.Bone < 0 || B.Bone >= Rig.Skel.Num()) { Bleeds.RemoveAtSwap(i); continue; }
		// the stump follows the body (walking, crawling, or limp)
		const FTransform BoneW = Rig.BoneTransform(B.Bone) * Xf;
		const float Fade = FMath::Clamp(B.Left / 6.f, 0.3f, 1.f);
		KfBlood::Spurt(this, BoneW.TransformPosition(B.Local), BoneW.TransformVectorNoScale(B.LocalDir), 0.5f * Fade, this);
		B.T = FMath::FRandRange(0.2f, 0.32f);
		if (--B.Left <= 0) Bleeds.RemoveAtSwap(i);
	}
}

bool AKfHollow::ShoveFromPlayer()
{
	if (!Ragdoll || !Ragdoll->IsVisible()) return false;
	const ACharacter* Pl = Cast<ACharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Pl || FVector::DistSquared(Pl->GetActorLocation(), PelvisWorld()) > FMath::Square(320.0)) return false;   // a body is under 3 m long
	// not while the player is holding it up with the grab
	if (const UKfGrabComponent* G = Pl->FindComponentByClass<UKfGrabComponent>(); G && G->GetHeld() == this) return false;
	const UCapsuleComponent* Cap = Pl->GetCapsuleComponent();
	const FVector C = Pl->GetActorLocation();
	const double R = Cap->GetScaledCapsuleRadius(), HH = Cap->GetScaledCapsuleHalfHeight();
	const FVector V = Pl->GetVelocity() * FVector(1, 1, 0);
	const double Speed = V.Size();
	const FVector VDir = Speed > 20.0 ? V / Speed : FVector::ZeroVector;
	bool bTouched = false;
	int32 NBodies = 0, NHigh = 0, NFar = 0;
	double Closest = 1e9;
	for (FBodyInstance* B : Ragdoll->Bodies)
	{
		if (!B || !B->IsValidBodyInstance()) continue;
		++NBodies;
		// a body as a ball: its centre, and half its shape's middle size (a limb's thickness, about)
		const FVector P = B->GetUnrealWorldTransform().GetLocation();
		const FBox L = B->GetBodyBoundsLocal();
		FVector E = L.IsValid ? L.GetExtent() : FVector(10.0);
		double Ext[3] = { E.X, E.Y, E.Z };
		Algo::Sort(Ext);
		const double Rad = FMath::Clamp(Ext[1], 5.0, 30.0);
		if (P.Z + Rad < C.Z - HH || P.Z - Rad > C.Z + HH) { ++NHigh; continue; }
		const double D = FVector::Dist2D(P, C), Reach = R + Rad + 4.0;
		Closest = FMath::Min(Closest, D - Rad);
		if (D >= Reach) { ++NFar; continue; }
		// out of the way: away from the player, leaning the way they walk
		FVector Away = (P - C) * FVector(1, 1, 0);
		Away = Away.IsNearlyZero() ? (VDir.IsZero() ? Pl->GetActorForwardVector() : VDir) : Away.GetSafeNormal();
		const FVector Dir = (Away + VDir).GetSafeNormal2D();
		if (Dir.IsZero()) continue;
		const double Target = FMath::Max(Speed * 1.15, 90.0) * FMath::Clamp(1.3 - D / Reach, 0.3, 1.0);
		FVector Vb = B->GetUnrealWorldVelocity();
		const double Along = FVector::DotProduct(Vb, Dir);
		if (Along >= Target) continue;
		Vb += Dir * (Target - Along);
		B->SetLinearVelocity(Vb, false);
		bTouched = true;
	}
	static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("KfRagdollLog"));
	if (bLog && GFrameCounter % 15 == 0)
		UE_LOG(LogTemp, Display, TEXT("KFSHOVE %s bodies %d too high/low %d too far %d closest %.0f cm touched %d"), *GetName(), NBodies, NHigh, NFar, Closest, bTouched ? 1 : 0);
	if (bTouched) { Ragdoll->WakeAllRigidBodies(); ++Shoves; }
	return bTouched;
}

int32 AKfHollow::RagdollBodies() const
{
	int32 N = 0;
	if (Ragdoll) for (const FBodyInstance* B : Ragdoll->Bodies) if (B && B->IsValidBodyInstance()) ++N;
	return N;
}

FVector AKfHollow::PelvisWorld() const
{
	if (bRagdoll && Ragdoll)
	{
		const int32 I = Ragdoll->GetBoneIndex(TEXT("pelvis"));
		if (I != INDEX_NONE) return Ragdoll->GetBoneTransform(I).GetLocation();
	}
	return BodyTransform().TransformPosition(Rig.BonePos(Rig.Bone(TEXT("pelvis"))));
}

FTransform AKfHollow::BodyTransform() const
{
	if (bRagdoll || bWasRagdoll) return CorpseXf;
	return DrawnBody()->GetComponentTransform();
}

void AKfHollow::BeginPlay()
{
	Super::BeginPlay();
	const KfMonster::FData& D = KfMonster::Get();
	if (!D.bValid)
	{
		UE_LOG(LogTemp, Error, TEXT("Hollow: its body is unavailable (%s)"), *D.Error);
		Destroy();
		return;
	}
	Seed = FMath::FRand() * 10.f;
	IdleTime = Seed; WalkTime = Seed; StridePhase = FMath::Frac(Seed);
	// the capsule fits the monster: the reptile stands about 2.3 m, Manny 1.8 m
	const double H = FMath::Clamp(D.Height, 150.0, 260.0);
	Scale = FMath::Max(1.0, H / 180.0);
	const float Half = (float)FMath::Clamp(H * 0.5 + 2.0, 80.0, 130.0);
	const float OldHalf = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	if (FMath::Abs(Half - OldHalf) > 1.f)
	{
		GetCapsuleComponent()->SetCapsuleSize(FMath::Clamp(Half * 0.33f, 30.f, 40.f), Half);
		AddActorWorldOffset(FVector(0, 0, Half - OldHalf));
	}
	BaseSpeed = FMath::FRandRange(150.f, 235.f) * (KfMonster::IsReptile() ? 1.2f : 1.f);
	GetCharacterMovement()->MaxWalkSpeed = BaseSpeed;
	bCharger = FMath::FRand() < 0.7f;
	KfMonster::SetupPuppet(Puppet);
	const TArray<uint16>& Slots = KfMonster::SlotMaterials();
	for (int32 i = 0; i < Slots.Num(); ++i) Puppet->SetMaterial(i, AKfGameMode::MaterialFor(this, Slots[i]));
	PlaceBody();
	Rig.Set(HollowMesh(), D.Skel, D.Binds, D.InverseBinds);
	Rig.MapSource(D.Skel);
	Animate(0.f);
	Rig.PrevPal = Rig.Pal;
	if (const int32 Pelvis = Rig.Bone(TEXT("pelvis")); Pelvis >= 0) PelvisRestZ = FMath::Max(40.0, (double)Rig.BonePos(Pelvis).Z);
	KfMonster::PushPose(Rig, Puppet);
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) S->RegisterSliceable(this, this);
}

void AKfHollow::EndPlay(const EEndPlayReason::Type Reason)
{
	if (bRagdoll) { if (AKfGameMode* GM = AKfGameMode::Get(this)) GM->ActiveRagdolls = FMath::Max(0, GM->ActiveRagdolls - 1); bRagdoll = false; }
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) S->UnregisterSliceable(this);
	Super::EndPlay(Reason);
}

void AKfHollow::Tick(float Dt)
{
	Super::Tick(Dt);
	TickBleeds(Dt);
	if (bDead)
	{
		if (bRagdoll)
		{
			// a corpse: the bodies do the work; the rig follows them while any is awake
			RagdollT += Dt;
			// the capsule where it died must not stand in anyone's way
			if (GetCapsuleComponent()->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
			{
				GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
			if (Ragdoll && !Ragdoll->IsVisible())
			{
				// a frame late: the skeletal mesh has taken its pose from the bodies by now
				Ragdoll->SetVisibility(true);
				Puppet->SetVisibility(false);
				Body->SetVisibility(false);
				if (OldRagdoll) { OldRagdoll->DestroyComponent(); OldRagdoll = nullptr; }
			}
			if (ShoveFromPlayer()) StillT = 0;
			bool bAwake = Ragdoll && Ragdoll->IsAnyRigidBodyAwake();
			if (bAwake && RagdollT > 1.f)
			{
				// it trembles on the floor for ages before the solver lets it sleep: nearly still for 0.8 s is enough
				double MaxV = 0;
				for (FBodyInstance* B : Ragdoll->Bodies) if (B && B->IsValidBodyInstance()) MaxV = FMath::Max(MaxV, (double)B->GetUnrealWorldVelocity().Size());
				StillT = MaxV < 15.0 ? StillT + Dt : 0.f;
				if (StillT > 0.8f) { Ragdoll->PutAllRigidBodiesToSleep(); StillT = 0; bAwake = false; }
			}
			if (bAwake) { SyncRigFromRagdoll(); bPalStill = false; }
			else if (!bPalStill) { SyncRigFromRagdoll(); Rig.PrevPal = Rig.Pal; bPalStill = true; }  // at rest: no velocity for cut pieces
			static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("KfRagdollLog"));
			if (bLog && Ragdoll && FMath::FloorToInt(RagdollT * 5) != FMath::FloorToInt((RagdollT - Dt) * 5))
			{
				double MaxV = 0;
				int32 Awake = 0;
				for (FBodyInstance* B : Ragdoll->Bodies) if (B && B->IsValidBodyInstance()) { MaxV = FMath::Max(MaxV, (double)B->GetUnrealWorldVelocity().Size()); Awake += B->IsInstanceAwake() ? 1 : 0; }
				UE_LOG(LogTemp, Display, TEXT("KFRAGDOLL %s t %.2f bodies %d awake %d maxv %.0f pelvis z %.0f"), *GetName(), RagdollT, RagdollBodies(), Awake, MaxV, PelvisWorld().Z);
			}
			return;
		}
		if (bDying)
		{
			// no ragdoll: the death fall plays out, then the body becomes a rigid piece where it lies
			DyingT += Dt;
			Animate(Dt);
			if (bIntact || bGpuBody) KfMonster::PushPose(Rig, Puppet); else Rig.SkinAndUpload(Body, false);
			if (DyingT >= DeathLen) { bDying = false; StartBake(); }
			return;
		}
		if (bBaking && BakeTask.IsCompleted()) FinishDeath();
		return;
	}
	if (bCrawl)
	{
		CrawlW = FMath::Min(1.f, CrawlW + Dt * 2.5f);   // falls forward onto the floor
		CrawlPhase += Dt * (0.6 + GetVelocity().Size2D() / (bHasArms ? 22.0 : 10.0));
	}
	{
		KF_PROF(HollowAI);
		if (!bFrozen) Think(Dt);
		Animate(bFrozen ? 0.f : Dt);
	}
	if (bIntact || bGpuBody) { KF_PROF(Upload); KfMonster::PushPose(Rig, Puppet); } // the GPU skins it
	else Rig.SkinAndUpload(Body, false);
}

void AKfHollow::Think(float Dt)
{
	AttackCooldown -= Dt;
	Stagger = FMath::Max(0.f, Stagger - Dt);
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	AKfPlayer* KP = Cast<AKfPlayer>(Player);
	if (!Player || (KP && KP->IsDead())) return;
	if (bEntry)
	{
		// first through the door it came from
		FVector ToE = EntryPoint - GetActorLocation();
		ToE.Z = 0;
		if (ToE.Size() < 120.0 || bCrawl) bEntry = false;
		else { AddMovementInput(ToE.GetSafeNormal(), 1.f); return; }
	}
	FVector To = Player->GetActorLocation() - GetActorLocation();
	const double Dz = FMath::Abs(To.Z);
	To.Z = 0;
	// in Manny-sized units: a bigger monster reaches further. On another floor (a level above or
	// below) the player is out of reach however close they look from overhead.
	const double Dist = Dz > 170.0 * Scale ? FMath::Max(To.Length() / Scale, 400.0) : To.Length() / Scale;
	const FVector Dir = To.GetSafeNormal();
	const FVector Go = ChaseDir(Player->GetActorLocation(), Dt);   // where to walk: the path's next corner
	if (!bCrawl)
	{
		// the last stretch at a run (most of them), back to a lurch up close
		const bool bCharge = bCharger && Dist > 170.0 && Dist < 700.0 && Stagger <= 0 && AttackTimer <= 0;
		GetCharacterMovement()->MaxWalkSpeed = bCharge ? FMath::Min(BaseSpeed * 2.3f, 520.f) : BaseSpeed;
	}
	if (AttackTimer > 0)
	{
		AttackTimer -= Dt;
		SetActorRotation(FMath::RInterpTo(GetActorRotation(), Dir.Rotation(), Dt, 6.f));
		const float T = 1.f - AttackTimer / AttackLen;
		if (!bAttackLanded && T >= AttackHitFrac)
		{
			bAttackLanded = true;
			if (Dist < 185.0 && KP) KP->TakeHit(16.f, GetActorLocation());
		}
		return;
	}
	if (Stagger > 0) return;
	if (bCrawl)
	{
		// on the floor: drag itself at you and grab at your legs
		if (LungeTimer > 0) { LungeTimer -= Dt; return; }
		if (Dist < 125.0 && AttackCooldown <= 0)
		{
			LungeTimer = 0.45f; AttackCooldown = 1.4f;
			if (KP) KP->TakeHit(bHasArms ? 8.f : 4.f, GetActorLocation());
			return;
		}
		if (Dist > 85.0) AddMovementInput(Go, 1.f);
		return;
	}
	if (bHasArms && Dist < 150.0 && AttackCooldown <= 0)
	{
		// a different strike each time (the clips come from KfMonster)
		const int32 N = KfMonster::NumAttacks();
		AttackIdx = N > 1 ? (AttackIdx + 1 + FMath::RandRange(0, N - 2)) % N : 0;
		AttackLen = FMath::Max(0.4f, KfMonster::AttackLength(AttackIdx));
		AttackHitFrac = KfMonster::AttackHit(AttackIdx);
		AttackTimer = AttackLen; AttackCooldown = AttackLen + 0.6f; bAttackLanded = false;
		return;
	}
	if (!bHasArms && Dist < 105.0 && AttackCooldown <= 0)
	{
		AttackCooldown = 1.6f;
		if (KP) KP->TakeHit(6.f, GetActorLocation()); // armless: it can only shove
		return;
	}
	if (Dist > 120.0) AddMovementInput(Go, 1.f);
}

FVector AKfHollow::ChaseDir(const FVector& Target, float Dt)
{
	const FVector Me = GetActorLocation();
	const FVector Straight = (Target - Me).GetSafeNormal2D();
	const AKfGameMode* GM = AKfGameMode::Get(this);
	if (!GM || !GM->IsPremadeLevel()) return Straight;     // the built levels are one open floor
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!Nav || !Nav->GetDefaultNavDataInstance()) return Straight;
	RepathT -= Dt;
	if (RepathT <= 0 || !PathPts.IsValidIndex(PathIdx))
	{
		RepathT = FMath::FRandRange(0.35f, 0.6f);
		PathPts.Reset();
		PathIdx = 0;
		if (const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(this, Me, Target, this))
			if (Path->IsValid() && Path->PathPoints.Num() > 1) { PathPts = Path->PathPoints; PathIdx = 1; }
	}
	// the corners already reached (close on the floor plan and about the same height)
	const double Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	while (PathPts.IsValidIndex(PathIdx) && FVector::Dist2D(Me, PathPts[PathIdx]) < 70.0 && FMath::Abs(Me.Z - Half - PathPts[PathIdx].Z) < 120.0) ++PathIdx;
	if (!PathPts.IsValidIndex(PathIdx)) return Straight;   // no path (off the navmesh): straight at it
	// caught on a lip or a step the path ignores: hop
	StuckT = GetVelocity().Size2D() < 25.0 && !bCrawl && Stagger <= 0 && AttackTimer <= 0 && FVector::Dist2D(Me, Target) > 300.0 ? StuckT + Dt : 0.f;
	if (StuckT > 1.2f && GetCharacterMovement()->IsMovingOnGround()) { Jump(); StuckT = 0; RepathT = 0; }
	const FVector D = (PathPts[PathIdx] - Me).GetSafeNormal2D();
	return D.IsNearlyZero() ? Straight : D;
}

float AKfHollow::AttackProgress() const
{
	return AttackTimer > 0 && !bCrawl ? 1.f - AttackTimer / AttackLen : -1.f;
}

void AKfHollow::PlaceBody()
{
	// Tip the body forward about the actor's right axis and slide it so the pelvis ends up just above the
	// floor, at the capsule's centre line. CrawlW = 0 is the plain upright placement.
	const double Half = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	const FQuat Tip(FVector::YAxisVector, FMath::DegreesToRadians(82.0) * CrawlW);
	const FQuat Rot = Tip * FQuat(FRotator(0, KfMonster::MeshYaw(), 0));
	const FVector PelvisAt(0, 0, -Half + FMath::Lerp(PelvisRestZ, 17.0, (double)CrawlW));
	const FVector Origin = PelvisAt - Tip.RotateVector(FVector(0, 0, PelvisRestZ));
	for (USceneComponent* C : { (USceneComponent*)Puppet, (USceneComponent*)Body })
		if (C) C->SetRelativeLocationAndRotation(Origin, Rot);
}

void AKfHollow::Animate(float Dt)
{
	using namespace KfMonster;
	FKfSkinnedBody& R = Rig;
	if (bDying)
	{
		// the death clip, eased in from the pose it died in; nothing of the lurch on top
		SampleDeath(DeathIdx, DyingT, PoseTmp);
		const float W = FMath::Clamp(DyingT / 0.15f, 0.f, 1.f);
		Pose = DeathFrom.Num() == PoseTmp.Num() ? DeathFrom : PoseTmp;
		Blend(Pose, PoseTmp, W);
		R.ResetPose();
		R.ApplyLocal(Pose);
		R.Evaluate();
		return;
	}
	if (bCrawl) PlaceBody();
	const double Speed = GetVelocity().Size2D();
	const double GsW = GroundSpeed(Walk) > 20.f ? GroundSpeed(Walk) : 160.0;
	const double GsR = GroundSpeed(Run) > GsW + 20.0 ? GroundSpeed(Run) : GsW * 2.2;
	const double LenW = Length(Walk), LenR = Length(Run);
	IdleTime += Dt;
	WalkTime += Dt * (float)FMath::Clamp(Speed / GsW, 0.0, 1.8);
	// walk blending into run above walking pace; both clips run on one stride phase, so the feet agree
	const double RunW = FMath::Clamp((Speed - GsW) / (GsR - GsW), 0.0, 1.0);
	const double StrideCm = FMath::Lerp(GsW * LenW, GsR * LenR, RunW);
	StridePhase = FMath::Frac(StridePhase + Dt * Speed / FMath::Max(StrideCm, 1.0));
	// the clips: idle / walk / run by speed, the punch while attacking
	Sample(Idle, IdleTime, Pose);
	const float Move = bCrawl ? 0.f : (float)FMath::Clamp(Speed / 60.0, 0.0, 1.0);
	if (Move > 0.f)
	{
		Sample(Walk, StridePhase * LenW, PoseTmp);
		if (RunW > 0.0) { Sample(Run, StridePhase * LenR, PoseTmp2); Blend(PoseTmp, PoseTmp2, (float)RunW); }
		Blend(Pose, PoseTmp, Move);
	}
	const double Ta = AttackTimer > 0 && !bCrawl ? 1.0 - AttackTimer / AttackLen : -1.0;
	if (Ta >= 0)
	{
		SampleAttack(AttackIdx, Ta * AttackLen, PoseTmp);
		Blend(Pose, PoseTmp, (float)FMath::Clamp(FMath::Min(Ta / 0.12, (1.0 - Ta) / 0.15), 0.0, 1.0));
	}
	// a flinch on top: the upper body takes the blow, the legs a little of it
	float ReactNow = 0.f;
	if (ReactDir >= 0)
	{
		ReactT += Dt;
		if (bCrawl || ReactT >= ReactLen) ReactDir = -1;
		else
		{
			SampleReact(ReactDir, ReactT, PoseTmp);
			ReactNow = ReactW * FMath::Clamp(FMath::Min(ReactT / 0.06f, (ReactLen - ReactT) / 0.2f), 0.f, 1.f);
			KfPose::BlendMasked(Pose, PoseTmp, ReactNow, UpperBodyMask(), 0.35f);
		}
	}
	R.ResetPose();
	R.ApplyLocal(Pose);

	// the Hollow's own lurch on top: hunched spine, cocked twitching head, arms reaching for you
	const FTransform BodyXf = BodyTransform();
	const FVector3d Fwd(BodyXf.InverseTransformVectorNoScale(GetActorForwardVector()));
	const FVector3d Right(BodyXf.InverseTransformVectorNoScale(GetActorRightVector()));
	const FVector3d Up(0, 0, 1);
	const double Tm = GetWorld() ? GetWorld()->GetTimeSeconds() + Seed : Seed;
	if (bCrawl)
	{
		// Crawling, posed against the world (the body is tipped over): arms claw forward in turn and
		// plant under the shoulders, legs (what is left of them) trail behind, the head lifts to look at you.
		const FVector3d Down(BodyXf.InverseTransformVectorNoScale(FVector(0, 0, -1)));
		R.Evaluate();
		const FVector3d Across = FVector3d(R.BonePos(R.Bone(TEXT("upperarm_r"))) - R.BonePos(R.Bone(TEXT("upperarm_l"))));
		const FVector3d ROut = Across.IsNearlyZero() ? Right : (FVector3d::DotProduct(Across, Right) >= 0 ? Right : -Right);
		KfRig::RotateBone(R.Skel, R.Local, R.Bone(TEXT("pelvis")), QA(Fwd, 0.1 * FMath::Sin(CrawlPhase)));
		for (const double Side : { 1.0, -1.0 })
		{
			const bool bR = Side > 0;
			const double S = 0.5 + 0.5 * FMath::Sin(CrawlPhase + (bR ? 0.0 : PI)); // 1 = reaching out
			FVector3d Ud = Fwd * (0.35 + 0.65 * S) + Down * (0.75 - 0.45 * S) + ROut * (0.35 * Side);
			FVector3d Ld = Fwd * (0.2 + 0.8 * S) + Down * (0.9 - 0.6 * S);
			if (LungeTimer > 0) Ud = Ld = Fwd + Down * 0.1 + ROut * (0.12 * Side);
			KfRig::PointBone(R.Skel, R.Local, R.Bone(bR ? TEXT("upperarm_r") : TEXT("upperarm_l")), R.Bone(bR ? TEXT("lowerarm_r") : TEXT("lowerarm_l")), Ud.GetSafeNormal());
			KfRig::PointBone(R.Skel, R.Local, R.Bone(bR ? TEXT("lowerarm_r") : TEXT("lowerarm_l")), R.Bone(bR ? TEXT("hand_r") : TEXT("hand_l")), Ld.GetSafeNormal());
			const double Drag = 0.08 * FMath::Sin(CrawlPhase * 0.5 + Side);
			KfRig::PointBone(R.Skel, R.Local, R.Bone(bR ? TEXT("thigh_r") : TEXT("thigh_l")), R.Bone(bR ? TEXT("calf_r") : TEXT("calf_l")), (-Fwd + Down * 0.1 + ROut * (0.14 * Side + Drag)).GetSafeNormal());
			KfRig::PointBone(R.Skel, R.Local, R.Bone(bR ? TEXT("calf_r") : TEXT("calf_l")), R.Bone(bR ? TEXT("foot_r") : TEXT("foot_l")), (-Fwd + Down * 0.06).GetSafeNormal());
		}
		KfRig::PointBone(R.Skel, R.Local, R.Bone(TEXT("neck_01")), R.Bone(TEXT("head")), (Fwd * 0.75 - Down * 0.65).GetSafeNormal());
		KfRig::RotateBone(R.Skel, R.Local, R.Bone(TEXT("head")), QA(Fwd, 0.18 * FMath::Sin(Tm * 2.3)));
		R.Evaluate();
		return;
	}
	KfRig::RotateBone(R.Skel, R.Local, R.Bone(TEXT("spine_01")), QA(Right, 0.16 + 0.04 * FMath::Sin(WalkTime * 3.0)));
	KfRig::RotateBone(R.Skel, R.Local, R.Bone(TEXT("spine_03")), QA(Right, 0.14) * QA(Fwd, 0.06 * FMath::Sin(Tm * 0.9)));
	KfRig::RotateBone(R.Skel, R.Local, R.Bone(TEXT("neck_01")), QA(Right, -0.2));
	KfRig::RotateBone(R.Skel, R.Local, R.Bone(TEXT("head")), QA(Fwd, 0.22 + 0.1 * FMath::Sin(Tm * 2.3)) * QA(Right, 0.06 * FMath::Sin(Tm * 7.1)));
	if (Stagger > 0) KfRig::RotateBone(R.Skel, R.Local, R.Bone(TEXT("spine_01")), QA(Right, -0.5 * Stagger / 0.35));
	// which way is the right arm in this frame? (from the pose itself, no axis assumptions)
	R.Evaluate();
	const FVector3d Across = FVector3d(R.BonePos(R.Bone(TEXT("upperarm_r"))) - R.BonePos(R.Bone(TEXT("upperarm_l"))));
	const FVector3d ROut = Across.IsNearlyZero() ? Right : (FVector3d::DotProduct(Across, Right) >= 0 ? Right : -Right);
	if (Ta < 0 && ReactNow < 0.3f)
	{
		const double W = 0.12 * FMath::Sin(WalkTime * 2.0);
		for (const double Side : { 1.0, -1.0 })
		{
			const TCHAR* Ua = Side > 0 ? TEXT("upperarm_r") : TEXT("upperarm_l");
			const TCHAR* La = Side > 0 ? TEXT("lowerarm_r") : TEXT("lowerarm_l");
			const TCHAR* Ha = Side > 0 ? TEXT("hand_r") : TEXT("hand_l");
			KfRig::PointBone(R.Skel, R.Local, R.Bone(Ua), R.Bone(La), Fwd * 0.8 + ROut * (0.25 * Side) - Up * (0.45 + Side * W));
			KfRig::PointBone(R.Skel, R.Local, R.Bone(La), R.Bone(Ha), Fwd * 0.9 + ROut * (0.05 * Side) - Up * (0.15 - Side * W));
		}
	}
	if (bArmOutTest)
	{
		KfRig::PointBone(R.Skel, R.Local, R.Bone(TEXT("upperarm_r")), R.Bone(TEXT("lowerarm_r")), ROut);
		KfRig::PointBone(R.Skel, R.Local, R.Bone(TEXT("lowerarm_r")), R.Bone(TEXT("hand_r")), ROut);
		KfRig::PointBone(R.Skel, R.Local, R.Bone(TEXT("hand_r")), R.Bone(TEXT("middle_01_r")), ROut);
	}
	R.Evaluate();
}

void AKfHollow::RefreshCapabilities()
{
	bHasArms = Rig.OwnsBone(TEXT("lowerarm_l")) || Rig.OwnsBone(TEXT("lowerarm_r"));
	bHasLegs = Rig.OwnsBone(TEXT("foot_l")) && Rig.OwnsBone(TEXT("foot_r"));
	if (!bHasLegs && !bCrawl) StartCrawling();
	if (bCrawl) GetCharacterMovement()->MaxWalkSpeed = bHasArms ? 75.f : 28.f;
}

FVector AKfHollow::HeadWorld() const
{
	const int32 Head = Rig.Bone(TEXT("head"));
	if (Head >= 0 && Rig.OwnsBone(TEXT("head"))) return BodyTransform().TransformPosition(Rig.BonePos(Head));
	const FBox B = KfBounds();
	return B.IsValid ? FVector(B.GetCenter().X, B.GetCenter().Y, B.Max.Z) : GetActorLocation();
}

double AKfHollow::GpuPoseError() const
{
	const USkeletalMesh* M = bGpuBody ? Cast<USkeletalMesh>(Puppet->GetSkinnedAsset()) : nullptr;
	if (!M) return -1.0;
	const TArray<FTransform>& CS = Puppet->GetComponentSpaceTransforms();
	const TArray<FMatrix44f>& Inv = M->GetRefBasesInvMatrix();
	double Worst = 0;
	for (int32 Slot = 0; Slot < Rig.Binds.Num(); ++Slot)
	{
		const int32 B = Rig.Binds[Slot];
		if (!CS.IsValidIndex(B) || !Inv.IsValidIndex(B) || !Rig.Pal.IsValidIndex(Slot)) return 1e9;
		// a bind-space point a little off the bone's rest position
		FAff RestG; RestG.SetIdentity();
		Rig.InverseBinds[Slot].Invert(RestG);
		const FVector3d P = RestG.Point(FVector3d(7, -4, 5));
		const FVector Gpu = CS[B].TransformPosition(FVector(Inv[B].TransformPosition(FVector3f(P))));
		const FVector3d Cpu = Rig.Pal[Slot].Point(P);
		Worst = FMath::Max(Worst, FVector::Dist(Gpu, FVector(Cpu)));
	}
	return Worst;
}

void AKfHollow::StartCrawling()
{
	bCrawl = true;
	AttackTimer = 0;
	GetCapsuleComponent()->SetCapsuleSize(30.f, (float)KfCrawlHalfHeight); // it drops onto the floor
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->RotationRate = FRotator(0, 120, 0);
	Move->MaxWalkSpeed = bHasArms ? 75.f : 28.f;
}

void AKfHollow::Hurt(float Damage, const FVector& Impulse)
{
	if (bDead) return;
	Life->ApplyDamage(Damage);
	if (Life->IsDead()) Die(Impulse);   // (also when a lost limb used up the last of it)
}

float AKfHollow::GetHealth() const { return Life ? Life->GetHealth() : 0.f; }

bool AKfHollow::KfRayHit(const FVector& O, const FVector& D, double MaxDist, double& OutDist)
{
	if (bDead && !bRagdoll) return false;
	// whole body first: most rays miss most Hollows
	FBox B = KfBounds();
	if (B.IsValid && !FMath::LineBoxIntersection(B.ExpandBy(30.0), O, O + D * MaxDist, D * MaxDist)) return false;
	const FTransform Xf = BodyTransform();
	return Rig.RayHitPosed(FVector3d(Xf.InverseTransformPosition(O)), FVector3d(Xf.InverseTransformVectorNoScale(D)), MaxDist, OutDist);
}

FBox AKfHollow::KfBounds() const
{
	const USceneComponent* C = DrawnBody();
	return C ? C->Bounds.GetBox() : FBox(ForceInit);
}

bool AKfHollow::KfPrepareSlice(const FVector& WorldN, double WorldD, FKfSliceJob& Job)
{
	if (bBusy || (bDead && !bRagdoll) || !Rig.Mesh.IsValid()) return false;
	const FTransform Xf = BodyTransform();
	KfUtil::PlaneToLocal(Xf, WorldN, WorldD, Job.N, Job.D);
	Job.Mesh = Rig.Mesh;
	Job.Opts.InteriorOf = KfMat::InteriorTable();
	Job.Opts.AccessoryMaterials = KfMat::AccessoryList();
	Job.Opts.bHasSkin = true;
	FSkinOptions& Sk = Job.Opts.Skin;
	Sk.Palette = Rig.Pal;
	Sk.PrevPalette = Rig.PrevPal;
	Sk.Dt = FMath::Max(GetWorld()->GetDeltaSeconds(), 1e-3);
	Sk.AnchorBone = Rig.Bone(TEXT("pelvis"));
	// no topple rule: a Hollow that loses its legs keeps the pelvis piece and crawls (see RefreshCapabilities)
	Sk.Skeleton = Rig.Skel;
	Sk.Binds = Rig.Binds;
	Sk.InverseBinds = Rig.InverseBinds;
	Job.CutToWorld = FTransform(Xf.GetRotation(), Xf.GetLocation());
	Job.LinearVelocity = GetVelocity();
	bBusy = true;
	return true;
}

void AKfHollow::KfApplySlice(FKfSliceJob& Job)
{
	bBusy = false;
	if (!Job.bOk || (bDead && !bRagdoll)) return;
	AKfGameMode* GM = AKfGameMode::Get(this);
	if (!GM) return;
	if (bDead)
	{
		ApplyCorpseCut(Job);
		return;
	}
	// pieces appear where the body is now (the worker ran for a few milliseconds)
	const FTransform BodyNow = BodyTransform();
	const FTransform Xf(BodyNow.GetRotation(), BodyNow.GetLocation());
	const FVector V = GetVelocity();
	int32 Cut = 0;
	TArray<TPair<FVector, FVector>> Stumps;   // where each piece came off (world), and which way it went
	for (int32 i = 0; i < Job.Result.Fragments.Num(); ++i)
	{
		if (i == Job.Result.AnchorIndex) continue;
		const FFragment& Fr = Job.Result.Fragments[i];
		{
			// on the cut plane, level with the piece's centre
			const FVector3d C = Fr.Com, N = FVector3d(Job.N);
			const FVector OnPlane = Xf.TransformPosition(FVector(C - N * (FVector3d::DotProduct(N, C) - Job.D)));
			const FVector Out = Job.WorldN * (Fr.Side == POS ? 1.0 : -1.0);
			if (Stumps.Num() < 3) { KfBlood::Cut(this, OnPlane, Job.WorldN, 1.f, this); Stumps.Add({ OnPlane, Out }); }
		}
		const FVector Vel = Fr.bHasVelocity ? Xf.TransformVectorNoScale(FVector(Fr.Velocity)) : FVector::ZeroVector;
		const FVector Ang = Fr.bHasVelocity ? Xf.TransformVectorNoScale(FVector(Fr.AngularVelocity)) : FVector::ZeroVector;
		const FVector Push = Job.WorldN * (Fr.Side == POS ? 80.0 : -80.0);
		FVector Tumble = FVector::ZeroVector;
		if (Job.Result.AnchorIndex < 0 && Fr.Volume > 3000.0)
		{
			// the body lost its footing: tip it over instead of leaving it balanced on the stumps
			const FVector Side = Xf.GetRotation().GetRightVector() * (FMath::RandBool() ? 1.0 : -1.0);
			Tumble = (Side + Xf.GetRotation().GetForwardVector() * 0.3).GetSafeNormal() * 2.2;
		}
		if (AKfDebris* Piece = GM->SpawnPiece(Fr, Xf, V + Vel + Push, Ang + Tumble, true)) Piece->Tags.AddUnique(KfBlood::FleshTag);
		++Cut;
	}
	Limbs += Cut;
	GM->AddSevered(Cut);
	if (Job.Result.AnchorIndex < 0)
	{
		// nothing kept the pelvis (should not happen without a topple rule): nothing left to animate
		bDead = true;
		GM->AddKill();
		Destroy();
		return;
	}
	// what the cut took decides how much it hurts
	// the limbs it has, to tell which this cut took
	static const TPair<const TCHAR*, const TCHAR*> LimbBones[] = { { TEXT("head"), TEXT("head") }, { TEXT("lowerarm_l"), TEXT("arm_l") }, { TEXT("lowerarm_r"), TEXT("arm_r") }, { TEXT("foot_l"), TEXT("leg_l") }, { TEXT("foot_r"), TEXT("leg_r") } };
	bool bHad[UE_ARRAY_COUNT(LimbBones)];
	for (int32 i = 0; i < UE_ARRAY_COUNT(LimbBones); ++i) bHad[i] = Rig.OwnsBone(LimbBones[i].Key);
	FFragment& A = Job.Result.Fragments[Job.Result.AnchorIndex];
	TSharedPtr<FSlMesh, ESPMode::ThreadSafe> NewMesh = MakeShared<FSlMesh, ESPMode::ThreadSafe>(MoveTemp(A.Mesh));
	KF_PROF(AnchorRebuild);
	Rig.Set(NewMesh, A.Skeleton, A.Binds, A.InverseBinds);
	Rig.MapSource(KfMonster::Get().Skel);
	bIntact = false;
	// From now on the wounded body is a runtime skeletal mesh on the same poseable component, so the GPU
	// skins it and only the pose goes up each frame. -KfCpuBody (or a failed build) keeps the old path:
	// skinned on the CPU and re-uploaded to the procedural mesh every frame.
	static const bool bCpuOnly = FParse::Param(FCommandLine::Get(), TEXT("KfCpuBody"));
	USkeletalMesh* Gpu = bCpuOnly ? nullptr : KfGpuSkin::Build(this, KfMonster::Get().Mesh ? KfMonster::Get().Mesh->GetSkeleton() : nullptr, *NewMesh, Rig.Skel, Rig.Binds, [this](int32 Id) { return AKfGameMode::MaterialFor(this, Id); });
	bGpuBody = Gpu != nullptr;
	Animate(0.f);
	Rig.PrevPal = Rig.Pal;
	if (bGpuBody)
	{
		Puppet->EmptyOverrideMaterials();          // the intact body's material overrides do not fit the new sections
		Puppet->SetForcedLOD(0);
		Puppet->SetSkinnedAssetAndUpdate(Gpu, true);
		Puppet->SetVisibility(true);
		Body->SetVisibility(false);
		Body->ClearAllMeshSections();
		KfMonster::PushPose(Rig, Puppet);
	}
	else
	{
		Puppet->SetVisibility(false);
		Body->SetVisibility(true);
		Body->ClearAllMeshSections();
		Rig.SkinAndUpload(Body, true);
	}
	for (const TPair<FVector, FVector>& St : Stumps) AddBleed(St.Key, St.Value, 6);   // the rig is the new body now
	Stagger = 0.35f;
	if (const APawn* Pl = UGameplayStatics::GetPlayerPawn(this, 0)) React(GetActorLocation() - Pl->GetActorLocation(), 1.f);
	RefreshCapabilities();
	// what the cut took decides how much it hurts: each limb lost costs its share, and the cut itself a little
	for (int32 i = 0; i < UE_ARRAY_COUNT(LimbBones); ++i)
		if (bHad[i] && !Rig.OwnsBone(LimbBones[i].Key)) Life->LosePart(LimbBones[i].Value);
	Hurt(KfCutDamage, Job.WorldN * 150.0);
}

float AKfHollow::TakeDamage(float Damage, FDamageEvent const& Ev, AController* Inst, AActor* Causer)
{
	if (bDead)
	{
		// a corpse: the bullet shoves the limb it struck
		if (bRagdoll && Ragdoll && Ev.IsOfType(FPointDamageEvent::ClassID))
		{
			const FPointDamageEvent& P = static_cast<const FPointDamageEvent&>(Ev);
			const FVector At = P.HitInfo.bBlockingHit ? FVector(P.HitInfo.ImpactPoint) : PelvisWorld();
			const FName Bone = Ragdoll->FindClosestBone(At, nullptr, 0.f, true);
			const FVector Dir = P.ShotDirection.GetSafeNormal();
			KfBlood::Hit(this, At, Dir, 0.35f, this);
			Ragdoll->WakeAllRigidBodies();
			for (FBodyInstance* B : Ragdoll->Bodies)
				if (B && B->IsValidBodyInstance() && B->BodySetup.IsValid())
					B->SetLinearVelocity(Dir * (B->BodySetup->BoneName == Bone ? 750.0 : 80.0), true);   // the limb struck jerks, the rest twitches
			static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("KfRagdollLog"));
			if (bLog) UE_LOG(LogTemp, Display, TEXT("KFRAGDOLL %s shot in %s"), *GetName(), *Bone.ToString());
		}
		return 0.f;
	}
	if (Damage <= 0.f) return 0.f;
	FVector Dir = FVector::ZeroVector;
	if (Ev.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& P = static_cast<const FPointDamageEvent&>(Ev);
		Dir = P.ShotDirection;
		if (FVector::Dist(FVector(P.HitInfo.ImpactPoint), HeadWorld()) < 24.0 * Scale) Damage *= 3.f; // head shot
		KfBlood::Hit(this, P.HitInfo.bBlockingHit ? FVector(P.HitInfo.ImpactPoint) : ChestWorld(), Dir, FMath::Clamp(Damage / 25.f, 0.3f, 1.f), this);
	}
	else KfBlood::Hit(this, ChestWorld(), Causer ? (GetActorLocation() - Causer->GetActorLocation()) : -GetActorForwardVector(), FMath::Clamp(Damage / 25.f, 0.3f, 1.f), this);
	Stagger = FMath::Max(Stagger, 0.06f); // a flinch, not a knock-down
	React(Dir, 0.6f);
	Hurt(Damage, Dir * 350.0);
	return Damage;
}

void AKfHollow::KnockBack(const FVector& Velocity, float Damage)
{
	if (bDead)
	{
		if (bRagdoll && Ragdoll) { KfBlood::Hit(this, ChestWorld(), Velocity, 0.6f, this); Ragdoll->AddImpulseToAllBodiesBelow(Velocity * 0.5, Ragdoll->GetBoneName(0), true, true); Ragdoll->WakeAllRigidBodies(); }
		return;
	}
	KfBlood::Hit(this, ChestWorld(), Velocity, FMath::Clamp(Damage / 30.f, 0.4f, 1.f), this);   // struck by something thrown
	Stagger = 0.35f;
	AttackTimer = 0;
	React(Velocity, 1.f);
	LaunchCharacter(bCrawl ? Velocity * 0.4 : Velocity, true, true);
	Hurt(Damage, Velocity * 0.3);
}

void AKfHollow::React(const FVector& TravelDir, float Strength)
{
	if (bDead || bCrawl || !KfMonster::HasReacts()) return;
	if (ReactDir >= 0 && ReactT < 0.2f && Strength <= ReactW) return;   // still taking the last one
	FVector D = TravelDir.GetSafeNormal2D();
	if (D.IsNearlyZero()) D = -GetActorForwardVector();                  // unknown: from the front
	const double F = FVector::DotProduct(D, GetActorForwardVector()), Rt = FVector::DotProduct(D, GetActorRightVector());
	// travelling the way it faces = struck from behind; travelling to its right = struck on its left
	ReactDir = FMath::Abs(F) >= FMath::Abs(Rt) ? (F > 0 ? KfMonster::ReactBack : KfMonster::ReactFront)
		: (Rt > 0 ? KfMonster::ReactLeft : KfMonster::ReactRight);
	ReactT = 0;
	ReactLen = FMath::Max(0.1f, KfMonster::ReactLength(ReactDir));
	ReactW = FMath::Clamp(Strength, 0.f, 1.f);
}

void AKfHollow::Die(const FVector& Impulse)
{
	if (bDead) return;
	bDead = true;
	AKfGameMode* GM = AKfGameMode::Get(this);
	if (GM) GM->AddKill();
	DeathTime = GetWorld()->GetTimeSeconds();
	const FVector MoveV = GetVelocity();
	// stop where it stands: nothing moves, nothing collides, the last pose stays on screen
	GetCharacterMovement()->DisableMovement();
	SetActorEnableCollision(false);
	if (!GM || !Rig.Mesh.IsValid()) { Destroy(); return; }
	DeathVelocity = MoveV + Impulse;
	ReactDir = -1;
	AttackTimer = 0;
	// limp at once, knocked the way the blow went; the corpse stays sliceable (and grabbable)
	if (StartRagdoll(Impulse)) return;
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) S->UnregisterSliceable(this);
	const int32 ND = KfMonster::NumDeaths();
	if (!bCrawl && ND > 0)
	{
		// a death fall first: backwards when the blow pushed it back, forwards when it came from behind
		const double Along = FVector::DotProduct(Impulse.GetSafeNormal2D(), GetActorForwardVector());
		const int32 Want = Along < -0.3 ? -1 : Along > 0.3 ? 1 : 0;
		TArray<int32> Pick;
		for (int32 i = 0; i < ND; ++i) if (KfMonster::DeathFall(i) == Want) Pick.Add(i);
		if (Pick.Num() == 0) for (int32 i = 0; i < ND; ++i) Pick.Add(i);
		DeathIdx = Pick[FMath::RandRange(0, Pick.Num() - 1)];
		DeathLen = FMath::Min(KfMonster::DeathLength(DeathIdx), 2.5f);
		DeathFrom = Pose;
		DyingT = 0;
		bDying = true;
		DeathVelocity *= 0.25;                     // the fall has used up most of the push
		return;
	}
	StartBake();
}

bool AKfHollow::StartRagdoll(const FVector& Impulse)
{
	static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("KfNoRagdoll"));
	AKfGameMode* GM = AKfGameMode::Get(this);
	// the mesh on screen: the monster itself, or the runtime mesh of the wounded body (the CPU-skinned
	// fallback has no skeletal mesh to simulate)
	USkeletalMesh* M = bIntact ? KfMonster::Get().Mesh : (bGpuBody ? Cast<USkeletalMesh>(Puppet->GetSkinnedAsset()) : nullptr);
	if (bOff || !GM || !M || !KfMonster::PhysicsAsset() || !Rig.Mesh.IsValid()) return false;
	if (GM->ActiveRagdolls >= AKfGameMode::MaxRagdolls)
	{
		// too many corpses: the oldest one stiffens into a rigid piece to make room
		AKfHollow* Oldest = nullptr;
		for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It)
			if (*It != this && It->IsRagdoll() && (!Oldest || It->GetDeathTime() < Oldest->GetDeathTime())) Oldest = *It;
		if (!Oldest) return false;
		Oldest->RetireCorpse();
	}
	const FTransform Xf = BodyTransform();
	CorpseXf = FTransform(Xf.GetRotation(), Xf.GetLocation());
	// every body starts where the pose has its bone, moving with the Hollow, and the blow pushes the top of
	// the body hardest, so it topples the way it was struck
	double MinZ = DBL_MAX, MaxZ = -DBL_MAX;
	TMap<FName, FTransform> At;
	for (int32 b = 0; b < Rig.Skel.Num(); ++b)
	{
		const FTransform W = Rig.BoneTransform(b) * Xf;
		At.Add(Rig.Skel.Names[b], W);
		MinZ = FMath::Min(MinZ, W.GetLocation().Z); MaxZ = FMath::Max(MaxZ, W.GetLocation().Z);
	}
	const FVector Base = (DeathVelocity - Impulse).GetClampedToMaxSize(500.0);   // how it was moving
	const FVector Push = Impulse.GetClampedToMaxSize(600.0);
	TMap<FName, FVector> Vel;
	for (const TPair<FName, FTransform>& KV : At)
	{
		const double H = FMath::Clamp((KV.Value.GetLocation().Z - MinZ) / FMath::Max(1.0, MaxZ - MinZ), 0.0, 1.0);
		Vel.Add(KV.Key, Base + Push * (0.3 + 0.9 * H));
	}
	if (!MakeRagdoll(M, At, Vel)) return false;
	// the capsule stops colliding; the ragdoll's own bodies do (actor collision was off since death)
	// (in this order: turning the actor's collision back on restores the capsule's own from its profile)
	SetActorEnableCollision(true);
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	bRagdoll = true; bWasRagdoll = true;
	RagdollT = 0;
	bPalStill = false;
	++GM->ActiveRagdolls;
	// the rig keeps the death pose (in the same frame) until the bodies have posed the mesh
	return true;
}

bool AKfHollow::MakeRagdoll(USkeletalMesh* M, const TMap<FName, FTransform>& Xf, const TMap<FName, FVector>& Vel)
{
	UPhysicsAsset* PA = KfMonster::PhysicsAsset();
	if (!M || !PA) return false;
	USkeletalMeshComponent* R = NewObject<USkeletalMeshComponent>(this, NAME_None);
	R->SetSkinnedAssetAndUpdate(M, false);
	R->SetPhysicsAsset(PA, true);              // bodies of bones a cut took are skipped
	R->SetWorldTransform(CorpseXf);
	if (bIntact) for (int32 i = 0; i < Puppet->GetNumMaterials(); ++i) R->SetMaterial(i, Puppet->GetMaterial(i));
	R->SetForcedLOD(bIntact ? KfMonster::Get().SliceLOD + 1 : 1);
	R->SetCollisionProfileName(TEXT("Ragdoll"));
	R->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);     // you walk through the dead, they do not shove you
	R->SetCastShadow(true);
	R->SetVisibility(false);
	R->RegisterComponent();
	if (R->Bodies.Num() == 0) { R->DestroyComponent(); return false; }
	R->SetAllBodiesSimulatePhysics(true);
	R->SetSimulatePhysics(true);
	R->WakeAllRigidBodies();
	for (FBodyInstance* B : R->Bodies)
	{
		if (!B || !B->BodySetup.IsValid()) continue;
		// a little drag, so a corpse settles (and sleeps) instead of trembling for seconds
		B->LinearDamping = FMath::Max(B->LinearDamping, 0.15f);
		B->AngularDamping = FMath::Max(B->AngularDamping, 1.5f);
		B->UpdateDampingProperties();
		const FName Bone = B->BodySetup->BoneName;
		if (const FTransform* T = Xf.Find(Bone)) B->SetBodyTransform(*T, ETeleportType::TeleportPhysics);
		if (const FVector* V = Vel.Find(Bone)) B->SetLinearVelocity(*V, false);
	}
	Ragdoll = R;
	RagBone.SetNum(Rig.Skel.Num());
	for (int32 b = 0; b < Rig.Skel.Num(); ++b) RagBone[b] = R->GetBoneIndex(Rig.Skel.Names[b]);
	return true;
}

void AKfHollow::SyncRigFromRagdoll()
{
	if (!Ragdoll) return;
	// bodies -> the mesh's component-space pose -> the rig's globals, in the ragdoll's own frame
	CorpseXf = FTransform(Ragdoll->GetComponentQuat(), Ragdoll->GetComponentLocation());
	const TArray<FTransform>& CS = Ragdoll->GetComponentSpaceTransforms();
	Rig.PrevPal = Rig.Pal;
	for (int32 b = 0; b < Rig.Skel.Num() && b < RagBone.Num(); ++b)
	{
		if (!CS.IsValidIndex(RagBone[b])) continue;
		const FMatrix Mx = CS[RagBone[b]].ToMatrixNoScale();
		FAff& G = Rig.Globals[b];
		for (int32 r = 0; r < 4; ++r) for (int32 c = 0; c < 3; ++c) G.M[r * 3 + c] = Mx.M[r][c];
	}
	KfRig::Palette(Rig.Binds, Rig.InverseBinds, Rig.Globals, Rig.Pal);
	if (Rig.PrevPal.Num() != Rig.Pal.Num()) Rig.PrevPal = Rig.Pal;
}

void AKfHollow::EndRagdoll()
{
	if (!bRagdoll || !Ragdoll) return;
	SyncRigFromRagdoll();
	bRagdoll = false;
	if (AKfGameMode* GM = AKfGameMode::Get(this)) GM->ActiveRagdolls = FMath::Max(0, GM->ActiveRagdolls - 1);
	Ragdoll->PutAllRigidBodiesToSleep();       // hold still for the few frames the bake takes
	DeathVelocity = FVector::ZeroVector;
}

bool AKfHollow::KfCanRestoreWhole() const
{
	return !bBaking && (!bDead || bRagdoll) && !IsActorBeingDestroyed() && Rig.Mesh.IsValid();
}

AActor* AKfHollow::KfRestoreWhole()
{
	UWorld* W = GetWorld();
	if (!W || !KfCanRestoreWhole()) return nullptr;
	// standing where its pelvis is now (a crawler or a corpse lies somewhere else than its capsule)
	const FVector Pelvis = PelvisWorld();
	const AKfHollow* Def = GetDefault<AKfHollow>();
	const float Half = Def && Def->GetCapsuleComponent() ? Def->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() : 88.f;
	FVector At(Pelvis.X, Pelvis.Y, GetActorLocation().Z);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(KfHollowRestore), false, this);
	FHitResult Hit;
	if (W->LineTraceSingleByChannel(Hit, Pelvis + FVector(0, 0, 150), Pelvis - FVector(0, 0, 600), ECC_WorldStatic, Q)) At.Z = Hit.ImpactPoint.Z + Half + 2.0;
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AKfHollow* New = W->SpawnActor<AKfHollow>(GetClass(), At, FRotator(0.f, GetActorRotation().Yaw, 0.f), Sp);
	if (!New) return nullptr;
	Destroy();
	return New;
}

void AKfHollow::RetireCorpse()
{
	if (!bRagdoll) return;
	if (UKfSliceSubsystem* S = UKfSliceSubsystem::Get(this)) S->UnregisterSliceable(this);
	EndRagdoll();
	StartBake();
}

UPrimitiveComponent* AKfHollow::KfGrabBody(const FVector& Point, FName& OutBone)
{
	if (!bRagdoll || !Ragdoll || !Ragdoll->IsVisible()) return nullptr;
	OutBone = Ragdoll->FindClosestBone(Point, nullptr, 0.f, true);
	return OutBone.IsNone() ? nullptr : Ragdoll.Get();
}

void AKfHollow::ApplyCorpseCut(FKfSliceJob& Job)
{
	// a corpse cut apart: the pieces that lost the pelvis fly off as rigid debris; the rest is rebuilt
	// (trimmed skeleton, new GPU mesh) and goes on as a ragdoll from where every body was
	AKfGameMode* GM = AKfGameMode::Get(this);
	const FTransform Xf = CorpseXf;
	int32 Cut = 0;
	TArray<TPair<FVector, FVector>> Stumps;
	for (int32 i = 0; i < Job.Result.Fragments.Num(); ++i)
	{
		if (i == Job.Result.AnchorIndex) continue;
		const FFragment& Fr = Job.Result.Fragments[i];
		const FVector3d C = Fr.Com, N = FVector3d(Job.N);
		const FVector OnPlane = Xf.TransformPosition(FVector(C - N * (FVector3d::DotProduct(N, C) - Job.D)));
		if (Stumps.Num() < 3) { KfBlood::Cut(this, OnPlane, Job.WorldN, 0.8f, this); Stumps.Add({ OnPlane, Job.WorldN * (Fr.Side == POS ? 1.0 : -1.0) }); }
		const FVector Vel = Fr.bHasVelocity ? Xf.TransformVectorNoScale(FVector(Fr.Velocity)) : FVector::ZeroVector;
		const FVector Ang = Fr.bHasVelocity ? Xf.TransformVectorNoScale(FVector(Fr.AngularVelocity)) : FVector::ZeroVector;
		if (AKfDebris* Piece = GM->SpawnPiece(Fr, Xf, Vel + Job.WorldN * (Fr.Side == POS ? 60.0 : -60.0), Ang, true)) Piece->Tags.AddUnique(KfBlood::FleshTag);
		++Cut;
	}
	Limbs += Cut;
	GM->AddSevered(Cut);
	if (Job.Result.AnchorIndex < 0 || !Ragdoll) { Destroy(); return; }
	// where every body is, and how it moves, before the old ragdoll goes
	TMap<FName, FTransform> At;
	TMap<FName, FVector> Vel;
	for (FBodyInstance* B : Ragdoll->Bodies)
		if (B && B->IsValidBodyInstance() && B->BodySetup.IsValid())
		{
			At.Add(B->BodySetup->BoneName, B->GetUnrealWorldTransform());
			Vel.Add(B->BodySetup->BoneName, B->GetUnrealWorldVelocity());
		}
	const TArray<FTransform> OldCS = Ragdoll->GetComponentSpaceTransforms();
	USkeletalMeshComponent* Old = Ragdoll;
	FFragment& A = Job.Result.Fragments[Job.Result.AnchorIndex];
	TSharedPtr<FSlMesh, ESPMode::ThreadSafe> NewMesh = MakeShared<FSlMesh, ESPMode::ThreadSafe>(MoveTemp(A.Mesh));
	Rig.Set(NewMesh, A.Skeleton, A.Binds, A.InverseBinds);
	Rig.MapSource(KfMonster::Get().Skel);
	// the rig keeps the corpse's pose (the bake below, if it comes to that, needs it)
	for (int32 b = 0; b < Rig.Skel.Num(); ++b)
	{
		const int32 I = Old->GetBoneIndex(Rig.Skel.Names[b]);
		if (!OldCS.IsValidIndex(I)) continue;
		const FMatrix Mx = OldCS[I].ToMatrixNoScale();
		for (int32 r = 0; r < 4; ++r) for (int32 c = 0; c < 3; ++c) Rig.Globals[b].M[r * 3 + c] = Mx.M[r][c];
	}
	KfRig::Palette(Rig.Binds, Rig.InverseBinds, Rig.Globals, Rig.Pal);
	Rig.PrevPal = Rig.Pal;
	Bleeds.Reset();                                    // bone indices of the old skeleton
	for (const TPair<FVector, FVector>& St : Stumps) AddBleed(St.Key, St.Value, 4);   // the dead bleed less
	bIntact = false;
	USkeletalMesh* Gpu = KfGpuSkin::Build(this, KfMonster::Get().Mesh ? KfMonster::Get().Mesh->GetSkeleton() : nullptr, *NewMesh, Rig.Skel, Rig.Binds, [this](int32 Id) { return AKfGameMode::MaterialFor(this, Id); });
	if (Gpu)
	{
		bGpuBody = true;
		Puppet->EmptyOverrideMaterials();
		Puppet->SetSkinnedAssetAndUpdate(Gpu, true);   // hidden; kept in step with the rig
		if (OldRagdoll) OldRagdoll->DestroyComponent();
		OldRagdoll = Old;                              // stays on screen until the new one has posed
		if (MakeRagdoll(Gpu, At, Vel)) { bPalStill = false; return; }
		OldRagdoll = nullptr;
	}
	// no ragdoll for what is left: it becomes a rigid piece where it lies
	Ragdoll = Old;
	RagBone.SetNum(Rig.Skel.Num());
	for (int32 b = 0; b < Rig.Skel.Num(); ++b) RagBone[b] = Old->GetBoneIndex(Rig.Skel.Names[b]);
	RetireCorpse();
}

void AKfHollow::StartBake()
{
	AKfGameMode* GM = AKfGameMode::Get(this);
	if (!GM || !Rig.Mesh.IsValid()) { Destroy(); return; }
	// The remaining body collapses as one rigid piece baked in its current pose. Skinning it and
	// building its hull and mass took up to ~30 ms, so it runs on a worker; Tick spawns the piece.
	TSharedPtr<FSlMesh, ESPMode::ThreadSafe> Shape = Rig.Mesh;  // shared, never modified
	TArray<FAff> Pal = Rig.Pal;
	bBaking = true;
	BakeTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Shape, Pal]() -> TSharedPtr<FFragment, ESPMode::ThreadSafe>
	{
		FSlMesh Posed;
		Posed.VertexCount = Shape->VertexCount;
		for (int32 a = 0; a < A_Count; ++a) Posed.A[a] = Shape->A[a];
		SkinAttributes(*Shape, Pal, Posed.A[A_Pos], Posed.A[A_Nrm], Posed.A[A_Tan]);
		Posed.Indices = Shape->Indices;
		Posed.TriMaterial = Shape->TriMaterial;
		return MakeShared<FFragment, ESPMode::ThreadSafe>(MakeRigidFragment(MoveTemp(Posed)));
	});
}

void AKfHollow::FinishDeath()
{
	bBaking = false;
	KF_PROF(DieBake);
	AKfGameMode* GM = AKfGameMode::Get(this);
	TSharedPtr<FFragment, ESPMode::ThreadSafe> Fr = BakeTask.GetResult();
	if (GM && Fr.IsValid())
	{
		const FTransform BodyNow = BodyTransform();
		const FTransform Xf(BodyNow.GetRotation(), BodyNow.GetLocation());
		const FVector Spin = bWasRagdoll ? FVector::ZeroVector : FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0);
		if (AKfDebris* Piece = GM->SpawnPiece(*Fr, Xf, DeathVelocity, Spin, false)) Piece->Tags.AddUnique(KfBlood::FleshTag);
	}
	Destroy();
}
