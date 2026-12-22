// Kerfline - player character (Wraith), Kerf Cutter (his rifle), sword, animation.
#include "KfPlayer.h"
#include "KfComic.h"
#include "KfBlood.h"
#include "KfPin.h"
#include "KfView.h"
#include "KfProfile.h"
#include "KfGameMode.h"
#include "KfSliceSubsystem.h"
#include "KfMeshes.h"
#include "KfCutterComponent.h"
#include "KfGrabComponent.h"
#include "KfSwordWeapon.h"
#include "KfManny.h"
#include "KfDebris.h"
#include "KfHollow.h"
#include "NiagaraSystem.h"
#include "Misc/PackageName.h"
#include "Sound/SoundBase.h"
#include "Components/PoseableMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "KfHealthComponent.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundWaveProcedural.h"
#include "UnrealClient.h"

using namespace Kf;

static constexpr double KfPlayerHalfHeight = 92.0;

namespace
{
	FQuat4d QA(const FVector3d& Axis, double A) { return FQuat4d(Axis.GetSafeNormal(), A); }

	void UploadStatic(UProceduralMeshComponent* C, const FSlMesh& M)
	{
		FKfSections S;
		S.Build(M);
		S.Upload(C, M, true);
	}
}

AKfPlayer::AKfPlayer()
{
	PrimaryActorTick.bCanEverTick = true;
	GetCapsuleComponent()->InitCapsuleSize(34.f, (float)KfPlayerHalfHeight);
	GetMesh()->SetVisibility(false);
	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = false;
	Move->MaxWalkSpeed = 380.f;
	Move->JumpZVelocity = 430.f;
	Move->AirControl = 0.3f;

	Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));
	Arm->SetupAttachment(GetCapsuleComponent());
	Arm->SetRelativeLocation(FVector(0, 0, 55));
	Arm->TargetArmLength = 290.f;
	Arm->SocketOffset = FVector(0, 60, 25);
	Arm->bUsePawnControlRotation = true;
	Arm->bEnableCameraLag = true;
	Arm->CameraLagSpeed = 16.f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
	Camera->FieldOfView = 80.f;

	// turned to face the actor's +X in BeginPlay (the mesh's own facing is measured when it loads)
	Body = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(GetCapsuleComponent());
	Body->SetRelativeLocationAndRotation(FVector(0, 0, -KfPlayerHalfHeight), FRotator(0, -90, 0));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	CutterMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Cutter"));
	CutterMesh->SetupAttachment(Body);
	CutterMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SwordMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Sword"));
	SwordMesh->SetupAttachment(Body);
	SwordMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StandIn = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("StandIn"));
	StandIn->SetupAttachment(GetCapsuleComponent());
	StandIn->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StandIn->SetVisibility(false);

	// the tools come from the Kerf Slicer plugin: the demo only turns them on and off per weapon slot,
	// supplies the Wraith rifle's muzzle and reacts to their events
	Cutter = CreateDefaultSubobject<UKfCutterComponent>(TEXT("KerfCutter"));
	Cutter->Slot = 1;
	Rifle = CreateDefaultSubobject<UKfRifleComponent>(TEXT("AssaultRifle"));
	Rifle->Slot = 1;   // same slot: one gun, two modes (1 again or B swaps them)
	SwordWeapon = CreateDefaultSubobject<UKfSwordWeapon>(TEXT("SwordWeapon"));
	SwordWeapon->Slot = 2;
	Grabber = CreateDefaultSubobject<UKfGrabComponent>(TEXT("KineticGrab"));
	Rewind = CreateDefaultSubobject<UKfRewindComponent>(TEXT("Rewind"));
	Weapons = CreateDefaultSubobject<UKfWeaponManagerComponent>(TEXT("WeaponManager"));
	Life = CreateDefaultSubobject<UKfHealthComponent>(TEXT("Health"));
	Life->MaxHealth = 100.f;
	Life->bApplyActorDamage = false;   // the Hollows' blows come in through Take Hit
	Life->bRegenerate = true;
	Life->RegenDelay = 4.f;
	Life->RegenPerSecond = 3.f;

	Lamp = CreateDefaultSubobject<UPointLightComponent>(TEXT("ShoulderLamp"));
	Lamp->SetupAttachment(GetCapsuleComponent());
	Lamp->SetRelativeLocation(FVector(70, 22, 150 - KfPlayerHalfHeight));
	Lamp->SetIntensityUnits(ELightUnits::Lumens);
	Lamp->SetIntensity(1200.f);
	Lamp->SetAttenuationRadius(1100.f);
	Lamp->SetLightColor(FLinearColor(1.0f, 0.85f, 0.65f));
	Lamp->SetCastShadows(false);
}

