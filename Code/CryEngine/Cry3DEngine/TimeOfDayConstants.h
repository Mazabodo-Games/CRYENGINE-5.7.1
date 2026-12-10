// Copyright 2018-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <Cry3DEngine/ITimeOfDay.h>

//Environment preset settings, that are not dependent of time change

struct SunImpl : public ITimeOfDay::Sun
{
	SunImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
};

struct MoonImpl : public ITimeOfDay::Moon
{
	MoonImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
};

struct SkyImpl : public ITimeOfDay::Sky
{
	SkyImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
};

struct WindImpl : public ITimeOfDay::Wind
{
	WindImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
};

struct CloudShadowsImpl : public ITimeOfDay::CloudShadows
{
	CloudShadowsImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
};

struct ColorGradingImpl : public ITimeOfDay::ColorGrading
{
	ColorGradingImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
};

struct TotalIllumImpl : public ITimeOfDay::TotalIllum
{
	TotalIllumImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
};

// Code Modification - Preset Ray Tracing Quality: Store renderer tuning with the environment preset.
struct SReflectionQualityPreset
{
	bool authored = false;
	// Code Modification - RT Backend Console Only: Hardware rays are a device choice, not a level setting; r_RT_Reflections_Backend
	// (default 1, falls back to software where unsupported) decides it, so presets no longer store or write it.
	// End of Code Modification - RT Backend Console Only
	float rayDistance = 32.0f;
	float cameraDistance = 32.0f;
	float minSmoothness = 0.4f;
	float resolutionScale = 0.5f;
	int samples = 1;
	int denoiser = 2;
	float roughnessReduction = 1.0f;
	// Code Modification - Environment RT Menu Parity: The level stores the same reflection rows as the Performance Debug menu.
	// Defaults equal the registered console values, so presets saved before these fields existed keep the current behavior.
	bool characters = true;               // r_RT_Reflections_DynamicGeometry
	bool vegetation = true;               // r_RT_Reflections_Vegetation
	float mirrorBounces = 0.0f;           // r_RT_Reflections_HitSpecular, 0..12
	bool environmentAtUnresolved = true;  // r_RT_Reflections_HitEnvironmentFallback
	float voxelFallback = 0.0f;           // r_RT_Reflections_VoxelFallback
	bool sunShadows = true;               // r_RT_Reflections_SunShadowRay
	// End of Code Modification - Environment RT Menu Parity
	// Code Modification - NRD Denoiser Rows: Denoiser 3 settings, shown only with that denoiser; they change nothing in the others.
	// Defaults equal the registered console values.
	int nrdHistoryFrames = 30;            // r_RT_Reflections_Denoiser_NRD_HistoryFrames
	int nrdFastHistoryFrames = 6;         // r_RT_Reflections_Denoiser_NRD_FastHistoryFrames
	float nrdBlurRadius = 50.0f;          // r_RT_Reflections_Denoiser_NRD_BlurRadius
	int nrdSpatialPasses = 5;             // r_RT_Reflections_Denoiser_NRD_SpatialPasses
	float nrdAntilagReset = 0.5f;         // r_RT_Reflections_Denoiser_NRD_AntilagReset
	float nrdAntilagSigma = 4.5f;         // r_RT_Reflections_Denoiser_NRD_AntilagThreshold
	float nrdMovingHitHistory = 0.2f;     // r_RT_Reflections_Denoiser_NRD_CharacterHistory
	bool nrdMovingHitTrail = true;        // r_RT_Reflections_Denoiser_NRD_CharacterTrail
	float nrdCharacterStillHistory = 0.8f; // r_RT_Reflections_Denoiser_NRD_CharacterStillHistory (Code Modification - RT Reflection NRD Character Still History)
	// End of Code Modification - NRD Denoiser Rows
	// Code Modification - Progressive Denoiser Rows: Denoiser 2 settings, shown only with that denoiser. Defaults equal the console values.
	// Code Modification - Denoiser 2 Low Ghosting Defaults: match the console defaults.
	float progressiveStillFrames = 8.0f;    // r_RT_Reflections_Denoiser_2_StillFrames
	float progressiveMovingFrames = 2.0f;   // r_RT_Reflections_Denoiser_2_MovingFrames
	float progressiveMirrorBlend = 0.5f;    // r_RT_Reflections_Denoiser_2_MirrorBlend
	// End of Code Modification - Denoiser 2 Low Ghosting Defaults
	bool progressiveMirrorHistory = false;  // r_RT_Reflections_Denoiser_2_MirrorHistory
	bool progressiveMotionDenoise = false;  // r_RT_Reflections_Denoiser_2_MotionDenoise
	// End of Code Modification - Progressive Denoiser Rows

	void Serialize(Serialization::IArchive& ar);
	void Apply() const;
	static SReflectionQualityPreset FromConsole();
	bool operator==(const SReflectionQualityPreset& other) const;
};
// End of Code Modification - Preset Ray Tracing Quality

struct TotalIllumAdvImpl : public ITimeOfDay::TotalIllumAdv
{
	TotalIllumAdvImpl();
	void ResetVariables();
	void Serialize(Serialization::IArchive& ar);
	// Code Modification - Preset Ray Tracing Quality: Keep settings inside the preset constants archive.
	SReflectionQualityPreset reflectionQuality;
};

struct STimeOfDayConstants : public ITimeOfDay::IConstants
{
	STimeOfDayConstants();

	virtual ITimeOfDay::Sun& GetSunParams() override;
	virtual ITimeOfDay::Moon& GetMoonParams() override;
	virtual ITimeOfDay::Sky& GetSkyParams() override;
	virtual ITimeOfDay::Wind& GetWindParams() override;
	virtual ITimeOfDay::CloudShadows& GetCloudShadowsParams() override;
	virtual ITimeOfDay::ColorGrading& GetColorGradingParams() override;
	virtual ITimeOfDay::TotalIllum& GetTotalIlluminationParams() override;
	virtual ITimeOfDay::TotalIllumAdv& GetTotalIlluminationAdvParams() override;

	virtual void Serialize(Serialization::IArchive& ar) override;
	virtual void Reset() override;

	SunImpl           sun;
	MoonImpl          moon;
	SkyImpl           sky;
	WindImpl          wind;
	CloudShadowsImpl  cloudShadows;
	ColorGradingImpl  colorGrading;
	TotalIllumImpl    totalIllumination;
	TotalIllumAdvImpl totalIlluminationAdvanced;
};
