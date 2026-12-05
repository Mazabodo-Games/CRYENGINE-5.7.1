// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <CryCore/BaseTypes.h>
#include <CryCore/Platform/platform.h>
#include <CryMath/Cry_Vector3.h>
#include <CryMath/ISplines.h>
#include <CryNetwork/SerializeFwd.h>
#include <CrySerialization/Forward.h>
#include <CryString/CryString.h>
#include <functional> // Code Modification - Property Reset

struct SBezierKey;
class XmlNodeRef;

//! Interface to the Time Of Day functionality.
struct ITimeOfDay
{
	// WARNING #1: removing an enum from this list will break the backwards compatibility
	// as serialization library will not be able to handle it nicely
	// if param becomes deprecated, put it after PARAM_TOTAL
	// WARNING #2: when changing this enum, please bump the sCurrentVersion in EnvironmentPreset.cpp
	enum ETimeOfDayParamID
	{
		PARAM_SUN_COLOR,
		PARAM_SUN_INTENSITY,
		PARAM_SUN_SPECULAR_MULTIPLIER,

		PARAM_SKYBOX_ANGLE,
		PARAM_SKYBOX_STRETCHING,
		PARAM_SKYBOX_COLOR,
		PARAM_SKYBOX_INTENSITY,
		PARAM_SKYBOX_FILTER,
		PARAM_SKYBOX_OPACITY,

		PARAM_FOG_COLOR,
		PARAM_FOG_COLOR_MULTIPLIER,
		PARAM_VOLFOG_HEIGHT,
		PARAM_VOLFOG_DENSITY,
		PARAM_FOG_COLOR2,
		PARAM_FOG_COLOR2_MULTIPLIER,
		PARAM_VOLFOG_HEIGHT2,
		PARAM_VOLFOG_DENSITY2,
		PARAM_VOLFOG_HEIGHT_OFFSET,

		PARAM_FOG_RADIAL_COLOR,
		PARAM_FOG_RADIAL_COLOR_MULTIPLIER,
		PARAM_VOLFOG_RADIAL_SIZE,
		PARAM_VOLFOG_RADIAL_LOBE,

		PARAM_VOLFOG_FINAL_DENSITY_CLAMP,

		PARAM_VOLFOG_GLOBAL_DENSITY,
		PARAM_VOLFOG_RAMP_START,
		PARAM_VOLFOG_RAMP_END,
		PARAM_VOLFOG_RAMP_INFLUENCE,

		PARAM_VOLFOG_SHADOW_DARKENING,
		PARAM_VOLFOG_SHADOW_DARKENING_SUN,
		PARAM_VOLFOG_SHADOW_DARKENING_AMBIENT,
		PARAM_VOLFOG_SHADOW_RANGE,

		PARAM_VOLFOG2_HEIGHT,
		PARAM_VOLFOG2_DENSITY,
		PARAM_VOLFOG2_HEIGHT2,
		PARAM_VOLFOG2_DENSITY2,
		PARAM_VOLFOG2_GLOBAL_DENSITY,
		PARAM_VOLFOG2_RAMP_START,
		PARAM_VOLFOG2_RAMP_END,
		PARAM_VOLFOG2_COLOR1,
		PARAM_VOLFOG2_ANISOTROPIC1,
		PARAM_VOLFOG2_COLOR2,
		PARAM_VOLFOG2_ANISOTROPIC2,
		PARAM_VOLFOG2_BLEND_FACTOR,
		PARAM_VOLFOG2_BLEND_MODE,
		PARAM_VOLFOG2_COLOR,
		PARAM_VOLFOG2_ANISOTROPIC,
		PARAM_VOLFOG2_RANGE,
		PARAM_VOLFOG2_INSCATTER,
		PARAM_VOLFOG2_EXTINCTION,
		PARAM_VOLFOG2_GLOBAL_FOG_VISIBILITY,
		PARAM_VOLFOG2_FINAL_DENSITY_CLAMP,

		PARAM_SKYLIGHT_SUN_INTENSITY,
		PARAM_SKYLIGHT_SUN_INTENSITY_MULTIPLIER,