void AKfPlayer::BeginPlay()
{
	Super::BeginPlay();
	SetupJetpack();
	// Wraith, his rifle is the Kerf Cutter; without his asset pack (or with -KfOpenBody) the open character
	// that ships with the repository carries a built cutter, else Manny
	const bool bOpen = KfOpenMan::IsAvailable() && (KfOpenMan::IsForced() || !KfWraith::Get().bValid) && KfOpenMan::Get().bValid;
	const KfAnim::FData& W = KfWraith::Get();
	if (W.bValid && !bOpen)
	{
		Char = &W; bRifle = true;
		KfWraith::Swings();                      // the sword strikes are measured once, at the start
		using namespace KfWraith;
		GunIdle = Idle; GunJog[0] = JogF; GunJog[1] = JogB; GunJog[2] = JogL; GunJog[3] = JogR;
		RelaxIdle = KfWraith::RelaxIdle; RelaxJog[0] = RelaxJogF; RelaxJog[1] = RelaxJogB; RelaxJog[2] = RelaxJogL; RelaxJog[3] = RelaxJogR;
	}
	else if (bOpen)
	{
		Char = &KfOpenMan::Get(); bRifle = false;
		using namespace KfOpenMan;
		GunIdle = KfOpenMan::GunIdle; GunJog[0] = GunRun; GunJog[1] = GunRunBack; GunJog[2] = GunStrafeL; GunJog[3] = GunStrafeR;
		RelaxIdle = Idle; RelaxJog[0] = Run; RelaxJog[1] = RunBack; RelaxJog[2] = StrafeL; RelaxJog[3] = StrafeR;
	}
	else if (!KfManny::Get().bValid)
	{
		// no character at all (the open character's folder removed, no packs): a code-built figure holding the
		// code-built cutter, unanimated, so the slicing can still be tried
		Char = nullptr; bRifle = false;
		UploadStatic(StandIn, KfMesh::MakeHumanoid(KfMesh::EHumanoid::Engineer).Mesh);
		StandIn->SetRelativeLocation(FVector(0, 0, -KfPlayerHalfHeight));
		StandIn->SetVisibility(true);
		for (UProceduralMeshComponent* M : { CutterMesh.Get(), SwordMesh.Get() })
		{
			M->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::KeepRelativeTransform);
			M->SetRelativeLocationAndRotation(FVector(28, 26, 22), FRotator::ZeroRotator);
		}
		UploadStatic(CutterMesh, KfMesh::MakeKerfCutter());
		UploadStatic(SwordMesh, KfMesh::MakeSword());
		SwordMesh->SetVisibility(false);
		LastAction = TEXT("No character found (the open character, Wraith or Manny): you are a stand-in figure. See README.md");
	}
	else
	{
		Char = &KfManny::Get(); bRifle = false;
		using namespace KfManny;
		GunIdle = PistolIdle; GunJog[0] = PistolJogF; GunJog[1] = PistolJogB; GunJog[2] = PistolJogL; GunJog[3] = PistolJogR;
		RelaxIdle = Idle; RelaxJog[0] = JogF; RelaxJog[1] = JogB; RelaxJog[2] = JogL; RelaxJog[3] = JogR;
	}
	if (Char) {
	const KfAnim::FData& D = *Char;
	KfAnim::SetupPuppet(D, Body, -1);
	Body->SetRelativeLocationAndRotation(FVector(0, 0, -KfPlayerHalfHeight), KfAnim::FaceForward(D));
	Rig.Set(nullptr, D.Skel, D.Binds, D.InverseBinds);
	Rig.MapSource(D.Skel);
	// the torso turns at the top three spine bones (Manny spine_03..05, Paragon spine_01..03)
	Spine.Reset();
	for (int32 i = 1; i <= 6; ++i) { const int32 B = Rig.Bone(*FString::Printf(TEXT("spine_%02d"), i)); if (B >= 0) Spine.Add(B); }
	while (Spine.Num() > 3) Spine.RemoveAt(0);
	Animate(0.f);
	KfAnim::PushPose(Rig, Body);
	if (!bRifle) UploadStatic(CutterMesh, KfMesh::MakeKerfCutter());
	UploadStatic(SwordMesh, KfMesh::MakeSword());
	SwordMesh->SetVisibility(false);
	}

	// Kerf Cutter: pose the gun before a shot (from the hip the arm swings up first, so the beam leaves
	// the gun where it is drawn), and the beam starts at the rifle's muzzle
	if (!Cutter->Settings && !Cutter->Tuning.Beam.Material) Cutter->Tuning.Beam.Material = AKfGameMode::MaterialFor(this, KfMat::Beam);
	Cutter->PreFire = [this]() { Animate(0.f); AttachWeapons(); };
	Cutter->MuzzleProvider = [this]() { return MuzzleWorld(); };
	Cutter->OnFired.AddDynamic(this, &AKfPlayer::HandleCutterFired);
	// the assault rifle is the same gun: same pose before a shot, same muzzle
	Rifle->PreFire = Cutter->PreFire;
	Rifle->MuzzleProvider = Cutter->MuzzleProvider;
	Rifle->OnShot.AddDynamic(this, &AKfPlayer::HandleRifleShot);
	// the gravity pull streams into the free (left) hand
	Grabber->StreamTarget = [this]()
	{
		const int32 Hand = Rig.Bone(TEXT("hand_l"));
		return Hand >= 0 ? Body->GetComponentTransform().TransformPosition(Rig.BonePos(Hand)) : GetActorLocation() + FVector(0, 0, 40);
	};
	LoadEffects();
	Grabber->OnThrownImpact.AddDynamic(this, &AKfPlayer::HandleThrownImpact);
	Grabber->OnGrabbed.AddDynamic(this, &AKfPlayer::HandleGrab);
	Grabber->OnReleased.AddDynamic(this, &AKfPlayer::HandleGrab);
	Weapons->OnWeaponChanged.AddDynamic(this, &AKfPlayer::HandleWeaponChanged);
	Weapons->OnMelee.AddDynamic(this, &AKfPlayer::HandleMelee);
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->bShowMouseCursor = false;
	}
}

void AKfPlayer::Tick(float Dt)
{
	KF_PROF(PlayerTick);
	Super::Tick(Dt);
	HurtFlash = FMath::Max(0.f, HurtFlash - Dt * 1.5f);
	if (!IsDead())
	{
		HandleInput(Dt);
		UpdateWeapons(Dt);
	}
	UpdateJetpack(Cast<APlayerController>(GetController()), Dt);
	// the rewind (hold G) polls its own key: not while down or while the weapon wheel is open
	Rewind->bHandleInput = !IsDead() && !Weapons->IsWeaponWheelOpen();
	if (!Rewind->bHandleInput && Rewind->IsHeld()) Rewind->EndRewind();
	if (IsDead()) if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (Weapons->bHandleInput) { Weapons->bHandleInput = false; Weapons->CancelWeaponWheel(); Grabber->Drop(); Cutter->ReleaseSpin(); Rifle->StopFiring(); } // no weapons while down
		if (PC->WasInputKeyJustPressed(EKeys::Enter)) UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
		if (PC->WasInputKeyJustPressed(EKeys::Escape)) PC->ConsoleCommand(TEXT("quit"));
	}
	bAiming = (Weapon == EKfWeapon::Cutter && Cutter->IsAiming()) || (Weapon == EKfWeapon::Rifle && Rifle->IsAiming());
	if (Weapon != EKfWeapon::Sword) CachedAim = AimPoint(CachedCamLoc, CachedCamDir);
	Recoil = FMath::Max(0.f, Recoil - Dt * 5.f);
	Animate(Dt);
	{ KF_PROF(Upload); KfAnim::PushPose(Rig, Body); }

	AttachWeapons();
	const int32 Shown = SwordShown() ? 1 : 0;
	if (ShownWeapon != Shown && bRifle)
	{
		// the rifle is part of Wraith's mesh: hide its sections while he holds the sword
		KfAnim::ShowSlot(Body, KfWraith::GunSlot(), Shown == 0);
	}
	ShownWeapon = Shown;
	CutterMesh->SetVisibility(Shown == 0 && !bRifle);
	SwordMesh->SetVisibility(Shown == 1);
	Arm->TargetArmLength = FMath::FInterpTo(Arm->TargetArmLength, bAiming ? 170.f : 290.f, Dt, 10.f);
	Camera->FieldOfView = FMath::FInterpTo(Camera->FieldOfView, bAiming ? 62.f : 80.f, Dt, 10.f);
}

