// Kerf Slicer - "Kerf.SelfTest": proves the plugin works in any project. In a running game (PIE or
// standalone) it spawns the engine cube as a sliceable piece in front of the player, cuts it and checks
// that two capped pieces come out. Logs "KERF SELFTEST PASS" or "KERF SELFTEST FAIL: <why>".
// "Kerf.SelfTest quit" quits afterwards (for unattended runs: -ExecCmds="Kerf.SelfTest quit").
#include "KfDebris.h"
#include "KfSliceLibrary.h"
#include "KfSliceSubsystem.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

DEFINE_LOG_CATEGORY_STATIC(LogKerfSelfTest, Log, All);

static void KfSelfTestRun(const TArray<FString>& Args, UWorld* World)
{
	const bool bQuit = Args.Contains(TEXT("quit"));
	TWeakObjectPtr<UWorld> WeakWorld = World;
	UKfSliceSubsystem* Sub = UKfSliceSubsystem::Get(World);
	auto Done = [bQuit, WeakWorld]() { if (bQuit && GEngine) GEngine->Exec(WeakWorld.Get(), TEXT("quit")); };
	auto Fail = [Done](const FString& Why) { UE_LOG(LogKerfSelfTest, Error, TEXT("KERF SELFTEST FAIL: %s"), *Why); Done(); };
	if (!Sub) { Fail(TEXT("no slice subsystem (run it in a game world: PIE or standalone)")); return; }
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!Cube) { Fail(TEXT("engine cube not found")); return; }
	FVector At(0, 0, 300);
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0))
	{
		FVector L; FRotator R;
		PC->GetPlayerViewPoint(L, R);
		At = L + R.Vector() * 400.0;
	}
	AKfDebris* Piece = UKfSliceLibrary::SpawnSliceableMesh(World, Cube, FTransform(FQuat::Identity, At), nullptr, false);
	if (!Piece) { Fail(TEXT("could not read the engine cube (see the warning above)")); return; }
	const double V0 = Piece->GetVolume();
	const int32 Cuts0 = Sub->Stats.Cuts;
	if (!Sub->SliceActor(Piece, At + FVector(10, 0, 0), FVector(1, 0.2, 0.1))) { Fail(TEXT("cut was not accepted")); return; }
	TWeakObjectPtr<UKfSliceSubsystem> WeakSub = Sub;
	TSharedRef<double> Waited = MakeShared<double>(0.0);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSub, Cuts0, V0, Waited, At, Fail, Done](float Dt)
	{
		*Waited += Dt;
		UKfSliceSubsystem* S = WeakSub.Get();
		if (!S) { Fail(TEXT("world went away")); return false; }
		if (S->Stats.Cuts == Cuts0)
		{
			if (*Waited > 5.0) { Fail(TEXT("the cut never finished")); return false; }
			return true;
		}
		// the two halves: new pieces near the cube whose volumes add up to the cube's
		double Sum = 0;
		int32 N = 0;
		for (const TWeakObjectPtr<AActor>& W : S->GetSliceables())
			if (AKfDebris* D = Cast<AKfDebris>(W.Get()); D && D->Age < 2.f && FVector::Dist(D->GetActorLocation(), At) < 150.0) { Sum += D->GetVolume(); ++N; }
		const bool bOk = N == 2 && FMath::Abs(Sum - V0) < V0 * 0.02 && S->Stats.LastHoles == 0;
		if (bOk) { UE_LOG(LogKerfSelfTest, Display, TEXT("KERF SELFTEST PASS: cube %.0f cm3 cut into %d pieces (%.0f cm3), slice %.2f ms, %d tris out"), V0, N, Sum, S->Stats.LastSliceMs, S->Stats.LastTrisOut); Done(); }
		else Fail(FString::Printf(TEXT("expected 2 pieces totalling %.0f cm3, got %d totalling %.0f (holes %d)"), V0, N, Sum, S->Stats.LastHoles));
		return false;
	}));
}

static FAutoConsoleCommandWithWorldAndArgs GKfSelfTest(TEXT("Kerf.SelfTest"), TEXT("Spawn the engine cube as a sliceable piece, cut it and log PASS/FAIL. 'Kerf.SelfTest quit' quits afterwards."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&KfSelfTestRun));
