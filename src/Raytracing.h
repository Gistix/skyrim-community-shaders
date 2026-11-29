#pragma once

#include "Buffer.h"
#include "CreationEngineRaytracing.h"
#include "FeatureCategories.h"
#include "Features/OverlayFeature.h"
#include "Globals.h"
#include <EASTL/vector.h>
#include <d3d11.h>
#include <memory>
#include <winrt/base.h>

struct uint2
{
	uint32_t x = 0;
	uint32_t y = 0;

	bool operator==(const uint2&) const = default;
	bool operator!=(const uint2&) const = default;
};

/**
 * @brief Core feature integrating CreationEngineRaytracing hardware-accelerated ray tracing.
 */
struct Raytracing : OverlayFeature
{
public:
	// Metadata
	virtual std::string GetName() override { return "Raytracing"; }
	virtual std::string GetDisplayName() override { return T("feature.raytracing.name", "Raytracing"); }
	virtual std::string GetShortName() override { return "Raytracing"; }
	virtual std::string_view GetCategory() const override { return FeatureCategories::kRaytracing; }
	virtual bool IsCore() const override { return true; }
	virtual bool IsInMenu() const override { return true; }
	virtual bool DrawFailLoadMessage() const override { return false; }
	virtual ReleaseStage GetReleaseStage() const override { return ReleaseStage::Release; }

	// Effect/Water: Get3DFilteredShadow, ImageSpace: volumetric lighting generate CS.
	// Not gated on Available(): shaders compile before CERT initializes, flags in FeatureData decide at runtime.
	virtual std::string_view GetShaderDefineName() override { return "RAYTRACING"; }
	virtual bool HasShaderDefine(RE::BSShader::Type t) override
	{
		return t == RE::BSShader::Type::Effect || t == RE::BSShader::Type::Water || t == RE::BSShader::Type::ImageSpace;
	}

	virtual std::pair<std::string, std::vector<std::string>> GetFeatureSummary() override
	{
		return std::make_pair(
			"Raytracing integrates hardware-accelerated ray tracing via Creation Engine Raytracing (CERT).",
			std::vector<std::string>{
				"Hardware ray tracing pipeline integration",
				"Support for Global Illumination and Path Tracing modes"
			});
	}

	// Settings & UI
	virtual void RestoreDefaultSettings() override;
	virtual void LoadSettings(json& o_json) override;
	virtual void SaveSettings(json& o_json) override;
	virtual void DrawSettings() override;
	void DrawGeneralSettings();
	void DrawVolumetricSettings();
	void DrawDebugSettings();
	void DrawDebug() { DrawDebugSettings(); }
	void UpdateVRAMUsage();
	virtual bool IsOverlayVisible() const override { return Available() && settings.PerfOverlay != OverlayMode::None; }
	virtual void DrawOverlay() override;

	// Lifecycle
	virtual void Load() override;
	virtual void PostPostLoad() override;
	virtual void DataLoaded() override;

	void SetupResourcesPostDeferred();

	bool Available(bool a_initialized = true) const;
	bool InitializeCERaytracing();
	bool UpdateResolution();
	void UpdateSettings();
	CreationEngineRaytracing::Settings GetSettings() const;

	/**
	 * @brief Runs right after the shadow maps (before volumetric lighting and the world).
	 * Path tracing: all of CERT. Global Illumination / ray-traced shadows: CERT's Early phase (scene, TLAS,
	 * volumetric visibility); the rest runs from the shadow mask hook and Execute.
	 */
	void EarlyExecute();
	/** @brief CERT's Early phase ran this frame (GI / ray-traced shadows), camera and feature data are current. */
	bool earlyPhaseExecuted = false;
	/** @brief Shadows only (no CERT mode): ends the frame on the host side (post execution, overlay timings). */
	void FinishShadowsOnlyFrame();
	/** @brief Runs CERT (unless EarlyExecute already did this frame), then composites its output. */
	void Execute();
	void ExecuteCERT();
	void ExecuteComposite();
	bool earlyExecuted = false;

