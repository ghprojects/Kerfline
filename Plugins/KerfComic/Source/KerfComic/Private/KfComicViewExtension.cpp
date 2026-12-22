// Kerf Comic - the comic pass.
#include "KfComicViewExtension.h"
#include "GlobalShader.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "ScreenPass.h"
#include "SceneTexturesConfig.h"
#include "ShaderParameterStruct.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "UnrealClient.h"

namespace KfComicCVars
{
	static TAutoConsoleVariable<int32> Enabled(TEXT("r.KerfComic"), 0, TEXT("Kerf Comic: 1 draws game views in a comic-book look (ink outlines, cel shading), 0 off."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<int32> Editor(TEXT("r.KerfComic.Editor"), 0, TEXT("Kerf Comic: 1 also draws editor viewports in the comic look."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> Outline(TEXT("r.KerfComic.Outline"), 1.5f, TEXT("Kerf Comic: ink line width in pixels at 1080p (0: no ink)."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> Threshold(TEXT("r.KerfComic.OutlineThreshold"), 0.5f, TEXT("Kerf Comic: how sharp a crease must be to be inked (lower: more lines)."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> InkFade(TEXT("r.KerfComic.InkFade"), 60.f, TEXT("Kerf Comic: distance (m) by which lines have faded to r.KerfComic.InkFar."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> InkFar(TEXT("r.KerfComic.InkFar"), 0.35f, TEXT("Kerf Comic: line strength far away (0..1)."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<int32> Bands(TEXT("r.KerfComic.Bands"), 4, TEXT("Kerf Comic: light bands of the cel shading (0: none)."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> Softness(TEXT("r.KerfComic.BandSoftness"), 0.08f, TEXT("Kerf Comic: band edges, 0 hard .. 0.5 smooth."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> CelStrength(TEXT("r.KerfComic.CelStrength"), 0.85f, TEXT("Kerf Comic: how far light is flattened into the bands (0..1)."), ECVF_RenderThreadSafe);
	static TAutoConsoleVariable<float> Saturation(TEXT("r.KerfComic.Saturation"), 1.15f, TEXT("Kerf Comic: colour boost (1: none)."), ECVF_RenderThreadSafe);
}

// ink: needs the depth buffer
class FKfComicInkPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FKfComicInkPS);
	SHADER_USE_PARAMETER_STRUCT(FKfComicInkPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureShaderParameters, SceneTextures)
		SHADER_PARAMETER_STRUCT(FScreenPassTextureViewportParameters, Input)
		SHADER_PARAMETER_STRUCT(FScreenPassTextureViewportParameters, Output)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InputSampler)
		SHADER_PARAMETER(FVector4f, InkParams)   // line width (px at 1080p), threshold, fade distance (cm), strength far away
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5); }
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Env)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, Env);
		Env.SetDefine(TEXT("KF_INK"), 1);
	}
};
IMPLEMENT_GLOBAL_SHADER(FKfComicInkPS, "/KerfComicShaders/Private/KfComic.usf", "InkPS", SF_Pixel);

// cel shading: colour only
class FKfComicCelPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FKfComicCelPS);
	SHADER_USE_PARAMETER_STRUCT(FKfComicCelPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FScreenPassTextureViewportParameters, Input)
		SHADER_PARAMETER_STRUCT(FScreenPassTextureViewportParameters, Output)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InputSampler)
		SHADER_PARAMETER(FVector4f, CelParams)   // bands, softness, cel strength, saturation
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5); }
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Env)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, Env);
		Env.SetDefine(TEXT("KF_CEL"), 1);
	}
};
IMPLEMENT_GLOBAL_SHADER(FKfComicCelPS, "/KerfComicShaders/Private/KfComic.usf", "CelPS", SF_Pixel);

bool FKfComicViewExtension::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	if (KfComicCVars::Enabled.GetValueOnAnyThread() <= 0) return false;
	if (KfComicCVars::Editor.GetValueOnAnyThread() > 0) return true;
	// game views only: a game world (play-in-editor included), not the editor's own viewports
	const UWorld* World = nullptr;
	if (Context.Scene) World = Context.Scene->GetWorld();
	if (!World && Context.Viewport && Context.Viewport->GetClient()) World = Context.Viewport->GetClient()->GetWorld();
	return World ? World->IsGameWorld() : !GIsEditor;
}