		PARAM_SKYLIGHT_KM,
		PARAM_SKYLIGHT_KR,
		PARAM_SKYLIGHT_G,

		PARAM_SKYLIGHT_WAVELENGTH_R,
		PARAM_SKYLIGHT_WAVELENGTH_G,
		PARAM_SKYLIGHT_WAVELENGTH_B,

		PARAM_NIGHSKY_HORIZON_COLOR,
		PARAM_NIGHSKY_HORIZON_COLOR_MULTIPLIER,
		PARAM_NIGHSKY_ZENITH_COLOR,
		PARAM_NIGHSKY_ZENITH_COLOR_MULTIPLIER,
		PARAM_NIGHSKY_ZENITH_SHIFT,

		PARAM_NIGHSKY_START_INTENSITY,

		PARAM_NIGHSKY_MOON_COLOR,
		PARAM_NIGHSKY_MOON_COLOR_MULTIPLIER,
		PARAM_NIGHSKY_MOON_INNERCORONA_COLOR,
		PARAM_NIGHSKY_MOON_INNERCORONA_COLOR_MULTIPLIER,
		PARAM_NIGHSKY_MOON_INNERCORONA_SCALE,
		PARAM_NIGHSKY_MOON_OUTERCORONA_COLOR,
		PARAM_NIGHSKY_MOON_OUTERCORONA_COLOR_MULTIPLIER,
		PARAM_NIGHSKY_MOON_OUTERCORONA_SCALE,

		PARAM_CLOUDSHADING_SUNLIGHT_MULTIPLIER,
		PARAM_CLOUDSHADING_SKYLIGHT_MULTIPLIER,
		PARAM_CLOUDSHADING_SUNLIGHT_CUSTOM_COLOR,
		PARAM_CLOUDSHADING_SUNLIGHT_CUSTOM_COLOR_MULTIPLIER,
		PARAM_CLOUDSHADING_SUNLIGHT_CUSTOM_COLOR_INFLUENCE,

		PARAM_VOLCLOUD_GLOBAL_DENSITY,
		PARAM_VOLCLOUD_HEIGHT,
		PARAM_VOLCLOUD_THICKNESS,
		PARAM_VOLCLOUD_CLOUD_EDGE_TURBULENCE,
		PARAM_VOLCLOUD_CLOUD_EDGE_THRESHOLD,
		PARAM_VOLCLOUD_SUN_SINGLE_SCATTERING,
		PARAM_VOLCLOUD_SUN_LOW_ORDER_SCATTERING,
		PARAM_VOLCLOUD_SUN_LOW_ORDER_SCATTERING_ANISTROPY,
		PARAM_VOLCLOUD_SUN_HIGH_ORDER_SCATTERING,
		PARAM_VOLCLOUD_SKY_LIGHTING_SCATTERING,
		PARAM_VOLCLOUD_GOUND_LIGHTING_SCATTERING,
		PARAM_VOLCLOUD_GROUND_LIGHTING_ALBEDO,
		PARAM_VOLCLOUD_MULTI_SCATTERING_ATTENUATION,
		PARAM_VOLCLOUD_MULTI_SCATTERING_PRESERVATION,
		PARAM_VOLCLOUD_POWDER_EFFECT,
		PARAM_VOLCLOUD_ABSORPTION,
		PARAM_VOLCLOUD_ATMOSPHERIC_ALBEDO,
		PARAM_VOLCLOUD_ATMOSPHERIC_SCATTERING,
		PARAM_VOLCLOUD_WIND_INFLUENCE,

		PARAM_SUN_SHAFTS_VISIBILITY,
		PARAM_SUN_RAYS_VISIBILITY,
		PARAM_SUN_RAYS_ATTENUATION,
		PARAM_SUN_RAYS_SUNCOLORINFLUENCE,
		PARAM_SUN_RAYS_CUSTOMCOLOR,

		PARAM_OCEANFOG_COLOR,
		PARAM_OCEANFOG_COLOR_MULTIPLIER,
		PARAM_OCEANFOG_DENSITY,