void AKfPlayer::AttachWeapons()
{
	// weapons ride the right palm (between the wrist and the middle knuckle)
	const int32 Hand = Rig.Bone(TEXT("hand_r")), Fore = Rig.Bone(TEXT("lowerarm_r")), Knuckle = Rig.Bone(TEXT("middle_01_r"));
	if (Hand < 0 || Fore < 0) return;
	const FVector HandPos = Rig.BonePos(Hand), ForePos = Rig.BonePos(Fore);
	const FVector ArmDir = (HandPos - ForePos).GetSafeNormal();
	// no finger bones (the open character): the palm is a hand's breadth on from the wrist
	const FVector Palm = Knuckle >= 0 ? FMath::Lerp(HandPos, Rig.BonePos(Knuckle), 0.55) : HandPos + ArmDir * 7.0;
	const FTransform BodyXf = Body->GetComponentTransform();
	if (!SwordShown())
	{
		if (bRifle) return; // the rifle is in his hands already
		const FVector Aim = CachedAim.IsZero() ? BodyXf.TransformPosition(Palm) + GetActorForwardVector() * 1000.0 : CachedAim;
		FVector X = BodyXf.InverseTransformVectorNoScale((Aim - BodyXf.TransformPosition(Palm)).GetSafeNormal());
		if (X.IsNearlyZero()) X = BodyXf.InverseTransformVectorNoScale(GetActorForwardVector());
		const FVector Y = BodyXf.InverseTransformVectorNoScale(FanAxisWorld());
		CutterMesh->SetRelativeLocationAndRotation(Palm, FRotationMatrix::MakeFromXY(X, Y).Rotator());
	}
	else
	{
		FVector X = ArmDir, Z = BodyXf.InverseTransformVectorNoScale(FVector::UpVector);
		if (SwingT >= 0 && SwingIdx >= 0 && !BladeMove.IsNearlyZero() && FMath::Abs(FVector::DotProduct(BladeMove, X)) < 0.95)
			Z = BladeMove;                                   // the edge leads the hand through the strike
		else if (SwingT >= 0)
		{
			const double A = FMath::Lerp(-1.5, 1.5, FMath::SmoothStep(0.0, 1.0, (double)SwingT));
			const FVector Move = -SwingForward * FMath::Sin(A) + SwingDir * FMath::Cos(A);
			Z = BodyXf.InverseTransformVectorNoScale(Move);
		}
		SwordMesh->SetRelativeLocationAndRotation(Palm, FRotationMatrix::MakeFromXZ(X, Z).Rotator());
	}
}

namespace
{
	// the jetpack's hiss: a second of rushing noise (a low rumble, a mid roar, a little hiss on top) that
	// loops without a seam
	TArray<int16> RenderJetNoise()
	{
		const int32 Rate = 48000, N = Rate, C = Rate / 10;
		TArray<float> Raw;
		Raw.SetNumUninitialized(N + C);
		FRandomStream R(7);
		float Lp = 0, Lp2 = 0, Br = 0;
		for (int32 i = 0; i < N + C; ++i)
		{
			const float Wn = R.FRandRange(-1.f, 1.f);
			Lp += (Wn - Lp) * 0.16f;
			Lp2 += (Lp - Lp2) * 0.3f;
			Br = (Br + Wn * 0.03f) * 0.996f;
			const float Flutter = 1.f + 0.12f * FMath::Sin(i * UE_TWO_PI * 23.f / Rate);
			Raw[i] = (Lp2 * 0.9f + Br * 1.6f + (Wn - Lp) * 0.06f) * Flutter;
		}
		float Peak = 0.001f;
		TArray<float> Out;
		Out.SetNumUninitialized(N);
		for (int32 i = 0; i < N; ++i)
		{
			const float T = i < C ? float(i) / C : 1.f;
			Out[i] = i < C ? Raw[i] * T + Raw[N + i] * (1.f - T) : Raw[i];
			Peak = FMath::Max(Peak, FMath::Abs(Out[i]));
		}
		TArray<int16> Pcm;
		Pcm.SetNumUninitialized(N);
		for (int32 i = 0; i < N; ++i) Pcm[i] = (int16)FMath::Clamp(Out[i] / Peak * 0.7f * 32767.f, -32767.f, 32767.f);
		return Pcm;
	}
}

void AKfPlayer::SetupJetpack()
{
	// two blue flames under the discs on the suit's back, a light that flickers with them, and the hiss
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	UMaterialInstanceDynamic* Mid = Glow ? UMaterialInstanceDynamic::Create(Glow, this) : nullptr;
	if (Mid) Mid->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.38f, 1.6f));
	for (int32 i = 0; i < 2 && Cone; ++i)
	{
		USceneComponent* Nozzle = NewObject<USceneComponent>(this);
		Nozzle->SetupAttachment(GetCapsuleComponent());
		Nozzle->SetRelativeLocation(FVector(-26.0, i ? 9.0 : -9.0, 40.0));
		Nozzle->SetRelativeRotation(FRotator(-12.0, 0, 0));    // leaning back a little
		Nozzle->RegisterComponent();
		UStaticMeshComponent* F = NewObject<UStaticMeshComponent>(this);
		F->SetStaticMesh(Cone);
		if (Mid) F->SetMaterial(0, Mid);
		F->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		F->SetCastShadow(false);
		F->SetCanEverAffectNavigation(false);
		F->SetupAttachment(Nozzle);
		F->SetRelativeRotation(FRotator(180.0, 0, 0));          // the point downwards
		F->SetVisibility(false);
		F->RegisterComponent();
		JetFlames.Add(F);
	}
	JetLight = NewObject<UPointLightComponent>(this);
	JetLight->SetupAttachment(GetCapsuleComponent());
	JetLight->SetRelativeLocation(FVector(-70.0, 0, -30.0));   // behind and under, off the suit
	JetLight->SetIntensityUnits(ELightUnits::Lumens);
	JetLight->SetIntensity(0.f);
	JetLight->SetLightColor(FLinearColor(0.45f, 0.72f, 1.f));
	JetLight->SetAttenuationRadius(350.f);
	JetLight->SetCastShadows(false);
	JetLight->SetVisibility(false);
	JetLight->RegisterComponent();

	static TSharedPtr<TArray<int16>, ESPMode::ThreadSafe> Noise;
	if (!Noise.IsValid()) Noise = MakeShared<TArray<int16>, ESPMode::ThreadSafe>(RenderJetNoise());
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
	Wave->SetSampleRate(48000);
	Wave->NumChannels = 1;
	Wave->Duration = INDEFINITELY_LOOPING_DURATION;
	Wave->SoundGroup = SOUNDGROUP_Default;
	Wave->bLooping = false;
	TSharedPtr<TArray<int16>, ESPMode::ThreadSafe> Pcm = Noise;
	Wave->OnSoundWaveProceduralUnderflow = FOnSoundWaveProceduralUnderflow::CreateLambda([Pcm](USoundWaveProcedural* W, int32)
	{
		W->QueueAudio(reinterpret_cast<const uint8*>(Pcm->GetData()), Pcm->Num() * sizeof(int16));   // the loop, again
	});
	JetAudio = NewObject<UAudioComponent>(this);
	JetAudio->SetupAttachment(GetCapsuleComponent());
	JetAudio->bAutoActivate = false;
	JetAudio->bAllowSpatialization = false;
	JetAudio->SetSound(Wave);
	JetAudio->RegisterComponent();
}

