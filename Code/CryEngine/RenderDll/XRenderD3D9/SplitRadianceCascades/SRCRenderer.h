// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Split Radiance Cascades: Native compute backend for Probe GI method 3.
// The host (ProbeGIHost.inl) prepares the G-buffer inputs, scene bindings and lights exactly as for the other
// Probe GI methods and composes the result; this backend only replaces the diffuse transport.
#pragma once

#include "../ProbeGI/DX11/ProbeGIDX11.h"
#include <memory>
#include <string>

namespace SplitRadianceCascades
{
// Sky colors before the Probe GI sky scale, so this method can light misses independently of e_ti_ProbeGI_SkyScale.
struct SkyInputs
{
	ProbeGI::Vec3 top, bottom;
};

struct FrameStats
{
	uint32_t probes[5] = {};
	uint32_t overflow = 0, rays = 0, deposits = 0;
	bool valid = false;
};

// Code Modification - GI Shader Prewarm: Compiles this backend's compute shaders into the bytecode cache without a device;
// safe on a worker thread, cancel is polled between shaders.
bool PrewarmShaders(int performanceLevel, const volatile bool* cancel, std::string& error);
// End of Code Modification - GI Shader Prewarm

class Renderer
{
public:
	Renderer();
	~Renderer();
	Renderer(const Renderer&) = delete;
	Renderer& operator=(const Renderer&) = delete;

	// Call on the immediate render context between passes, like ProbeGI::DX11::Renderer::Render.
	// Reads its settings from the e_ti_SRC_* console variables every frame.
	bool Render(ID3D11Device* device, ID3D11DeviceContext* context,
	            const ProbeGI::DX11::SceneBindings& scene, const ProbeGI::DX11::Lighting& lighting,
	            const ProbeGI::DX11::ViewInputs& view, const SkyInputs& sky, uint64_t frame, std::string& error);
	ID3D11Texture2D* GetOutputTexture() const;
	const FrameStats& GetStats() const;

	// Code Modification - SRC Reflection Field: RT reflection hits read the bounce cache (cascade 0 irradiance, E / pi,
	// keyed by world-space probe cell), so the cache lives in a buffer the host allocates and the reflection pass can bind.
	// Without an allocator the cache stays a private buffer, as before.
	void SetBounceCacheAllocator(ProbeGI::DX11::FieldBufferAllocator allocate, void* context);
	// Placement the cache keys were built with in the last rendered frame; false while there is no cache or no rendered frame.
	struct ReflectionLookup
	{
		ID3D11Buffer* cache = nullptr; // uint4 entries: hash 1, hash 2, half rgb, frame; the entry count is a power of two
		float camera[3] = {};
		float spacing = 0, lodDistance = 0, lodBlend = 0, rayBias = 0;
		uint32_t maxLod = 0;
	};
	bool GetReflectionLookup(ReflectionLookup& lookup) const;
	// End of Code Modification - SRC Reflection Field

private:
	struct Impl;
	std::unique_ptr<Impl> m;
	// Code Modification - SRC Reflection Field: kept outside Impl, which is recreated on a device change.
	ProbeGI::DX11::FieldBufferAllocator bounceCacheAllocate = nullptr;
	void* bounceCacheAllocateContext = nullptr;
	// End of Code Modification - SRC Reflection Field
};
}
// End of Code Modification - Split Radiance Cascades