		PARAM_SKYBOX_MULTIPLIER,

		PARAM_HDR_FILMCURVE_SHOULDER_SCALE,
		PARAM_HDR_FILMCURVE_LINEAR_SCALE,
		PARAM_HDR_FILMCURVE_TOE_SCALE,
		PARAM_HDR_FILMCURVE_WHITEPOINT,

		PARAM_HDR_COLORGRADING_COLOR_SATURATION,
		PARAM_HDR_COLORGRADING_COLOR_BALANCE,

		PARAM_HDR_EYEADAPTATION_SCENEKEY,
		PARAM_HDR_EYEADAPTATION_MIN_EXPOSURE,
		PARAM_HDR_EYEADAPTATION_MAX_EXPOSURE,
		PARAM_HDR_EYEADAPTATION_EV_MIN,
		PARAM_HDR_EYEADAPTATION_EV_MAX,
		PARAM_HDR_EYEADAPTATION_EV_AUTO_COMPENSATION,
		PARAM_HDR_BLOOM_AMOUNT,

		PARAM_COLORGRADING_FILTERS_GRAIN,
		PARAM_COLORGRADING_FILTERS_PHOTOFILTER_COLOR,
		PARAM_COLORGRADING_FILTERS_PHOTOFILTER_DENSITY,

		PARAM_COLORGRADING_DOF_FOCUSRANGE,
		PARAM_COLORGRADING_DOF_BLURAMOUNT,

		PARAM_SHADOWSC0_BIAS,
		PARAM_SHADOWSC0_SLOPE_BIAS,
		PARAM_SHADOWSC1_BIAS,
		PARAM_SHADOWSC1_SLOPE_BIAS,
		PARAM_SHADOWSC2_BIAS,
		PARAM_SHADOWSC2_SLOPE_BIAS,
		PARAM_SHADOWSC3_BIAS,
		PARAM_SHADOWSC3_SLOPE_BIAS,
		PARAM_SHADOWSC4_BIAS,
		PARAM_SHADOWSC4_SLOPE_BIAS,
		PARAM_SHADOWSC5_BIAS,
		PARAM_SHADOWSC5_SLOPE_BIAS,
		PARAM_SHADOWSC6_BIAS,
		PARAM_SHADOWSC6_SLOPE_BIAS,
		PARAM_SHADOWSC7_BIAS,
		PARAM_SHADOWSC7_SLOPE_BIAS,

		PARAM_SHADOW_JITTERING,

		PARAM_HDR_DYNAMIC_POWER_FACTOR,
		PARAM_TERRAIN_OCCL_MULTIPLIER,
		PARAM_GI_MULTIPLIER,
		PARAM_SUN_COLOR_MULTIPLIER,


		PARAM_TOTAL
	};

	struct SPresetInfo
	{
		const char* szName;
		bool        isCurrent;
		bool        isDefault;
	};

	enum EVariableType
	{
		TYPE_FLOAT,
		TYPE_COLOR
	};

	struct SVariableInfo
	{
		const char*   szName;               //!< Variable name.
		const char*   szDisplayName;        //!< Variable user readable name.
		const char*   szGroup;              //!< Group name.
		int           nParamId;
		EVariableType type;
		float         fValue[3];            //!< Value of the variable (3 needed for color type).
	};

	struct SAdvancedInfo
	{
		float fStartTime;
		float fEndTime;
		float fAnimSpeed;
	};

	// Non-dependent on time of a day parameters. Stored per-preset
	struct Sun
	{
		float latitude;
		float longitude;
		bool  sunLinkedToTOD;
	};

	struct Moon
	{
		float  latitude;
		float  longitude;
		float  size;
		string texture;
	};

	struct Sky
	{
		string materialDefSpec;
		string materialLowSpec;
	};

	struct Wind
	{
		Vec3     windVector;
		bool     breezeGenerationEnabled;
		float    breezeStrength;
		float    breezeVariance;
		float    breezeLifeTime;
		unsigned breezeCount;
		float    breezeRadius;
		float    breezeSpawnRadius;
		float    breezeSpread;
		float    breezeMovementSpeed;
		float    breezeAwakeThreshold;
		float    breezeFixedHeight;
	};