void AKfPlayer::KfJetDemo()
{
	if (AKfGameMode* GM = GetWorld()->GetAuthGameMode<AKfGameMode>(); GM && GM->IsLeaving()) { AKfGameMode::PendingExec = TEXT("KfJetDemo"); return; }
	Jump();
	JetDemoT = 0.f;
}

void AKfPlayer::UpdateJetpack(APlayerController* PC, float Dt)
{
	UCharacterMovementComponent* Mv = GetCharacterMovement();
	if (!Mv) return;
	bool bDown = PC && !IsDead() && PC->IsInputKeyDown(EKeys::SpaceBar) && !Weapons->IsWeaponWheelOpen();
	if (JetDemoT >= 0.f)
	{
		// KfJetDemo: as if Space were held from the jump on, with a shot at full thrust and one after
		const float T0 = JetDemoT;
		JetDemoT += Dt;
		bDown = JetDemoT < 2.5f;
		if (T0 < 1.2f && JetDemoT >= 1.2f) FScreenshotRequest::RequestScreenshot(TEXT("Kerfline_Jet_1_flying.png"), false, false);
		if (T0 < 2.4f && JetDemoT >= 2.4f) FScreenshotRequest::RequestScreenshot(TEXT("Kerfline_Jet_2_high.png"), false, false);
		if (T0 < 3.2f && JetDemoT >= 3.2f) FScreenshotRequest::RequestScreenshot(TEXT("Kerfline_Jet_3_falling.png"), false, false);
		if (JetDemoT > 6.f) { UE_LOG(LogTemp, Display, TEXT("KFJET demo done: fuel %.2f, at %s"), JetFuel, *GetActorLocation().ToCompactString()); JetDemoT = -1.f; }
		if (bDown && FMath::FloorToInt(T0 * 4) != FMath::FloorToInt(JetDemoT * 4))
			UE_LOG(LogTemp, Display, TEXT("KFJET t %.2f jetting %d fuel %.2f z %.0f vz %.0f"), JetDemoT, bJetting ? 1 : 0, JetFuel, GetActorLocation().Z, Mv->Velocity.Z);
	}
	const bool bAir = Mv->IsFalling();
	if (PC && PC->WasInputKeyJustPressed(EKeys::SpaceBar)) { JetHeld = 0.f; bJetArmed = bAir; }   // pressed in the air: at once
	JetHeld = bDown ? JetHeld + Dt : 0.f;
	if (bDown && JetHeld > 0.25f) bJetArmed = true;                                               // held on after a jump
	if (!bDown) bJetArmed = false;
	bJetting = bJetArmed && bDown && bAir && JetFuel > 0.f;
	if (bJetting)
	{
		// against gravity: hard enough to stop a fall in a moment, then a steady climb up to JetMaxRise
		const float G = FMath::Abs(Mv->GetGravityZ());
		const float Vz = Mv->Velocity.Z;
		const float A = Vz < 0.f ? G * 2.8f : (Vz < JetMaxRise ? G * 1.6f : G);
		const float Step = Dt;
		// never past the climb speed once gravity takes its share this frame (even across a long frame)
		Mv->Velocity.Z = FMath::Min(Vz + A * Step, FMath::Max(Vz, JetMaxRise + G * Step));
		Mv->AirControl = 0.85f;                                   // steer freely while flying
		Mv->MaxWalkSpeed = FMath::Max(Mv->MaxWalkSpeed, 650.f);
		JetFuel = FMath::Max(0.f, JetFuel - Dt / JetSeconds);
		if (JetFuel <= 0.f) LastAction = TEXT("Jetpack empty: it refills on the ground");
	}
	else Mv->AirControl = 0.3f;
	JetGround = bAir ? 0.f : JetGround + Dt;
	if (JetGround > 0.4f) JetFuel = FMath::Min(1.f, JetFuel + Dt / JetRefillSeconds);

	// flames, light and sound follow the thrust (quick to light, a little slower to die)
	JetLevel = FMath::FInterpTo(JetLevel, bJetting ? 1.f : 0.f, Dt, bJetting ? 20.f : 9.f);
	JetFxT += Dt;
	const bool bShow = JetLevel > 0.02f;
	for (int32 i = 0; i < JetFlames.Num(); ++i)
	{
		UStaticMeshComponent* F = JetFlames[i];
		if (!F) continue;
		F->SetVisibility(bShow);
		if (!bShow) continue;
		const float Fl = 0.85f + 0.15f * FMath::Sin(JetFxT * 55.f + i * 2.1f) + 0.12f * FMath::FRand();
		const float Len = 0.34f * JetLevel * Fl, Wd = 0.045f + 0.015f * JetLevel;
		F->SetRelativeScale3D(FVector(Wd, Wd, Len));
		F->SetRelativeLocation(FVector(0, 0, -50.0 * Len));       // the base stays at the nozzle as it grows
	}
	if (JetLight)
	{
		JetLight->SetVisibility(bShow);
		if (bShow) JetLight->SetIntensity(JetLevel * (220.f + 80.f * FMath::FRand()));
	}
	if (JetAudio)
	{
		if (bShow && !JetAudio->IsPlaying()) JetAudio->Play();
		if (JetAudio->IsPlaying()) JetAudio->SetVolumeMultiplier(FMath::Max(0.001f, JetLevel * 0.5f));
		if (!bShow && JetAudio->IsPlaying()) JetAudio->Stop();
	}
}

void AKfPlayer::HandleInput(float Dt)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	float Dx = 0, Dy = 0;
	PC->GetInputMouseDelta(Dx, Dy);
	FRotator R = PC->GetControlRotation();
	if (!Weapons->IsWeaponWheelOpen()) // while the weapon wheel is open the mouse picks a weapon
	{
		R.Yaw += Dx * 0.4f;
		R.Pitch = FMath::Clamp(FRotator::NormalizeAxis(R.Pitch + Dy * 0.4f), -70.f, 60.f);
		PC->SetControlRotation(R);
	}
	MouseHistory.Add(FVector2D(Dx, Dy)); MouseHistoryDt.Add(Dt);
	float Span = 0;
	for (int32 i = MouseHistoryDt.Num() - 1; i >= 0; --i)
	{
		Span += MouseHistoryDt[i];
		if (Span > 0.15f) { MouseHistory.RemoveAt(0, i); MouseHistoryDt.RemoveAt(0, i); break; }
	}

	const FRotator Yaw(0, R.Yaw, 0);
	const FVector Fwd = FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
	const float F = (PC->IsInputKeyDown(EKeys::W) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::S) ? 1.f : 0.f);
	const float S = (PC->IsInputKeyDown(EKeys::D) ? 1.f : 0.f) - (PC->IsInputKeyDown(EKeys::A) ? 1.f : 0.f);
	if (F != 0) AddMovementInput(Fwd, F);
	if (S != 0) AddMovementInput(Right, S);
	// Shift sprints (forward, not while aiming), Space jumps (held in the air: the jetpack, UpdateJetpack);
	// weapons are the weapon manager's
	const bool bSprint = (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift)) && !bAiming && F > 0;
	GetCharacterMovement()->MaxWalkSpeed = bAiming ? 230.f : (bSprint ? 620.f : 380.f);
	if (PC->WasInputKeyJustPressed(EKeys::SpaceBar)) Jump();
	if (PC->WasInputKeyJustReleased(EKeys::SpaceBar)) StopJumping();
	if (PC->WasInputKeyJustPressed(EKeys::H)) bShowHelp = !bShowHelp;
	if (PC->WasInputKeyJustPressed(EKeys::F)) PinThrow();
	if (PC->WasInputKeyJustPressed(EKeys::F1)) if (UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(this)) Sub->bShowCuts = !Sub->bShowCuts;
	if (PC->WasInputKeyJustPressed(EKeys::F2)) LastAction = UKfComicLibrary::ToggleComic() ? TEXT("Comic look on (F2)") : TEXT("Comic look off (F2)");
	if (PC->WasInputKeyJustPressed(EKeys::Escape)) PC->ConsoleCommand(TEXT("quit"));
}

