#pragma once

#include "CreationEngineRaytracing.h"
#include "Feature.h"
#include "FeatureCategories.h"

/**
 * @brief Ray-traced replacement for the engine shadow mask (kSHADOW_MASK).
 *
 * CERT traces one shadow ray per mask channel (sun and local shadow lights, by BSShadowLight::maskIndex)
 * and writes the engine's shadow mask directly, so every consumer (Lighting, Grass, Light Limit Fix's
 * shadowLightIndex) keeps working unchanged. Runs with Global Illumination, or standalone when no
 * ray-traced lighting mode is enabled. Path Tracing does its own shadows.
 */
struct RaytracedShadows : Feature
{
public:
	// Metadata
	virtual std::string GetName() override { return "Raytraced Shadows"; }
	virtual std::string GetDisplayName() override { return T("feature.raytraced_shadows.name", "Shadows"); }
	virtual std::string GetShortName() override { return "RaytracedShadows"; }
	virtual std::string_view GetCategory() const override { return FeatureCategories::kRaytracing; }
	virtual bool IsCore() const override { return false; }
	virtual bool IsInMenu() const override { return true; }
	virtual ReleaseStage GetReleaseStage() const override { return ReleaseStage::Alpha; }

	virtual std::pair<std::string, std::vector<std::string>> GetFeatureSummary() override
	{
		return std::make_pair(
			"Replaces the engine's shadow mask with hardware ray-traced shadows for the sun and shadow-casting lights.",
			std::vector<std::string>{
				"Ray-traced sun and local light shadows",
				"Works with Light Limit Fix shadow casters",
				"Runs with Global Illumination or on its own" });
	}

	struct Settings
	{
		bool Enabled = true;

		bool operator==(const Settings&) const = default;
	} settings;

	virtual void Load() override;
	virtual void RestoreDefaultSettings() override;
	virtual void LoadSettings(json& o_json) override;
	virtual void SaveSettings(json& o_json) override;
	virtual void DrawSettings() override;

	/** @brief Feature enabled and CERT available; the mode (no Path Tracing) is checked by Raytracing. */
	bool Available() const;

	/** @brief Ray-traced shadows were written to kSHADOW_MASK this frame. */
	bool activeThisFrame = false;

	/** @brief Called in place of the engine shadow mask render. Returns false to fall back to vanilla. */
	bool RenderShadowMask();

	struct Hooks
	{
		struct Main_RenderShadowmasks
		{
			static void thunk(bool a1);
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// kSHADOW_MASK needs UAV access so CERT can write it directly.
		struct CreateRenderTarget_ShadowMask
		{
			static void thunk(RE::BSGraphics::Renderer* This, RE::RENDER_TARGETS::RENDER_TARGET a_target, RE::BSGraphics::RenderTargetProperties* a_properties);
			static inline REL::Relocation<decltype(thunk)> func;
		};

		static void Install();
	};
};