	struct CloudShadows
	{
		string texture;
		Vec3   speed;
		float  tiling;
		float  brightness;
		bool   invert;
	};

	struct ColorGrading
	{
		bool   useTexture;
		string texture;
	};
	
	struct TotalIllum
	{
		bool  active;
		float injectionMultiplier;
		float skyColorMultiplier;
		float useTodSkyColor;
		float specularAmplifier;
		float diffuseBias;
		float coneMaxLength;
		float ssaoAmount;
		float minNodeSize;
		bool  updateGeometry;
		int   lowSpecMode;
	};

	//Advanced params
	struct TotalIllumAdv
	{
		int   integrationMode;
		float portalsDeform;
		float portalsInject;
		float diffuseAmplifier;
		bool  specularFromDiffuse;
		int   numberOfBounces;
		float saturation;
		float propagationBooster;
		float diffuseConeWidth;
		bool  updateLighting;
		bool  halfResKernelPrimary;
		bool  halfresKernelSecondary;
		bool  useLightProbes;
		float voxelizationLodRatio;
		int   voxelizationMapBorder;
		int   voxelPoolResolution;
		float objectsMaxViewDistance;
		int   sunRSMInject;
		float SSDepthTrace;
		bool  shadowsFromSun;
		float shadowsSoftness;
		bool  shadowsFromHeightmap;
		bool  troposphere_Active;
		float troposphere_Brightness;
		float troposphere_Density;
		bool  analyticalOccluders;
		bool  analyticalGI;
		bool  traceVoxels;
		bool  streamVoxels;
		float translucentBrightness;
		float pointLightsBias;
		float highGlossOcclusion;
		bool  rtActive;
		float rtMaxDistRay;
		float rtMaxDistCam;
		float rtMinGloss;
		float rtMinRefl;
		// Code Modification - SVOGI Dynamic Sky Environment: Level settings of the reflected sky and clouds.
		bool  reflectSkyClouds;
		int   reflectSkyCloudsQuality;
		float reflectSkyCloudsBrightness;
		// End of Code Modification - SVOGI Dynamic Sky Environment
		// Code Modification - SVOGI Reflection Fog: Level setting that puts the fog of the level into the reflections.
		bool  reflectFog;
		// End of Code Modification - SVOGI Reflection Fog
		// Code Modification - SVOGI Volumetric Cloud Shadows: Level setting that lets the volumetric clouds shadow GI and reflections.
		bool  volumetricCloudShadows;
		// End of Code Modification - SVOGI Volumetric Cloud Shadows
	};

	//! Access to variables that control time of the day appearance.
	struct IVariables
	{
		virtual ~IVariables() {}

		virtual int  GetVariableCount() = 0;
		virtual bool GetVariableInfo(int nIndex, ITimeOfDay::SVariableInfo& varInfo) = 0;

		virtual void SetVariableValue(int nIndex, float fValue[3]) = 0;

		//! Editor interface.
		virtual bool InterpolateVarInRange(int nIndex, float fMin, float fMax, unsigned int nCount, Vec3* resultArray) const = 0;
		virtual uint GetSplineKeysCount(int nIndex, int nSpline) const = 0;
		virtual bool GetSplineKeysForVar(int nIndex, int nSpline, SBezierKey* keysArray, unsigned int keysArraySize) const = 0;
		virtual bool SetSplineKeysForVar(int nIndex, int nSpline, const SBezierKey* keysArray, unsigned int keysArraySize) = 0;
		virtual bool UpdateSplineKeyForVar(int nIndex, int nSpline, float fTime, float newValue) = 0;

		virtual void Reset() = 0;
	};

	//! Constant data, that is not dependent on time change
	struct IConstants
	{
		virtual ~IConstants() {}

		virtual Sun&           GetSunParams() = 0;
		virtual Moon&          GetMoonParams() = 0;
		virtual Sky&           GetSkyParams() = 0;
		virtual Wind&          GetWindParams() = 0;
		virtual CloudShadows&  GetCloudShadowsParams() = 0;
		virtual ColorGrading&  GetColorGradingParams() = 0;
		virtual TotalIllum&    GetTotalIlluminationParams() = 0;
		virtual TotalIllumAdv& GetTotalIlluminationAdvParams() = 0;