void AKfPlayer::SelectWeapon(EKfWeapon W)
{
	Weapons->EquipWeapon(W == EKfWeapon::Cutter ? (UKfWeaponComponent*)Cutter : W == EKfWeapon::Rifle ? (UKfWeaponComponent*)Rifle : (UKfWeaponComponent*)SwordWeapon);
}

void AKfPlayer::HandleWeaponChanged(UKfWeaponComponent* NewWeapon, UKfWeaponComponent* OldWeapon)
{
	Weapon = NewWeapon == SwordWeapon ? EKfWeapon::Sword : NewWeapon == Rifle ? EKfWeapon::Rifle : EKfWeapon::Cutter;
	if (NewWeapon) LastAction = NewWeapon->GetDisplayName().ToString();
}

void AKfPlayer::HandleMelee()
{
	StartSwing(false); // a quick slash with whatever is out (the sword appears for the swing)
}

void AKfPlayer::HandleCutterFired(int32 Targets, FVector PlaneNormal)
{
	Recoil = 1.f;
	LastAction = FString::Printf(TEXT("Kerf Cutter: %d target%s"), Targets, Targets == 1 ? TEXT("") : TEXT("s"));
}

void AKfPlayer::HandleRifleShot(AActor* HitActor, FVector HitLocation, FVector Direction)
{
	Recoil = FMath::Max(Recoil, 0.35f);
	// a severed limb or a stiffened body (the Hollows bleed on their own, through their damage)
	if (HitActor && !HitActor->IsA<AKfHollow>() && HitActor->ActorHasTag(KfBlood::FleshTag)) KfBlood::Hit(this, HitLocation, Direction, 0.3f, HitActor);
	if (AKfHollow* H = Cast<AKfHollow>(HitActor)) LastAction = FString::Printf(TEXT("Assault rifle: hit (%d health left)"), FMath::RoundToInt(H->GetHealth()));
}

void AKfPlayer::LoadEffects()
{
	// Effects from two asset packs the project may have (they are not part of the source). Each one
	// that is missing is simply left out.
	auto Find = [](const TCHAR* Path) -> UObject*
	{
		const FString Pkg = FPackageName::ObjectPathToPackageName(FString(Path));
		return FPackageName::DoesPackageExist(Pkg) ? LoadObject<UObject>(nullptr, Path) : nullptr;
	};
	if (UNiagaraSystem* Purple = Cast<UNiagaraSystem>(Find(TEXT("/Game/ArrowTrail/FX/NS_ArrowTrail_Magic_2.NS_ArrowTrail_Magic_2"))))
	{
		if (!Grabber->Tuning.PullStream) Grabber->Tuning.PullStream = Purple;
		if (!Grabber->Tuning.HeldTrail) Grabber->Tuning.HeldTrail = Purple;
	}
	FKfRifleTuning& T = Rifle->Tuning;
	if (!T.MuzzleFlash) T.MuzzleFlash = Cast<UNiagaraSystem>(Find(TEXT("/Game/NW_MuzzleFX/Particle_FX/FXS_NS_MuzzleFlash_02.FXS_NS_MuzzleFlash_02")));
	if (!T.ShellEject) T.ShellEject = Cast<UNiagaraSystem>(Find(TEXT("/Game/NW_MuzzleFX/Particle_FX/Shell/FXS_NS_NS3A1_ShellDrop_FXpack.FXS_NS_NS3A1_ShellDrop_FXpack")));
	if (!T.FireSound) T.FireSound = Cast<USoundBase>(Find(TEXT("/Game/NW_MuzzleFX/Sound/Sfx/SC_Shot_001.SC_Shot_001")));
	UE_LOG(LogTemp, Log, TEXT("Kerfline effects: pull %s, muzzle flash %s, shells %s, rifle sound %s"),
		Grabber->Tuning.PullStream ? TEXT("yes") : TEXT("no"), T.MuzzleFlash ? TEXT("yes") : TEXT("no"), T.ShellEject ? TEXT("yes") : TEXT("no"), T.FireSound ? TEXT("yes") : TEXT("no"));
}

void AKfPlayer::HandleGrab(AActor* Piece, bool bThrown)
{
	LastAction = Grabber->IsHolding() ? TEXT("Kinetic grab: holding") : (bThrown ? TEXT("Kinetic grab: thrown") : TEXT("Kinetic grab: dropped"));
}

void AKfPlayer::HandleThrownImpact(AActor* Piece, AActor* HitActor, FVector V)
{
	// thrown pieces shove the Hollows they strike; the faster it flies the more it hurts (10..35)
	AKfHollow* H = Cast<AKfHollow>(HitActor);
	if (!H || H->IsDead()) return;
	H->KnockBack(V.GetSafeNormal2D() * FMath::Min(V.Size() * 0.35, 900.0) + FVector(0, 0, 220), (float)FMath::Clamp(10.0 + V.Size() / 120.0, 10.0, 35.0));
}

void AKfPlayer::UpdateWeapons(float Dt)
{
	if (SwingT >= 0)
	{
		SwingT += Dt / SwingDuration;
		if (!bSwingHit && SwingT >= SwingHitAt) { bSwingHit = true; SwordHit(); }
		if (SwingT >= 1.f) SwingT = -1;
	}
}

FVector AKfPlayer::AimPoint(FVector& OutCamLoc, FVector& OutCamDir) const
{
	KF_PROF(AimPoint);
	OutCamLoc = Camera->GetComponentLocation();
	OutCamDir = Camera->GetForwardVector();
	double Best = 4000.0;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(KfAim), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, OutCamLoc, OutCamLoc + OutCamDir * Best, ECC_Visibility, Q)) Best = Hit.Distance;
	if (AKfGameMode* GM = AKfGameMode::Get(this))
	{
		for (const TWeakObjectPtr<AActor>& W : GM->GetSliceables())
		{
			IKfSliceable* S = AKfGameMode::AsSliceable(W.Get());
			double T;
			if (S && S->KfRayHit(OutCamLoc, OutCamDir, Best, T)) Best = T;
		}
	}
	// never aim at points between the camera and the character
	Best = FMath::Max(Best, (GetActorLocation() - OutCamLoc).Size() + 80.0);
	return OutCamLoc + OutCamDir * Best;
}

