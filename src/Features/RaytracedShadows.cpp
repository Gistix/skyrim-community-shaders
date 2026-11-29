#include "Features/RaytracedShadows.h"

#include "Globals.h"
#include "Menu.h"
#include "Raytracing.h"
#include "State.h"

#define I18N_KEY_PREFIX "feature.raytraced_shadows."

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(
	RaytracedShadows::Settings,
	Enabled)

void RaytracedShadows::Load()
{
	Hooks::Install();
}

void RaytracedShadows::RestoreDefaultSettings()
{
	settings = {};
}

void RaytracedShadows::LoadSettings(json& o_json)
{
	settings = o_json;
	globals::features::raytracing.UpdateSettings();
}

void RaytracedShadows::SaveSettings(json& o_json)
{
	o_json = settings;
}

bool RaytracedShadows::Available() const
{
	return loaded && settings.Enabled;
}

void RaytracedShadows::DrawSettings()
{
	auto& rt = globals::features::raytracing;

	if (!rt.loaded) {
		ImGui::TextColored(globals::menu->GetTheme().StatusPalette.Error, "%s",
			T(TKEY("requires_raytracing_feature"), "Raytracing feature is not loaded."));
		return;
	}

	if (!rt.Available(false)) {
		ImGui::TextColored(globals::menu->GetTheme().StatusPalette.Error, "%s",
			T(TKEY("requires_raytracing"), "Creation Engine Raytracing runtime is not available, check the Raytracing feature."));
		return;
	}

	auto settingsBefore = settings;

	ImGui::Checkbox(T(TKEY("enabled"), "Enabled"), &settings.Enabled);

	if (rt.IsPathTracing())
		ImGui::TextDisabled("%s", T(TKEY("path_tracing_active"), "Path Tracing is active and traces its own shadows."));
	else if (settings.Enabled && !activeThisFrame)
		ImGui::TextDisabled("%s", T(TKEY("inactive"), "Not active this frame, the engine shadow mask is used."));

	ImGui::TextDisabled("%s", T(TKEY("backend_note"), "Requires the Vulkan (DXVK) backend."));

	if (settingsBefore != settings)
		rt.UpdateSettings();
}

bool RaytracedShadows::RenderShadowMask()
{
	activeThisFrame = false;

	auto& rt = globals::features::raytracing;
	if (!rt.Available() || !rt.IsRaytracedShadows())
		return false;

	auto* cert = rt.creationEngineRaytracing.get();
	if (!cert || !cert->ExecuteShadowMask)
		return false;

	// CERT writes kSHADOW_MASK through UAV access (CreateRenderTarget_ShadowMask)
	auto& shadowMask = globals::game::renderer->GetRuntimeData().renderTargets[RE::RENDER_TARGET::kSHADOW_MASK];
	if (!shadowMask.texture || !shadowMask.UAV)
		return false;

	// Raytracing::EarlyExecute already ran CERT's Early phase (scene, TLAS, volumetrics) this frame;
	// CERT runs it here instead if it did not.
	if (!rt.earlyPhaseExecuted)
		rt.ProcessLLFLights();

	activeThisFrame = cert->ExecuteShadowMask();
	return activeThisFrame;
}

void RaytracedShadows::Hooks::Main_RenderShadowmasks::thunk(bool a1)
{
	// After the z-prepass, before opaque geometry samples the mask
	const bool rendered = globals::features::raytracedShadows.RenderShadowMask();

	// Shadows only: CERT has no later Execute this frame, so finish it here (overlay timings included)
	auto& rt = globals::features::raytracing;
	if (rt.Available() && rt.Mode() == CreationEngineRaytracing::Mode::None && (rt.earlyPhaseExecuted || rendered))
		rt.FinishShadowsOnlyFrame();

	if (rendered)
		return;

	func(a1);
}

void RaytracedShadows::Hooks::CreateRenderTarget_ShadowMask::thunk(RE::BSGraphics::Renderer* This, RE::RENDER_TARGETS::RENDER_TARGET a_target, RE::BSGraphics::RenderTargetProperties* a_properties)
{
	// Modify in place and restore so chained hooks keep a stable pointer.
	const auto saved = *a_properties;
	globals::state->ModifyRenderTarget(a_target, *a_properties);
	func(This, a_target, a_properties);
	*a_properties = saved;
}

void RaytracedShadows::Hooks::Install()
{
	stl::detour_thunk<Main_RenderShadowmasks>(REL::RelocationID(100422, 107140));

	// CreateRenderTarget(kSHADOW_MASK) in BSShaderRenderTargets::Create. Vanilla creates it as
	// R8G8B8A8_UNORM without UAV access.
	stl::write_thunk_call<CreateRenderTarget_ShadowMask>(REL::RelocationID(100458, 107175).address() + REL::Relocate(0x555, 0x554));
}