		virtual void           Serialize(Serialization::IArchive& ar) = 0;
		virtual void           Reset() = 0;
	};

	struct IPreset
	{
		virtual ~IPreset() {}

		virtual IVariables& GetVariables() = 0;
		virtual IConstants& GetConstants() = 0;
		virtual void        Reset() = 0;
	};

	struct IListener
	{
		enum class EChangeType
		{
			DefaultPresetChanged,
			CurrentPresetChanged,
			PresetAdded,
			PresetRemoved,
			PresetLoaded,
		};

		virtual ~IListener() {}
		virtual void OnChange(const EChangeType changeType, const char* const szPresetName) = 0;
	};

	// <interfuscator:shuffle>
	virtual ~ITimeOfDay(){}

	//! Returns the number of presets used by the current active level.
	virtual int GetPresetCount() const = 0;

	//! Fills in information about the presets used by the active level.
	//! \sa GetPresetCount
	virtual bool GetPresetsInfos(SPresetInfo* resultArray, unsigned int arraySize) const = 0;

	//! There is always a current preset. Even if the user preset and level are not loaded, there is always a build-in default preset.
	virtual IPreset&    GetCurrentPreset() = 0;
	virtual const char* GetCurrentPresetName() const = 0;

	//! Applies this preset if the preset has been preloaded for the current level.
	virtual bool SetCurrentPreset(const char* szPresetName) = 0;

	//! Sets this preset as the default for the current level, if the preset has been already loaded.
	//! It also applies the specified preset as the current one.
	virtual bool        SetDefaultPreset(const char* szPresetName) = 0;
	virtual const char* GetDefaultPresetName() const = 0;

	//! Adds a new preset with a default values to the list of presets of the active level. Sets the preset as current.
	//! \return Returns true if succeeded, false if a preset with the specified name is already exists.
	virtual bool AddNewPreset(const char* szPresetName) = 0;

	//! Loads and adds the loaded preset to the list of presets of the active level. Sets the preset as current.
	virtual bool LoadPreset(const char* szFilePath) = 0;

	//! Removes preset from the list of presets of the active level.
	virtual bool RemovePreset(const char* szPresetName) = 0;

	//! Returns true if succeeded, false if the preset with the specified name could not be found or the save failed.
	virtual bool SavePreset(const char* szPresetName) const = 0;

	//! Resets the preset to a default values.
	//! \return Returns true if succeeded, false if a preset with the specified name is not found.
	virtual bool ResetPreset(const char* szPresetName) = 0;

	//! Unconditionally discards unsaved changes and reloads the preset from the preset data file.
	virtual void DiscardPresetChanges(const char* szPresetName) = 0;

	virtual bool ImportPreset(const char* szPresetName, const char* szFilePath) = 0;
	virtual bool ExportPreset(const char* szPresetName, const char* szFilePath) const = 0;

	//! Sets the preset as current without adding it to the list of presets of the active level. Loads the preset from the specified path if it has not yet been loaded.
	//! Access to the instance of the IPreset interface can be obtained by a subsequent call to the GetCurrentPreset() method.
	virtual bool PreviewPreset(const char* szPresetName) = 0;

	//! Sets the time of the day specified in hours.
	virtual void  SetTime(float fHour, bool bForceUpdate = false) = 0;
	virtual float GetTime() const = 0;

	virtual float GetAnimTimeSecondsIn24h() const = 0;

	//! Updates the current ToD.
	virtual void Tick() = 0;

	virtual void SetPaused(bool paused) = 0;

	virtual void SetAdvancedInfo(const SAdvancedInfo& advInfo) = 0;
	virtual void GetAdvancedInfo(SAdvancedInfo& advInfo) const = 0;

	//! Updates engine parameters after variable values have been changed.
	virtual void Update(bool bInterpolate = true, bool bForceUpdate = false) = 0;

