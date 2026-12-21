// Kerfline - the pin: a body hurled with the kinetic grab (F while holding it) flies straight at the
// crosshair and, where it strikes the level, is held fast by crackling lightning: pinned to the wall
// (or the ceiling) or to the ground, whichever it hit, for 10 seconds; then the lightning dies and it drops.
//
// One AKfPin per hurled body. It works on anything the grab can hold: a ragdoll corpse (every bone body
// is held where it landed, twitching under the current) or a loose piece. The lightning is drawn by the
// game itself: jagged glowing strips, re-formed every few frames, crawling over the body and arcing
// from it into the surface, with a flickering blue light.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KfPin.generated.h"

class UProceduralMeshComponent;
class UPointLightComponent;
class UPrimitiveComponent;
class UMaterialInstanceDynamic;
struct FBodyInstance;

UENUM()
enum class EKfPinSurface : uint8 { None, Ground, Wall, Ceiling };

UCLASS()
class KERFLINE_API AKfPin : public AActor
{
	GENERATED_BODY()
public:
	AKfPin();
	static constexpr float HoldTime = 10.f;    // seconds pinned
	static constexpr float FlightTime = 2.5f;  // it gives up if it strikes nothing in this long
	static constexpr float HurlSpeed = 3600.f; // cm/s

	// Hurls Target (let go of first) at Aim. The pin flies with it until it strikes a wall or the ground.
	static AKfPin* Hurl(AActor* Target, const FVector& Aim, AActor* Thrower);
	// a surface's kind from its normal
	static EKfPinSurface Classify(const FVector& Normal);
	static const TCHAR* SurfaceName(EKfPinSurface S);

	bool IsFlying() const { return State == EState::Flying || State == EState::Landing; }
	bool IsPinned() const { return State == EState::Pinned; }
	EKfPinSurface GetSurface() const { return Surface; }
	float PinnedFor() const { return State == EState::Pinned ? T : 0.f; }
	AActor* GetTarget() const { return Target.Get(); }
	int32 ArcVertexCount() const { return ArcVerts; }
	float GlowIntensity() const;

	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Arcs;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Glow;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ArcMat;
	TWeakObjectPtr<AActor> Target, Thrower;
	TWeakObjectPtr<UPrimitiveComponent> Comp;
	enum class EState : uint8 { Flying, Landing, Pinned };
	EState State = EState::Flying;
	float T = 0, LandT = 0, ArcTimer = 0, TwitchTimer = 0;
	double StartSpeed = 0;
	FVector HurlDir = FVector::ZeroVector;
	EKfPinSurface Surface = EKfPinSurface::None;
	FVector SurfPoint = FVector::ZeroVector, SurfNormal = FVector::UpVector;
	TArray<FVector> Hold;                         // where each body is held, by body index
	TArray<TWeakObjectPtr<AActor>> Struck;        // Hollows knocked on the way
	int32 ArcVerts = 0;

	static UPrimitiveComponent* BodyOf(AActor* A);
	static void BodiesOf(UPrimitiveComponent* C, TArray<FBodyInstance*>& Out);
	bool Follow();                                // the body still there (a cut corpse gets a new one)
	void Land(const FVector& Point, const FVector& Normal, const FVector& Vel);
	void Pin();
	void Release(bool bDrop);
	void BuildArcs(float Density);
	void Announce(const FString& What) const;
};
