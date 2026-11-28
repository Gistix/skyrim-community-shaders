#ifndef __RAYTRACED_VOLUMETRICS_HLSLI__
#define __RAYTRACED_VOLUMETRICS_HLSLI__

#include "Common/SharedData.hlsli"

// Ray-traced visibility volume produced by Creation Engine Raytracing (CERT).
// A camera-aligned froxel volume built the previous frame:
//   x = sun visibility
//   y = local light visibility ratio (shadowed / unshadowed in-scattering), multiply unshadowed local lighting by it
// Sampled by world position, so it reprojects from the frame it was built in.
namespace RaytracedVolumetrics
{
	static const uint FlagValid = 1u << 0;
	static const uint FlagFog = 1u << 1;
	static const uint FlagGodRays = 1u << 2;
	static const uint FlagParticles = 1u << 3;

	Texture3D<float2> Visibility : register(t99);

	bool IsEnabled(uint consumerFlag)
	{
		const uint flags = SharedData::raytracedVolumetricsSettings.Flags;
		return (flags & FlagValid) != 0 && (flags & consumerFlag) != 0;
	}

	// Manual trilinear filter: consumers have no sampler slot in common.
	float2 SampleTrilinear(float3 uvw)
	{
		uint3 size;
		Visibility.GetDimensions(size.x, size.y, size.z);

		const float3 texel = uvw * float3(size) - 0.5f;
		const int3 base = int3(floor(texel));
		const float3 f = texel - float3(base);
		const int3 maxTexel = int3(size) - 1;

		float2 result = 0.0f;
		[unroll] for (uint i = 0; i < 8; i++)
		{
			const int3 offset = int3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
			const int3 coord = clamp(base + offset, 0, maxTexel);
			const float3 w = lerp(1.0f - f, f, float3(offset));
			result += Visibility.Load(int4(coord, 0)) * (w.x * w.y * w.z);
		}
		return result;
	}

	// Volume coordinates of a world position. Returns false outside the volume.
	bool GetVolumeUVW(float3 absolutePositionWS, out float3 uvw)
	{
		uvw = 0.0f;

		const SharedData::RaytracedVolumetricsSettings settings = SharedData::raytracedVolumetricsSettings;

		const float4 clip = mul(settings.ViewProj, float4(absolutePositionWS - settings.CameraPosition, 1.0f));
		if (clip.w <= 0.0f)
			return false;

		const float3 ndc = clip.xyz / clip.w;
		const float2 uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;

		// CameraData: x far, y near, z far - near, w far * near
		const float viewDepth = settings.CameraData.w / (-ndc.z * settings.CameraData.z + settings.CameraData.x);
		const float slice = log2(max(viewDepth * settings.GridZParams.x + settings.GridZParams.y, 1e-6f)) * settings.GridZParams.z;

		// Depth is clamped: the volume ends at the fog distance, but its last slice is a better estimate
		// past it than falling back (unshadowed when path tracing, as there are no shadow maps).
		uvw = float3(uv, saturate(slice * settings.InvGridSizeZ));
		return all(uv >= 0.0f) && all(uv <= 1.0f);
	}

	// absolutePositionWS: world position (camera-relative position + FrameBuffer::CameraPosAdjust).
	bool Sample(float3 absolutePositionWS, out float2 visibility)
	{
		visibility = 1.0f;

		float3 uvw;
		if (!GetVolumeUVW(absolutePositionWS, uvw))
			return false;

		visibility = saturate(SampleTrilinear(uvw));
		return true;
	}

	// Hardware filtered variant, for consumers that have a linear clamp sampler bound.
	bool Sample(float3 absolutePositionWS, SamplerState linearClampSampler, out float2 visibility)
	{
		visibility = 1.0f;

		float3 uvw;
		if (!GetVolumeUVW(absolutePositionWS, uvw))
			return false;

		visibility = saturate(Visibility.SampleLevel(linearClampSampler, uvw, 0));
		return true;
	}
}

#endif  // __RAYTRACED_VOLUMETRICS_HLSLI__