	//! Updates engine parameters after constant values have been changed
	virtual void ConstantsChanged() = 0;

	virtual void BeginEditMode() = 0;
	virtual void EndEditMode() = 0;

	virtual void Serialize(XmlNodeRef& node, bool bLoading) = 0;
	virtual void Serialize(TSerialize ser) = 0;

	virtual void SetTimer(ITimer* pTimer) = 0;

	//! Multiplayer serialization.
	static const int NETSER_FORCESET = BIT(0);
	static const int NETSER_COMPENSATELAG = BIT(1);
	static const int NETSER_STATICPROPS = BIT(2);
	virtual void     NetSerialize(TSerialize ser, float lag, uint32 flags) = 0;

	//! LiveCreate.
	virtual void SaveInternalState(struct IDataWriteStream& writer) = 0;
	virtual void LoadInternalState(struct IDataReadStream& reader) = 0;
	// </interfuscator:shuffle>

	//! Listener registration
	bool RegisterListener(IListener* const pListener)                                                     { return RegisterListenerImpl(pListener, "", true); }
	bool RegisterListener(IListener* const pListener, const char* const szDbgName, const bool staticName) { return RegisterListenerImpl(pListener, szDbgName, staticName); }
	void UnRegisterListener(IListener* const pListener)                                                   { return UnRegisterListenerImpl(pListener); }

	// Helper shortcuts
	IVariables&          GetVariables()                                      { return GetCurrentPreset().GetVariables(); }
	IConstants&          GetConstants()                                      { return GetCurrentPreset().GetConstants(); }
	int                  GetVariableCount()                                  { return GetVariables().GetVariableCount(); }
	bool                 GetVariableInfo(int nIndex, SVariableInfo& varInfo) { return GetVariables().GetVariableInfo(nIndex, varInfo); }
	void                 ResetVariables()                                    { GetCurrentPreset().Reset(); }
	Sun&                 GetSunParams()                                      { return GetConstants().GetSunParams(); }
	const Moon&          GetMoonParams()                                     { return GetConstants().GetMoonParams(); }
	const Sky&           GetSkyParams()                                      { return GetConstants().GetSkyParams(); }
	const Wind&          GetWindParams()                                     { return GetConstants().GetWindParams(); }
	const CloudShadows&  GetCloudShadowsParams()                             { return GetConstants().GetCloudShadowsParams(); }
	const TotalIllum&    GetTotalIlluminationParams()                        { return GetConstants().GetTotalIlluminationParams(); }
	const TotalIllumAdv& GetTotalIlluminationAdvParams()                     { return GetConstants().GetTotalIlluminationAdvParams(); }

	static const char*   GetDefaultPresetFilepath()                          { return "%ENGINE%/EngineAssets/Shading/default.env"; }

	// Code Modification - Independent Indirect Lighting: Keep level choices separate from shared environment presets.
	enum class EReflectionMethod
	{
		Default = 0,
		Voxel = 1,
		RayTracing = 2,
		// Code Modification - GI Selector Renumber: Off is appended so saved levels keep 0 to 2. It runs the Default path and also keeps
		// the diffuse GI from adding, replacing or scaling any specular (the same as r_GI_Reflections 0).
		Off = 3
		// End of Code Modification - GI Selector Renumber
	};

	enum class EDiffuseGIMode
	{
		Basic = 0,
		Advanced = 1,
		ProbeGI = 3, // Code Modification - Probe GI: Preserve legacy full diffuse as a distinct serialized value.
		// Code Modification - GI Integration Modes: Split Radiance Cascades and Surfel GI are diffuse GI modes of their own, siblings of
		// Probe GI rather than Probe Method entries. They still run on the triangle-scene probe host, so their output is unchanged.
		SplitRadianceCascades = 4,
		SurfelGI = 5,
		// End of Code Modification - GI Integration Modes
		// Code Modification - GI Off Mode: Never saved with a level. Value 2 is skipped because the legacy Integration Mode used it for
		// Full GI; 6 keeps every saved number unchanged.
		// Code Modification - GI Selector Renumber: Internal token only. The console selects it with r_GI 0 and the level with a cleared
		// Total Illumination Active checkbox; the console numbers are mapped to these values in CSvoManager.
		Off = 6
		// End of Code Modification - GI Selector Renumber
		// End of Code Modification - GI Off Mode
	};