FVector AKfPlayer::FanAxisWorld() const
{
	return Camera->GetRightVector() * FMath::Cos(Cutter->FanRoll) + Camera->GetUpVector() * FMath::Sin(Cutter->FanRoll);
}

FVector AKfPlayer::MuzzleWorld() const
{
	if (bRifle)
	{
		const KfWraith::FMuzzle& Mz = KfWraith::Muzzle();
		if (Rig.Globals.IsValidIndex(Mz.Bone))
			return Body->GetComponentTransform().TransformPosition(FVector(Rig.Globals[Mz.Bone].Point(Mz.Offset)));
	}
	return CutterMesh->GetComponentTransform().TransformPosition(FVector(31, 0, 3));
}

double AKfPlayer::RifleAimErrorDeg(double& OutMuzzleToHand) const
{
	OutMuzzleToHand = -1;
	const KfWraith::FMuzzle& Mz = KfWraith::Muzzle();
	if (!bRifle || !Rig.Globals.IsValidIndex(Mz.Bone) || CachedAim.IsZero()) return -1;
	const FTransform Xf = Body->GetComponentTransform();
	const FVector P = MuzzleWorld();
	const FVector Dir = Xf.TransformVectorNoScale(FVector(Rig.Globals[Mz.Bone].Vector(Mz.Axis))).GetSafeNormal();
	const int32 Hand = Rig.Bone(TEXT("hand_r"));
	if (Hand >= 0) OutMuzzleToHand = FVector::Dist(P, Xf.TransformPosition(Rig.BonePos(Hand)));
	return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Dir, (CachedAim - P).GetSafeNormal()), -1.0, 1.0)));
}

void AKfPlayer::AimRifle(const FVector3d& AimComp)
{
	// Turn the torso (spread over the spine) until the barrel axis points at the aim point. Turning the
	// spine also moves the muzzle, so a few passes settle it.
	const KfWraith::FMuzzle& Mz = KfWraith::Muzzle();
	if (Mz.Bone < 0 || Spine.Num() == 0) return;
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		Rig.Evaluate();
		const FAff& G = Rig.Globals[Mz.Bone];
		const FVector3d P = G.Point(Mz.Offset), Dir = G.Vector(Mz.Axis).GetSafeNormal();
		const FVector3d Want = (AimComp - P).GetSafeNormal();
		if (Want.IsNearlyZero() || Dir.IsNearlyZero()) return;
		FQuat4d Q = FQuat4d::FindBetweenNormals(Dir, Want);
		FVector3d Ax; double Ang;
		Q.ToAxisAndAngle(Ax, Ang);
		if (Ang > PI) Ang -= 2 * PI;
		Ang = FMath::Clamp(Ang, -1.2, 1.2);       // never wrench the torso round
		if (FMath::Abs(Ang) < 1e-4) return;
		const FQuat4d Step(Ax, Ang / Spine.Num());
		for (const int32 B : Spine) KfRig::RotateBone(Rig.Skel, Rig.Local, B, Step);
	}
	Rig.Evaluate();
}

void AKfPlayer::StartSwing(bool bHeavy)
{
	if (SwingT >= 0) return;
	FVector2D Sum(0, 0);
	for (const FVector2D& M : MouseHistory) Sum += M;
	FVector2D Screen;
	if (bHeavy) Screen = FVector2D(0.15, -1.0);
	else if (Sum.Size() > 6.0) Screen = Sum.GetSafeNormal();
	else { Screen = FVector2D(LastSwingSign, -0.12); LastSwingSign = -LastSwingSign; }
	const FVector Fwd = Camera->GetForwardVector();
	const FVector Dir = (Camera->GetRightVector() * Screen.X + Camera->GetUpVector() * Screen.Y).GetSafeNormal();
	SwingSwordWorld(Fwd, Dir, bHeavy);
}

void AKfPlayer::SwingSwordWorld(const FVector& Forward, const FVector& Dir, bool bHeavy)
{
	SwingForward = Forward.GetSafeNormal();
	SwingDir = (Dir - SwingForward * FVector::DotProduct(Dir, SwingForward)).GetSafeNormal();
	if (SwingDir.IsNearlyZero()) SwingDir = Camera->GetRightVector();
	SwingT = 0; bSwingHit = false;
	SwingDuration = bHeavy ? 0.45f : 0.3f;
	SwingHitAt = 0.45f;
	SwingIdx = -1;
	BladeMove = FVector::ZeroVector;
	if (bRifle)
	{
		// Wraith plays the minion strike that runs closest to the slash (the cut is still exactly the slash)
		SwingWant = FVector2D(FVector::DotProduct(SwingDir, GetActorRightVector()), FVector::DotProduct(SwingDir, FVector::UpVector)).GetSafeNormal();
		if (SwingWant.IsNearlyZero()) SwingWant = FVector2D(1, 0);
		SwingIdx = KfWraith::PickSwing(SwingWant);
		if (SwingIdx >= 0)
		{
			const KfWraith::FSwing& Sw = KfWraith::Swings()[SwingIdx];
			SwingDuration = FMath::Clamp((Sw.End - Sw.Start) / (bHeavy ? 1.0f : 1.3f), 0.25f, 0.9f);
			SwingHitAt = Sw.Hit;
		}
	}
}

void AKfPlayer::SwordHit()
{
	AKfGameMode* GM = AKfGameMode::Get(this);
	if (!GM) return;
	const FVector Pivot = GetActorLocation() + FVector(0, 0, 45);
	const FVector N = FVector::CrossProduct(SwingForward, SwingDir).GetSafeNormal();
	const double D = FVector::DotProduct(N, Pivot);
	const double Reach = 235.0;
	int32 Targets = 0;
	TArray<AActor*> ToCut;
	for (const TWeakObjectPtr<AActor>& W : GM->GetSliceables())
	{
		AActor* A = W.Get();
		IKfSliceable* S = AKfGameMode::AsSliceable(A);
		if (!S) continue;
		const FBox B = S->KfBounds();
		if (!B.IsValid) continue;
		const double Dist = FMath::Sqrt(B.ComputeSquaredDistanceToPoint(Pivot));
		if (Dist > Reach) continue;
		const FVector To = (B.GetCenter() - Pivot).GetSafeNormal();
		if (Dist > 40.0 && FVector::DotProduct(To, SwingForward) < 0.1) continue;
		// does the blade plane pass through the target at all?
		const FVector C = B.GetCenter(), E = B.GetExtent();
		const double R = FMath::Abs(N.X) * E.X + FMath::Abs(N.Y) * E.Y + FMath::Abs(N.Z) * E.Z;
		if (FMath::Abs(FVector::DotProduct(N, C) - D) > R) continue;
		ToCut.Add(A);
	}
	for (AActor* A : ToCut) if (GM->RequestSlice(A, N, D)) ++Targets;
	LastAction = FString::Printf(TEXT("Sword: %d target%s"), Targets, Targets == 1 ? TEXT("") : TEXT("s"));
}