void FKfComicViewExtension::SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& InView, FPostProcessingPassDelegateArray& InOutPassCallbacks, bool bIsPassEnabled)
{
	if (InView.GetFeatureLevel() < ERHIFeatureLevel::SM5) return;
	// ink before the temporal upscaler (it smooths the lines), cel shading after tonemapping
	if (Pass == EPostProcessingPass::AfterDOF && KfComicCVars::Outline.GetValueOnAnyThread() > 0.f)
		InOutPassCallbacks.Add(FPostProcessingPassDelegate::CreateRaw(this, &FKfComicViewExtension::RenderInk));
	if (Pass == EPostProcessingPass::Tonemap && (KfComicCVars::Bands.GetValueOnAnyThread() > 0 || !FMath::IsNearlyEqual(KfComicCVars::Saturation.GetValueOnAnyThread(), 1.f)))
		InOutPassCallbacks.Add(FPostProcessingPassDelegate::CreateRaw(this, &FKfComicViewExtension::RenderCel));
}

// the scene colour as a texture to read, and where the pass writes
static bool KfComicTargets(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, FScreenPassTexture& OutSceneColor, FScreenPassRenderTarget& OutOutput)
{
	const FScreenPassTextureSlice SceneColorSlice = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
	if (!SceneColorSlice.IsValid()) return false;
	OutSceneColor = FScreenPassTexture::CopyFromSlice(GraphBuilder, SceneColorSlice);
	OutOutput = Inputs.OverrideOutput;
	if (!OutOutput.IsValid()) OutOutput = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, OutSceneColor, View.GetOverwriteLoadAction(), TEXT("KerfComic"));
	return true;
}

FScreenPassTexture FKfComicViewExtension::RenderInk(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
	FScreenPassTexture SceneColor;
	FScreenPassRenderTarget Output;
	if (!Inputs.SceneTextures.SceneTextures || !KfComicTargets(GraphBuilder, View, Inputs, SceneColor, Output))
		return Inputs.ReturnUntouchedSceneColorForPostProcessing(GraphBuilder);
	const FScreenPassTextureViewport InputViewport(SceneColor), OutputViewport(Output);
	TShaderMapRef<FKfComicInkPS> PixelShader(GetGlobalShaderMap(View.GetFeatureLevel()));
	FKfComicInkPS::FParameters* P = GraphBuilder.AllocParameters<FKfComicInkPS::FParameters>();
	P->View = View.ViewUniformBuffer;
	P->SceneTextures = Inputs.SceneTextures;
	P->Input = GetScreenPassTextureViewportParameters(InputViewport);
	P->Output = GetScreenPassTextureViewportParameters(OutputViewport);
	P->InputTexture = SceneColor.Texture;
	P->InputSampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	P->InkParams = FVector4f(FMath::Max(0.f, KfComicCVars::Outline.GetValueOnRenderThread()), FMath::Max(0.01f, KfComicCVars::Threshold.GetValueOnRenderThread()),
		FMath::Max(1.f, KfComicCVars::InkFade.GetValueOnRenderThread()) * 100.f, FMath::Clamp(KfComicCVars::InkFar.GetValueOnRenderThread(), 0.f, 1.f));
	P->RenderTargets[0] = Output.GetRenderTargetBinding();
	AddDrawScreenPass(GraphBuilder, RDG_EVENT_NAME("KerfComic Ink"), View, OutputViewport, InputViewport, PixelShader, P);
	return MoveTemp(Output);
}

FScreenPassTexture FKfComicViewExtension::RenderCel(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
	FScreenPassTexture SceneColor;
	FScreenPassRenderTarget Output;
	if (!KfComicTargets(GraphBuilder, View, Inputs, SceneColor, Output))
		return Inputs.ReturnUntouchedSceneColorForPostProcessing(GraphBuilder);
	const FScreenPassTextureViewport InputViewport(SceneColor), OutputViewport(Output);
	TShaderMapRef<FKfComicCelPS> PixelShader(GetGlobalShaderMap(View.GetFeatureLevel()));
	FKfComicCelPS::FParameters* P = GraphBuilder.AllocParameters<FKfComicCelPS::FParameters>();
	P->Input = GetScreenPassTextureViewportParameters(InputViewport);
	P->Output = GetScreenPassTextureViewportParameters(OutputViewport);
	P->InputTexture = SceneColor.Texture;
	P->InputSampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	P->CelParams = FVector4f((float)FMath::Max(0, KfComicCVars::Bands.GetValueOnRenderThread()), FMath::Clamp(KfComicCVars::Softness.GetValueOnRenderThread(), 0.f, 0.5f),
		FMath::Clamp(KfComicCVars::CelStrength.GetValueOnRenderThread(), 0.f, 1.f), FMath::Max(0.f, KfComicCVars::Saturation.GetValueOnRenderThread()));
	P->RenderTargets[0] = Output.GetRenderTargetBinding();
	AddDrawScreenPass(GraphBuilder, RDG_EVENT_NAME("KerfComic Cel"), View, OutputViewport, InputViewport, PixelShader, P);
	return MoveTemp(Output);
}