	/** @brief Composites the CERT GI result additively onto kMAIN. Runs after water. */
	void CompositeGI();

	CreationEngineRaytracing::Mode Mode() const;
	[[nodiscard]] bool IsRaytracingActive() const;
	bool IsPathTracing() const;
	bool IsPathTracingCull() const;
	bool IsGlobalIllumination() const;
	/** @brief Ray-traced shadow mask active: Shadows feature enabled, with Global Illumination or no CERT mode (not Path Tracing). */
	bool IsRaytracedShadows() const;
	/** @brief Light Limit Fix writes each light's effective radius back to its runtime data, which CERT reads. */
	void ProcessLLFLights() const;
	void UpdateJitter(float2 a_jitter);

	void GetRayReconstructionInputs(ID3D11Resource*& diffuseAlbedo, ID3D11Resource*& specularAlbedo,
		ID3D11Resource*& normalRoughness, ID3D11Resource*& specHitDist);

	static constexpr uint32_t SKY_CUBEMAP_SIZE = 256;
	static constexpr uint32_t SKY_HEMI_SIZE = SKY_CUBEMAP_SIZE * 2;
	static constexpr uint32_t WATER_FLOWMAP_SIZE = 320;

	void SetupSkyHemisphere();
	void SetupWaterFlowMap();
	void SetupSharedTextures();
	/** @brief Binds the skin detail normal for CERT; false while ray tracing is not initialized. */
	bool SetSkinDetailNormal(ID3D11Resource* a_resource);
	void SkyCubeToHemi() const;
	void CopyWaterFlowMap() const;
	void CompileShaders();

	enum struct OverlayMode
	{
		None,
		Simple,
		Complete,
		Extended
	};

	enum struct DisableReason
	{
		None,
		UnsupportedGPU,
		OutdatedDrivers,
		MissingPlugin,
		InitFailed,
	};

	struct Settings
	{
		OverlayMode PerfOverlay = OverlayMode::None;
		bool DisplaySceneGraphCounters = false;
		CreationEngineRaytracing::Settings CreationEngineRaytracingSettings;
		CreationEngineRaytracing::RendererSettings RendererSettings;

		// Consumers of CERT's ray-traced volumetric visibility volume
		bool VolumetricFog = true;
		bool VolumetricGodRays = true;
		bool VolumetricParticles = true;

		bool operator==(const Settings&) const = default;
	} settings;

	// Ray-traced volumetric visibility (CERT). Bound to kVolumetricVisibilitySlot for PS and CS.
	static constexpr uint32_t kVolumetricVisibilitySlot = 99;

	enum VolumetricFlags : uint32_t
	{
		VolumetricValid = 1 << 0,
		VolumetricFog = 1 << 1,
		VolumetricGodRays = 1 << 2,
		VolumetricParticles = 1 << 3,
	};

	/** @brief FeatureData (b6) payload, see Common/RaytracedVolumetrics.hlsli. */
	struct alignas(16) VolumetricsSharedData
	{
		float ViewProj[16] = {};
		float CameraData[4] = {};
		float CameraPosition[3] = {};
		uint32_t Flags = 0;
		float GridZParams[3] = {};
		float InvGridSizeZ = 0.0f;
	};
	STATIC_ASSERT_ALIGNAS_16(VolumetricsSharedData);

	VolumetricsSharedData GetCommonBufferData() const;

	/**
	 * @brief Activates the volume CERT just wrote. Called right after CERT's Execute, so passes later in
	 * the frame (god rays, particles) sample this frame's volume. It stays active into the next frame,
	 * where exponential height fog (which runs before Execute) samples it as last frame's volume.
	 */
	void FetchVolumetricVisibility();
	void ClearVolumetricVisibility();
	/** @brief Binds the active volume to kVolumetricVisibilitySlot (PS and CS). */
	void BindVolumetricVisibility() const;