AKfPin* AKfPlayer::PinThrow()
{
	AActor* A = Grabber ? Grabber->GetHeld() : nullptr;
	if (!A) { LastAction = TEXT("Pin: hold E on a body first, then F"); return nullptr; }
	// at what the crosshair is on
	const KfView::FView V = KfView::Get(this);
	const FVector Dir = V.Rotation.Vector();
	FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPinAim), false, this);
	Q.AddIgnoredActor(A);
	FCollisionObjectQueryParams Types;
	Types.AddObjectTypesToQuery(ECC_WorldStatic);
	Types.AddObjectTypesToQuery(ECC_WorldDynamic);
	Types.AddObjectTypesToQuery(ECC_Pawn);
	FHitResult H;
	const FVector Aim = GetWorld()->LineTraceSingleByObjectType(H, V.Location, V.Location + Dir * 6000.0, Types, Q) ? FVector(H.ImpactPoint) : V.Location + Dir * 6000.0;
	Grabber->Drop();
	AKfPin* Pin = AKfPin::Hurl(A, Aim, this);
	LastAction = Pin ? TEXT("Hurled: it pins where it strikes") : TEXT("Pin: that can't be hurled");
	return Pin;
}

bool AKfPlayer::IsDead() const { return Life && Life->IsDead(); }
float AKfPlayer::GetHealth() const { return Life ? Life->GetHealth() : 0.f; }

void AKfPlayer::TakeHit(float Damage, const FVector& From)
{
	if (IsDead()) return;
	Life->ApplyDamage(Damage);
	HurtFlash = 1.f;
	const FVector Away = (GetActorLocation() - From).GetSafeNormal2D();
	// where the blow lands: the chest, on the side it came from
	KfBlood::Hit(this, GetActorLocation() + FVector(0, 0, 35) - Away * 22.0, Away, FMath::Clamp(Damage / 16.f, 0.4f, 1.f), this);
	LaunchCharacter(Away * 320.0 + FVector(0, 0, 140), true, false);
	if (bRifle)
	{
		// Wraith flinches away from the side the blow came from, or falls: backwards when it came from the front
		const double F = FVector::DotProduct(Away, GetActorForwardVector()), Rt = FVector::DotProduct(Away, GetActorRightVector());
		if (IsDead()) { DeathClip = F < 0 ? KfWraith::DeathBackward : KfWraith::DeathForward; DeathT = 0; HitClip = -1; }
		else
		{
			HitClip = FMath::Abs(F) >= FMath::Abs(Rt) ? (F > 0 ? KfWraith::HitBack : KfWraith::HitFront) : (Rt > 0 ? KfWraith::HitLeft : KfWraith::HitRight);
			HitT = 0;
		}
	}
	if (IsDead()) LastAction = TEXT("You were overrun. Press Enter to restart.");
}

