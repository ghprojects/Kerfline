// Kerf Comic - module: maps the plugin's shader folder and registers the view extension.
#include "KfComic.h"
#include "KfComicViewExtension.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"
#include "HAL/IConsoleManager.h"

class FKerfComicModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// shaders are found through a virtual path; this must happen before the engine compiles shaders
		// (hence the PostConfigInit loading phase)
		if (TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("KerfComic")))
			AddShaderSourceDirectoryMapping(TEXT("/KerfComicShaders"), FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders")));
		PostEngineInit = FCoreDelegates::GetOnPostEngineInit().AddLambda([this]()
		{
			Extension = FSceneViewExtensions::NewExtension<FKfComicViewExtension>();
		});
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInit);
		Extension.Reset();
	}

private:
	TSharedPtr<FKfComicViewExtension, ESPMode::ThreadSafe> Extension;
	FDelegateHandle PostEngineInit;
};

IMPLEMENT_MODULE(FKerfComicModule, KerfComic)

// ------------------------------------------------------------------- Blueprint access
static IConsoleVariable* KfComicVar() { return IConsoleManager::Get().FindConsoleVariable(TEXT("r.KerfComic")); }

void UKfComicLibrary::SetComicEnabled(bool bEnabled)
{
	if (IConsoleVariable* V = KfComicVar()) V->Set(bEnabled ? 1 : 0, ECVF_SetByCode);
}

bool UKfComicLibrary::IsComicEnabled()
{
	const IConsoleVariable* V = KfComicVar();
	return V && V->GetInt() > 0;
}

bool UKfComicLibrary::ToggleComic()
{
	SetComicEnabled(!IsComicEnabled());
	return IsComicEnabled();
}