	CreationEngineRaytracing::VolumetricVisibility activeVolumetricVisibility{};
	winrt::com_ptr<ID3D11ShaderResourceView> volumetricVisibilitySRVs[2];
	ID3D11Texture3D* volumetricVisibilityTextures[2] = { nullptr, nullptr };
	ID3D11ShaderResourceView* activeVolumetricVisibilitySRV = nullptr;

	ImVec2 Position = ImVec2(10.f, 10.f);
	bool PositionSet = false;
	eastl::vector<CreationEngineRaytracing::PassTiming> passTimings;
	eastl::vector<eastl::pair<eastl::string, eastl::vector<eastl::pair<eastl::string, uint64_t>>>> vramUsageData;
	bool vramUsageQueried = false;

	bool initialized = false;
	bool forcedDisabled = false;
	DisableReason disableReason = DisableReason::None;

	uint2 m_Resolution{ 0, 0 };

	eastl::unique_ptr<CreationEngineRaytracing> creationEngineRaytracing = nullptr;

	// Sky Hemisphere
	winrt::com_ptr<ID3D11Texture2D> skyHemisphere = nullptr;
	winrt::com_ptr<ID3D11ShaderResourceView> skyHemisphereSRV = nullptr;
	winrt::com_ptr<ID3D11UnorderedAccessView> skyHemisphereUAV = nullptr;
	winrt::com_ptr<ID3D11ComputeShader> cubeToHemiCS = nullptr;
	winrt::com_ptr<ID3D11SamplerState> samplerState = nullptr;
	RE::NiPointer<RE::TESWaterReflections> waterReflections = nullptr;

	// Water Flow Map
	winrt::com_ptr<ID3D11Texture2D> waterFlowMap = nullptr;
	winrt::com_ptr<ID3D11ShaderResourceView> waterFlowMapSRV = nullptr;
	winrt::com_ptr<ID3D11RenderTargetView> waterFlowMapRTV = nullptr;


	struct SharedTextureWrapper
	{
		CreationEngineRaytracing::SharedTexture texture;
		winrt::com_ptr<ID3D11ShaderResourceView> srv = nullptr;
	};

	SharedTextureWrapper sharedDepthTextures;
	SharedTextureWrapper sharedMotionVectorTextures;
	SharedTextureWrapper sharedMainTextures;

	struct alignas(16) ScreenData
	{
		uint2 Resolution;
		uint2 DynamicResolution;
	};
	static_assert(sizeof(ScreenData) % 16 == 0);

	std::unique_ptr<ConstantBuffer> screenCB = nullptr;
	std::unique_ptr<ScreenData> screenData = nullptr;

	winrt::com_ptr<ID3D11ComputeShader> ptCompositeCS = nullptr;
	winrt::com_ptr<ID3D11ComputeShader> giCompositeCS = nullptr;
	winrt::com_ptr<ID3D11VertexShader> copyDepthVS = nullptr;
	winrt::com_ptr<ID3D11PixelShader> copyDepthPS = nullptr;
	winrt::com_ptr<ID3D11BlendState> copyBlendState = nullptr;
	winrt::com_ptr<ID3D11RasterizerState> copyRasterizerState = nullptr;
	winrt::com_ptr<ID3D11DepthStencilState> depthStencilState = nullptr;

	void UpdateFeatureData();

	std::unique_ptr<CreationEngineRaytracing::FeatureData> featureData = nullptr;