void AKfPlayer::Animate(float Dt)
{
	if (!Char) return;
	const KfAnim::FData& D = *Char;
	FKfSkinnedBody& R = Rig;
	const FVector Vel = GetVelocity();
	const double Speed = Vel.Size2D();
	const bool bGun = !SwordShown();
	const int32 IdleClip = bGun ? GunIdle : RelaxIdle;
	const int32* Dir = bGun ? GunJog : RelaxJog;
	// eight-way locomotion from four clips, weighted by the velocity direction in the actor's frame
	const double Vf = FVector::DotProduct(Vel, GetActorForwardVector()), Vr = FVector::DotProduct(Vel, GetActorRightVector());
	const double Sum = FMath::Abs(Vf) + FMath::Abs(Vr);
	double W[4] = { 0, 0, 0, 0 };
	if (Sum > 1.0) { W[0] = FMath::Max(0.0, Vf) / Sum; W[1] = FMath::Max(0.0, -Vf) / Sum; W[2] = FMath::Max(0.0, -Vr) / Sum; W[3] = FMath::Max(0.0, Vr) / Sum; }
	double Gs = 0;
	for (int32 k = 0; k < 4; ++k) Gs += W[k] * D.GroundSpeed[Dir[k]];
	if (Gs < 50.0) Gs = 350.0;
	// one shared stride phase keeps the feet of the blended clips in step
	LocoPhase = FMath::Fmod(LocoPhase + Dt * Speed / Gs / FMath::Max(D.Length[Dir[0]], 0.1f), 1.0);
	IdleTime += Dt;
	KfAnim::Sample(D, IdleClip, IdleTime, Pose);
	const float Move = (float)FMath::Clamp(Speed / 120.0, 0.0, 1.0);
	if (Move > 0.f && Sum > 1.0)
	{
		double Acc = 0;
		for (int32 k = 0; k < 4; ++k)
		{
			if (W[k] < 0.01) continue;
			KfAnim::Sample(D, Dir[k], LocoPhase * D.Length[Dir[k]], PoseTmp);
			if (Acc == 0) PoseLoco = PoseTmp; else KfAnim::Blend(PoseLoco, PoseTmp, (float)(W[k] / (Acc + W[k])));
			Acc += W[k];
		}
		KfAnim::Blend(Pose, PoseLoco, Move);
	}
	if (bRifle)
	{
		if (DeathClip >= 0)
		{
			// down: the death fall plays once and holds
			DeathT += Dt;
			KfAnim::Sample(D, DeathClip, FMath::Min(DeathT, D.Length[DeathClip] - 1e-3f), PoseTmp);
			KfAnim::Blend(Pose, PoseTmp, FMath::Clamp(DeathT / 0.15f, 0.f, 1.f));
			R.ResetPose();
			R.ApplyLocal(Pose);
			R.Evaluate();
			return;
		}
		// jumping: take-off, the rise into the apex, the landing (a moment, longer after a long fall)
		const bool bAir = GetCharacterMovement()->IsFalling();
		if (bAir) AirT += Dt;
		else { if (AirT > 0.3f) LandT = 0.f; AirT = 0.f; }
		AirW = FMath::FInterpConstantTo(AirW, bAir && AirT > 0.08f ? 1.f : 0.f, Dt, bAir ? 9.f : 14.f);
		if (AirW > 0.f)
		{
			const int32 S = bGun ? KfWraith::JumpStartC : KfWraith::JumpStart, A = bGun ? KfWraith::JumpApexC : KfWraith::JumpApex;
			const float Ls = D.Length[S];
			const float Ts = KfWraith::TakeOff(S) + AirT;
			KfAnim::Sample(D, S, FMath::Min(Ts, Ls - 1e-3f), PoseTmp);
			const float ApexW = GetVelocity().Z < 60.0 ? 1.f : FMath::Clamp((Ts - Ls * 0.8f) / FMath::Max(Ls * 0.2f, 0.05f), 0.f, 1.f);
			if (ApexW > 0.f) { KfAnim::Sample(D, A, AirT, PoseLoco); KfAnim::Blend(PoseTmp, PoseLoco, ApexW); }
			KfAnim::Blend(Pose, PoseTmp, AirW);
		}
		if (LandT >= 0.f)
		{
			const int32 Lc = bGun ? KfWraith::JumpLandC : KfWraith::JumpLand;
			const float Ll = FMath::Min(D.Length[Lc], 0.55f);
			LandT += Dt;
			if (LandT >= Ll) LandT = -1.f;
			else
			{
				KfAnim::Sample(D, Lc, LandT, PoseTmp);
				KfAnim::Blend(Pose, PoseTmp, (1.f - LandT / Ll) * (Move > 0.5f ? 0.5f : 1.f));
			}
		}
		// a flinch: the upper body takes it, the legs keep walking
		if (HitClip >= 0)
		{
			HitT += Dt;
			const float Lh = D.Length[HitClip];
			if (HitT >= Lh) HitClip = -1;
			else
			{
				KfAnim::Sample(D, HitClip, HitT, PoseTmp);
				KfPose::BlendMasked(Pose, PoseTmp, 0.9f * FMath::Clamp(FMath::Min(HitT / 0.05f, (Lh - HitT) / 0.2f), 0.f, 1.f), KfWraith::UpperBodyMask(), 0.3f);
			}
		}
		// a sword strike: the melee minion's, on Wraith's upper body
		if (!bGun && SwingT >= 0 && KfWraith::Swings().IsValidIndex(SwingIdx))
		{
			const KfWraith::FSwing& Sw = KfWraith::Swings()[SwingIdx];
			KfWraith::SampleSwing(SwingIdx, FMath::Lerp(Sw.Start, Sw.End, FMath::Min(SwingT, 1.f)), PoseTmp);
			KfPose::BlendMasked(Pose, PoseTmp, FMath::Clamp(FMath::Min(SwingT / 0.12f, (1.f - SwingT) / 0.2f), 0.f, 1.f), KfWraith::SwingMask(), 0.f);
		}
	}
	R.ResetPose();
	R.ApplyLocal(Pose);

	const FTransform BodyXf = Body->GetComponentTransform();
	auto ToComp = [&BodyXf](const FVector& V) { return FVector3d(BodyXf.InverseTransformVectorNoScale(V)); };
	const FVector3d Right = ToComp(GetActorRightVector()), Up(0, 0, 1);
	if (bGun && bRifle)
	{
		// Wraith: the rifle barrel points at what the reticle is on (or straight down the view)
		FVector Aim = CachedAim;
		if (Aim.IsZero()) Aim = Camera->GetComponentLocation() + Camera->GetForwardVector() * 2000.0;
		AimRifle(FVector3d(BodyXf.InverseTransformPosition(Aim)));
		if (Recoil > 0.f && Spine.Num()) KfRig::RotateBone(R.Skel, R.Local, Spine.Last(), QA(Right, -0.16 * Recoil * Recoil));
	}
	else
	{
		// the upper body follows the camera pitch (spread over the spine), a sword swing twists it
		double Pitch = 0;
		if (const AController* C = GetController()) Pitch = FMath::DegreesToRadians(FRotator::NormalizeAxis(C->GetControlRotation().Pitch));
		const double Share = (bGun ? 1.0 : 0.45) / FMath::Max(Spine.Num(), 1);
		for (const int32 B : Spine) KfRig::RotateBone(R.Skel, R.Local, B, QA(Right, -Pitch * Share));
	}
	if (Grabber->IsHolding() && SwingT < 0)
	{
		// the free arm reaches out towards what it holds (the left one: the right holds the weapon)
		const FVector3d To = FVector3d(BodyXf.InverseTransformPosition(Grabber->GetHeldLocation()));
		const int32 Upper = R.Bone(TEXT("upperarm_l")), Lower = R.Bone(TEXT("lowerarm_l")), Hand = R.Bone(TEXT("hand_l"));
		R.Evaluate();
		const FVector3d Reach = (To - FVector3d(R.BonePos(Upper))).GetSafeNormal();
		KfRig::PointBone(R.Skel, R.Local, Upper, Lower, Reach);
		KfRig::PointBone(R.Skel, R.Local, Lower, Hand, Reach);
	}
	if (!bGun && SwingT >= 0 && SwingIdx >= 0 && KfWraith::Swings().IsValidIndex(SwingIdx))
	{
		// the strike's own direction, rolled about the facing until it runs along the slash the player made
		const FVector2D C = KfWraith::Swings()[SwingIdx].Dir;
		const double Roll = FMath::Clamp(FMath::Atan2(C.X * SwingWant.Y - C.Y * SwingWant.X, FVector2D::DotProduct(C, SwingWant)), -0.7, 0.7);
		const double Env = FMath::Clamp(FMath::Min(SwingT / 0.12, (1.0 - SwingT) / 0.2), 0.0, 1.0);
		const FVector3d Fwd = ToComp(GetActorForwardVector());
		for (const TCHAR* B : { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03") })
			KfRig::RotateBone(R.Skel, R.Local, R.Bone(B), QA(Fwd, Roll * Env / 3.0));
	}
	else if (!bGun && SwingT >= 0)
	{
		const double A = FMath::Lerp(-1.5, 1.5, FMath::SmoothStep(0.0, 1.0, (double)SwingT));
		const FVector3d SwingD = ToComp(SwingForward * FMath::Cos(A) + SwingDir * FMath::Sin(A));
		if (Spine.Num()) KfRig::RotateBone(R.Skel, R.Local, Spine.Last(), QA(Up, -0.35 * FMath::Sin(A)));
		KfRig::PointBone(R.Skel, R.Local, R.Bone(TEXT("upperarm_r")), R.Bone(TEXT("lowerarm_r")), (SwingD * 0.8 - Up * 0.25).GetSafeNormal());
		KfRig::PointBone(R.Skel, R.Local, R.Bone(TEXT("lowerarm_r")), R.Bone(TEXT("hand_r")), SwingD);
	}
	R.Evaluate();
	// which way the sword hand is travelling (body space): the blade's edge leads it
	if (const int32 Hand = R.Bone(TEXT("hand_r")); Hand >= 0)
	{
		const FVector HandPos = R.BonePos(Hand);
		const FVector Step = HandPos - PrevHand;
		if (SwingT >= 0 && Step.Size() > 0.3) BladeMove = Step.GetSafeNormal();
		PrevHand = HandPos;
	}
}