	// Code Modification - Probe GI Method: Select placement and transport within Probe GI.
	enum class EProbeGIMethod : uint8
	{
		VolumetricProbes = 0,
		SurfaceRadiosity = 1,
		ScreenProbeGather = 2, // Code Modification - Screen Probe Gather
		// Code Modification - Probe GI Method Routing: Appended so saved levels keep their method numbers.
		// Code Modification - GI Integration Modes: Internal producer ids only; levels select them with EDiffuseGIMode 4 and 5, and older
		// levels that stored them here are migrated on load. e_ti_ProbeGI_MethodOverride 3 and 4 remain as legacy session aliases.
		SplitRadianceCascades = 3,
		SurfelGI = 4
		// End of Code Modification - GI Integration Modes
		// End of Code Modification - Probe GI Method Routing
	};
	// End of Code Modification - Probe GI Method

	// Code Modification - GI Integration Modes: One place that maps the level's diffuse mode to the producer of the probe host.
	//! True for every diffuse mode rendered by the triangle-scene probe host (Probe GI, Split Radiance Cascades, Surfel GI).
	static bool UsesProbeGIHost(int diffuseMode)
	{
		return diffuseMode >= static_cast<int>(EDiffuseGIMode::ProbeGI) && diffuseMode <= static_cast<int>(EDiffuseGIMode::SurfelGI);
	}

	//! Producer selected by a level: modes 4 and 5 name their producer, mode 3 uses the Probe Method, other modes return -1.
	static int ResolveLevelProbeGIMethod(int diffuseMode, EProbeGIMethod probeMethod)
	{
		switch (static_cast<EDiffuseGIMode>(diffuseMode))
		{
		case EDiffuseGIMode::ProbeGI:
			return static_cast<int>(probeMethod);
		case EDiffuseGIMode::SplitRadianceCascades:
			return static_cast<int>(EProbeGIMethod::SplitRadianceCascades);
		case EDiffuseGIMode::SurfelGI:
			return static_cast<int>(EProbeGIMethod::SurfelGI);
		default:
			return -1;
		}
	}
	// End of Code Modification - GI Integration Modes

	static EReflectionMethod ResolveReflectionMethod(int overrideValue, int legacyMode)
	{
		if (overrideValue >= static_cast<int>(EReflectionMethod::Default)
			&& overrideValue <= static_cast<int>(EReflectionMethod::RayTracing))
			return static_cast<EReflectionMethod>(overrideValue);
		return legacyMode == 3 ? EReflectionMethod::RayTracing
			: legacyMode >= 2 ? EReflectionMethod::Voxel : EReflectionMethod::Default;
	}

	struct SLevelIndirectLighting
	{
		int diffuseMode = 0;
		EReflectionMethod reflections = EReflectionMethod::Default;
		int ssr = 1;
		float ssDepthTrace = 0.0f;
		bool preserveLegacyReflectionComposition = false;
		bool preserveLegacyFullDiffuse = false;
		// Code Modification - Probe GI Default Method: New Probe GI selections start with the volumetric field; saved levels without a method are mapped on load.
		EProbeGIMethod probeMethod = EProbeGIMethod::VolumetricProbes;
		// End of Code Modification - Probe GI Default Method
		int voxelReflectionCloudShadows = -1; // Code Modification - Independent Indirect Lighting: Inherit the preset until the level authors a choice.

		bool operator==(const SLevelIndirectLighting& other) const
		{
			return diffuseMode == other.diffuseMode && reflections == other.reflections && ssr == other.ssr
				&& ssDepthTrace == other.ssDepthTrace
				&& preserveLegacyReflectionComposition == other.preserveLegacyReflectionComposition
				&& preserveLegacyFullDiffuse == other.preserveLegacyFullDiffuse
				&& probeMethod == other.probeMethod // Code Modification - Probe GI Method: Propagate method-only edits from the property tree.
				&& voxelReflectionCloudShadows == other.voxelReflectionCloudShadows;
		}
	};

