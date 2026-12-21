// Kerf Combat - plugin tests (Session Frontend > Automation, or -ExecCmds="Automation RunTests KerfCombat").
#include "Misc/AutomationTest.h"
#include "KfHealthComponent.h"
#include "KfUISound.h"

#if WITH_DEV_AUTOMATION_TESTS

// damage, healing, death once, invulnerability, revival
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKerfCombatHealthTest, "KerfCombat.Health.Basics", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FKerfCombatHealthTest::RunTest(const FString& Parameters)
{
	UKfHealthComponent* H = NewObject<UKfHealthComponent>();
	TestEqual(TEXT("starts full"), H->GetHealth(), 100.f);
	TestEqual(TEXT("damage is taken"), H->ApplyDamage(30.f), 30.f);
	TestEqual(TEXT("...leaving 70"), H->GetHealth(), 70.f);
	TestEqual(TEXT("heals, not past the maximum"), H->Heal(50.f), 30.f);
	H->DamageScale = 0.5f;
	TestEqual(TEXT("damage scale halves a blow"), H->ApplyDamage(40.f), 20.f);
	H->DamageScale = 1.f;
	H->bInvulnerable = true;
	TestEqual(TEXT("invulnerable: no damage"), H->ApplyDamage(500.f), 0.f);
	H->bInvulnerable = false;
	TestEqual(TEXT("a blow bigger than what is left takes only what is left"), H->ApplyDamage(500.f), 80.f);
	TestTrue(TEXT("dead at 0"), H->IsDead());
	TestEqual(TEXT("no damage once dead"), H->ApplyDamage(10.f), 0.f);
	TestEqual(TEXT("no healing once dead"), H->Heal(10.f), 0.f);
	H->Revive(0.5f);
	TestTrue(TEXT("revived"), H->IsAlive() && FMath::IsNearlyEqual(H->GetHealth(), 50.f));
	H->Kill();
	TestTrue(TEXT("kill: dead at 0"), H->IsDead() && H->GetHealth() == 0.f);
	return true;
}

// regeneration waits for a quiet spell and stops at its limit
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKerfCombatRegenTest, "KerfCombat.Health.Regeneration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FKerfCombatRegenTest::RunTest(const FString& Parameters)
{
	UKfHealthComponent* H = NewObject<UKfHealthComponent>();
	H->bRegenerate = true;
	H->RegenDelay = 4.f;
	H->RegenPerSecond = 10.f;
	H->RegenLimit = 0.8f;
	H->ApplyDamage(60.f);
	for (int32 i = 0; i < 30; ++i) H->Regenerate(0.1f);   // 3 s
	TestEqual(TEXT("nothing before the delay"), H->GetHealth(), 40.f);
	for (int32 i = 0; i < 20; ++i) H->Regenerate(0.1f);   // 5 s: 1 s of regeneration
	TestTrue(FString::Printf(TEXT("then it comes back (%.1f)"), H->GetHealth()), H->GetHealth() > 45.f && H->GetHealth() < 55.f);
	H->ApplyDamage(1.f);
	const float After = H->GetHealth();
	H->Regenerate(1.f);
	TestEqual(TEXT("a new blow restarts the wait"), H->GetHealth(), After);
	for (int32 i = 0; i < 200; ++i) H->Regenerate(0.1f);
	TestEqual(TEXT("it stops at the limit (80%)"), H->GetHealth(), 80.f);
	return true;
}

// parts: lost once, cost health, a fatal one kills, counted by group
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKerfCombatPartsTest, "KerfCombat.Health.Parts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FKerfCombatPartsTest::RunTest(const FString& Parameters)
{
	UKfHealthComponent* H = NewObject<UKfHealthComponent>();
	H->AddPart(TEXT("leg_l"), TEXT("Leg"), 20.f);
	H->AddPart(TEXT("leg_r"), TEXT("Leg"), 20.f);
	H->AddPart(TEXT("arm_l"), TEXT("Arm"), 10.f);
	H->AddPart(TEXT("head"), TEXT("Head"), 0.f, true);
	TestTrue(TEXT("a leg is lost"), H->LosePart(TEXT("leg_l")));
	TestFalse(TEXT("...only once"), H->LosePart(TEXT("leg_l")));
	TestFalse(TEXT("an unknown part is not lost"), H->LosePart(TEXT("tail")));
	TestEqual(TEXT("losing it cost 20"), H->GetHealth(), 80.f);
	TestEqual(TEXT("one leg lost"), H->CountLostParts(TEXT("Leg")), 1);
	TestEqual(TEXT("one leg left"), H->CountParts(TEXT("Leg")), 1);
	TestEqual(TEXT("three parts left in all"), H->CountParts(), 3);
	TestTrue(TEXT("losing the head kills"), H->LosePart(TEXT("head")) && H->IsDead());
	H->Revive();
	TestTrue(TEXT("revival restores every part"), H->CountLostParts() == 0 && H->GetHealth() == 100.f);
	return true;
}

// the built-in interface sounds: the right length, audible, never clipped, and silent at the very end
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKerfCombatUISoundTest, "KerfCombat.UI.WheelSounds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FKerfCombatUISoundTest::RunTest(const FString& Parameters)
{
	for (const EKfUISound Sound : { EKfUISound::Tick, EKfUISound::Pick })
	{
		const TArray<int16> Pcm = KfUISound::Render(Sound, 4);
		const float Ms = Pcm.Num() * 1000.f / KfUISound::SampleRate;
		int32 Peak = 0;
		for (int16 V : Pcm) Peak = FMath::Max(Peak, FMath::Abs(int32(V)));
		const TCHAR* Name = Sound == EKfUISound::Tick ? TEXT("tick") : TEXT("pick");
		TestTrue(FString::Printf(TEXT("%s is short (%.0f ms)"), Name, Ms), Ms > 20.f && Ms < 400.f);
		TestTrue(FString::Printf(TEXT("%s is audible and not clipped (peak %d)"), Name, Peak), Peak > 8000 && Peak < 32767);
		TestTrue(FString::Printf(TEXT("%s ends in silence"), Name), Pcm.Num() > 0 && FMath::Abs(int32(Pcm.Last())) < 50);
	}
	TestTrue(TEXT("a higher variant is a different sound"), KfUISound::Render(EKfUISound::Tick, 0) != KfUISound::Render(EKfUISound::Tick, 8));
	return true;
}

#endif