	struct Hooks
	{
		struct Main_RenderWorld
		{
			static void thunk(bool a1)
			{
				auto& rt = globals::features::raytracing;
				// Shadows only still produces the ray-traced volume (fetched after ExecuteEarly)
				if (rt.loaded && !(rt.Available() && (rt.Mode() != CreationEngineRaytracing::Mode::None || rt.IsRaytracedShadows())))
					rt.ClearVolumetricVisibility();

				// Shadows only (no CERT mode): the shadow mask still needs this frame's camera and feature data
				if (rt.Available() && rt.Mode() == CreationEngineRaytracing::Mode::None && rt.IsRaytracedShadows() && !rt.earlyPhaseExecuted) {
					rt.UpdateFeatureData();
					rt.creationEngineRaytracing->UpdateCamera();
				}

				if (rt.Available() && rt.Mode() != CreationEngineRaytracing::Mode::None) {
					// Already done by EarlyExecute
					if (!rt.earlyExecuted && !rt.earlyPhaseExecuted) {
						rt.UpdateFeatureData();
						rt.SkyCubeToHemi();
						rt.creationEngineRaytracing->UpdateCamera();
					}

					// Clear render targets 
					if (rt.IsPathTracing()) {
						if (rt.IsPathTracingCull()) {
							auto renderer = globals::game::renderer;
							auto context = globals::d3d::context;

							// Clear Depth
							{
								auto depthStencils = renderer->GetDepthStencilData().depthStencils;
								auto& mainDepth = depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN];
								auto& mainDepthCopy = depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN_COPY];
								auto& zPrePassCopy = depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kPOST_ZPREPASS_COPY];

								context->ClearDepthStencilView(mainDepth.views[0], D3D11_CLEAR_DEPTH, 1.0f, 0u);
								context->ClearDepthStencilView(mainDepthCopy.views[0], D3D11_CLEAR_DEPTH, 1.0f, 0u);
								context->ClearDepthStencilView(zPrePassCopy.views[0], D3D11_CLEAR_DEPTH, 1.0f, 0u);
							}

							// Clear Motion Vector
							{
								auto renderTargets = renderer->GetRuntimeData().renderTargets;
								float clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
								context->ClearRenderTargetView(renderTargets[RE::RENDER_TARGETS::kMOTION_VECTOR].RTV, clearColor);
							}
						}
					}
				}

				func(a1);

				// Composite GI after the world (opaque + water) has rendered into kMAIN, so the
				// additive CERT result (reflections-only on water) lands on the final image.
				if (rt.loaded && !rt.forcedDisabled)
					rt.CompositeGI();
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct Main_RenderWaterEffects
		{
			static void thunk()
			{
				if (auto& rt = globals::features::raytracing; rt.loaded && !rt.forcedDisabled) {
					auto* tes = RE::TES::GetSingleton();
					if (tes->interiorCell) {
						if (tes->interiorCell->cellFlags.none(RE::TESObjectCELL::Flag::kHasWater))
							tes->interiorCell->cellFlags.set(true, RE::TESObjectCELL::Flag::kHasWater);

						rt.waterReflections->flags.set(true, RE::TESWaterReflections::Flags::kDirty);
					}
				}

				func();
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct CopyToWaterFlowmap
		{
			static void thunk(void* a1)
			{
				func(a1);

				auto& rt = globals::features::raytracing;
				if (!rt.initialized || rt.forcedDisabled)
					return;

				rt.CopyWaterFlowMap();
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		static void Install()
		{
			stl::detour_thunk<Main_RenderWorld>(REL::RelocationID(100424, 107142));

			stl::detour_thunk<Main_RenderWaterEffects>(REL::RelocationID(35561, 36560));
			stl::write_thunk_call<CopyToWaterFlowmap>(REL::RelocationID(35561, 36560).address() + REL::Relocate(0x202, 0x242));
		}
	};

	class BGSActorCellEventHandler : public RE::BSTEventSink<RE::BGSActorCellEvent>
	{
	public:
		virtual RE::BSEventNotifyControl ProcessEvent(const RE::BGSActorCellEvent* a_event, RE::BSTEventSource<RE::BGSActorCellEvent>*);

		static bool Register()
		{
			static BGSActorCellEventHandler singleton;

			auto* player = RE::PlayerCharacter::GetSingleton();
			player->AsBGSActorCellEventSource()->AddEventSink(&singleton);

			logger::info("Registered {}", typeid(singleton).name());

			return true;
		}
	};
};