	//! Passed only by the level editor's property tree. Preset archives keep the legacy fields.
	struct SLevelIndirectLightingEdit
	{
		SLevelIndirectLighting settings;
		bool available = false;
		bool inheritedVoxelCloudShadows = true; // Code Modification - Independent Indirect Lighting
		string reflectionBackendStatus;
		string screenTraceStatus;

		// Session values are kept separate from the settings saved with the level.
		bool preferHardwareReflections = true;
		float reflectionRayDistance = 32.0f;
		float reflectionCameraDistance = 48.0f;
		float reflectionMinSmoothness = 0.5f;
		float reflectionResolutionScale = 1.0f;
		int reflectionSamples = 1;
		int reflectionDenoiser = 2;
		// Code Modification - Ray Tracing Quality Controls: Keep reconstruction tuning independent of the level preset.
		float roughnessTraceReduction = 1.0f;
		// End of Code Modification - Ray Tracing Quality Controls
		// Code Modification - Property Reset: Set only while the editor builds reference rows for "Reset to Default" and "Revert to
		// Saved Value". Console-backed controls then show the value returned here instead of the live console value and never write
		// to the console, so building a reference cannot change the scene. A false return keeps the live value.
		std::function<bool(const char* szCVarName, string& value)> consoleValueSource;
		// End of Code Modification - Property Reset
	};

	// End of Code Modification - Independent Indirect Lighting

protected:
	virtual bool RegisterListenerImpl(IListener* const pListener, const char* const szDbgName, const bool staticName) = 0;
	virtual void UnRegisterListenerImpl(IListener* const pListener) = 0;

public:
	// Code Modification - Independent Indirect Lighting: Append the level API after the existing listener methods.
	//! A null result leaves an unversioned level on its preset-driven path.
	virtual const SLevelIndirectLighting* GetLevelIndirectLighting() const = 0;
	//! A null argument restores inherited settings, for example when undoing the first edit.
	virtual bool SetLevelIndirectLighting(const SLevelIndirectLighting* pSettings) = 0;
	virtual SLevelIndirectLighting GetInheritedLevelIndirectLighting() const = 0;
	// End of Code Modification - Independent Indirect Lighting
	// Code Modification - GI Mode Persistence: The level remembers the tuning of its GI mode. The values live in their console variables,
	// so the editor compares this signature to notice panel edits that must mark the level as modified. Appended to keep the vtable layout.
	//! Changes whenever a console value that the level saves with its indirect lighting settings changes.
	virtual uint32 GetLevelGIValuesSignature() const = 0;
	// End of Code Modification - GI Mode Persistence
	// Code Modification - GI Selector: Changes whenever a console selection of the GI or reflections changes, so the editor can redraw
	// the panel for the GI that now runs. Appended to keep the vtable layout.
	virtual uint32 GetSessionGISelection() const = 0;
	// End of Code Modification - GI Selector
	// Code Modification - Property Reset: The value a level GI console variable takes when the level does not store it, so the
	// editor can offer it as the default. Null when the variable is not one the level saves. Appended to keep the vtable layout.
	virtual const char* GetLevelGIDefaultValue(const char* szCVarName) const = 0;
	// End of Code Modification - Property Reset
	// Code Modification - Engine Default Values: Rows of the editor panel can opt in to always return to the engine default, never to a
	// value saved with the level or the preset (UseEngineDefaultOnReset in TimeOfDayConstants.cpp): Reset to Default and Revert to Saved
	// Value then show the engine default, and Discard Changes calls this to set it. The rows are kept by the engine, so no memory moves
	// between the engine and the editor. Rows that are not console variables write their hard-coded default into the level settings of
	// pEditContext, the panel's edit context; the return value tells the editor it must apply those settings. Appended to keep the
	// vtable layout.
	virtual bool ApplyEngineDefaultRows(SLevelIndirectLightingEdit* pEditContext) = 0;
	// End of Code Modification - Engine Default Values
};
