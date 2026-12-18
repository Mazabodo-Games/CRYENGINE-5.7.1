// Copyright 2005-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "EnvironmentPreset.h"
#include <Cry3DEngine/ITimeOfDay.h>

struct IConsoleCmdArgs; // Code Modification - Level GI Values Dump

class CTimeOfDay : public ITimeOfDay
{
public:
	friend void DumpLevelGIValues(IConsoleCmdArgs*); // Code Modification - Level GI Values Dump: reads the save list without saving
	CTimeOfDay();

	// ITimeOfDay
	virtual int         GetPresetCount() const override { return m_presets.size(); }
	virtual bool        GetPresetsInfos(SPresetInfo* resultArray, unsigned int arraySize) const override;
	virtual bool        SetCurrentPreset(const char* szPresetName) override;
	virtual const char* GetCurrentPresetName() const override;
	virtual IPreset&    GetCurrentPreset() override;
	virtual bool        SetDefaultPreset(const char* szPresetName) override;
	virtual const char* GetDefaultPresetName() const override;
	virtual bool        AddNewPreset(const char* szPresetName) override;
	virtual bool        RemovePreset(const char* szPresetName) override;
	virtual bool        SavePreset(const char* szPresetName) const override;
	virtual bool        LoadPreset(const char* szFilePath) override;
	virtual bool        ResetPreset(const char* szPresetName) override;
	virtual void        DiscardPresetChanges(const char* szPresetName) override;

	virtual bool        ImportPreset(const char* szPresetName, const char* szFilePath) override;
	virtual bool        ExportPreset(const char* szPresetName, const char* szFilePath) const override;

	virtual bool        PreviewPreset(const char* szPresetName) override;

	virtual float       GetAnimTimeSecondsIn24h() const override;

	// Time of day is specified in hours.
	virtual void  SetTime(float fHour, bool bForceUpdate = false) override;
	virtual float GetTime() const override        { return m_fTime; }

	virtual void  SetPaused(bool paused) override { m_bPaused = paused; }

	virtual void  SetAdvancedInfo(const SAdvancedInfo& advInfo) override;
	virtual void  GetAdvancedInfo(SAdvancedInfo& advInfo) const override;

	virtual void  Update(bool bInterpolate = true, bool bForceUpdate = false) override;
	virtual void  ConstantsChanged() override;

	virtual void  Serialize(XmlNodeRef& node, bool bLoading) override;
	virtual void  Serialize(TSerialize ser) override;

	virtual void  SetTimer(ITimer* pTimer) override;

	virtual void  NetSerialize(TSerialize ser, float lag, uint32 flags) override;

	virtual void  Tick() override;

	virtual void  SaveInternalState(struct IDataWriteStream& writer) override;
	virtual void  LoadInternalState(struct IDataReadStream& reader) override;

	//////////////////////////////////////////////////////////////////////////
	float GetHDRMultiplier() const { return m_fHDRMultiplier; }

	void  BeginEditMode() override { m_bEditMode = true; }
	void  EndEditMode() override   { m_bEditMode = false; }

	void  Reset();

	// Code Modification - Independent Indirect Lighting: Mission XML owns these settings.
	const SLevelIndirectLighting* GetLevelIndirectLighting() const override;
	bool SetLevelIndirectLighting(const SLevelIndirectLighting* pSettings) override;
	SLevelIndirectLighting GetInheritedLevelIndirectLighting() const override;
	// End of Code Modification - Independent Indirect Lighting
	uint32 GetLevelGIValuesSignature() const override; // Code Modification - GI Mode Persistence
	uint32 GetSessionGISelection() const override;     // Code Modification - GI Selector
	const char* GetLevelGIDefaultValue(const char* szCVarName) const override; // Code Modification - Property Reset
	// Code Modification - Engine Default Values: The opted-in rows (see ITimeOfDay::ApplyEngineDefaultRows).
	bool        ApplyEngineDefaultRows(SLevelIndirectLightingEdit* pEditContext) override;
	void        RegisterEngineDefaultRow(const char* szCVarName, const char* szDefault);
	void        RegisterEngineDefaultRow(const char* szRowName, const SLevelIndirectLightingEdit* pEditContext, std::function<void()> apply);
	const char* FindEngineDefaultConsoleValue(const char* szCVarName) const;
	// End of Code Modification - Engine Default Values

protected:
	virtual bool RegisterListenerImpl(IListener* const pListener, const char* const szDbgName, const bool staticName) override;
	virtual void UnRegisterListenerImpl(IListener* const pListener) override;

private:
	CTimeOfDay(const CTimeOfDay&);
	CTimeOfDay(const CTimeOfDay&&);
	CTimeOfDay&         operator=(const CTimeOfDay&);
	CTimeOfDay&         operator=(const CTimeOfDay&&);

	CEnvironmentPreset& GetPreset() const;
	const Vec3          GetValue(ETimeOfDayParamID id) const;
	void                SetValue(ETimeOfDayParamID id, const Vec3& newValue);
	void                UpdateEnvLighting(bool forceUpdate);
	void                NotifyOnChange(const IListener::EChangeType changeType, const char* const szPresetName);

	// The bool indicates whether the creation took place. True if a new preset has been created, false if it already exists.
	std::pair<CEnvironmentPreset*, bool> GetOrCreatePreset(const string& presetName);

private:
	typedef std::map<string, std::unique_ptr<CEnvironmentPreset>, stl::less_stricmp<string>> TPresetsSet;
	typedef CListenerSet<IListener*>                                                         TListenerSet;

private:
	TPresetsSet         m_presets;
	TPresetsSet         m_previewPresets;
	CEnvironmentPreset* m_pCurrentPreset;
	// Code Modification - Preset Ray Tracing Quality: Apply on preset switches and real changes, preserving later console edits.
	void ApplyPresetReflectionQuality();
	const CEnvironmentPreset* m_reflectionQualityPreset = nullptr;
	SReflectionQualityPreset m_appliedReflectionQuality;
	SReflectionQualityPreset m_inheritedReflectionQuality;
	// End of Code Modification - Preset Ray Tracing Quality
	string              m_currentPresetName;
	string              m_defaultPresetName;

	float               m_fTime;

	bool                m_bEditMode;
	bool                m_bPaused;

	SAdvancedInfo       m_advancedInfo;
	ITimer*             m_pTimer;
	float               m_fHDRMultiplier;
	ICVar*              m_pTimeOfDaySpeedCVar;
	CryAudio::ControlId m_timeOfDayRtpcId;
	TListenerSet        m_listeners;
	// Code Modification - Independent Indirect Lighting: Preserve future or invalid payloads through level saves.
	SLevelIndirectLighting m_levelIndirectLighting;
	bool                   m_hasLevelIndirectLighting = false;
	int                    m_inheritedSsr = 0;
	XmlNodeRef             m_unsupportedIndirectLighting;
	// End of Code Modification - Independent Indirect Lighting
	// Code Modification - GI Mode Persistence: Per-level tuning of the GI modes, stored as the console values the panel edits.
	// Defaults are read from the variables themselves before the first level applies anything, so no default is duplicated here.
	std::vector<ICVar*> GetLevelGIVariables() const;
	void                CaptureLevelGIDefaults();
	void                LoadLevelGIValues(const XmlNodeRef& indirectLighting);
	void                SaveLevelGIValues(XmlNodeRef& indirectLighting) const;
	std::map<string, string, stl::less_stricmp<string>> m_levelGIDefaults;
	// End of Code Modification - GI Mode Persistence
	// Code Modification - Engine Default Values: A console row keeps its registered default; any other row its edit context and the
	// function that writes its default there, run only for that context so a closed panel is never written.
	struct SEngineDefaultRow
	{
		string                            value;
		const SLevelIndirectLightingEdit* pEditContext = nullptr;
		std::function<void()>             apply;
	};
	std::map<string, SEngineDefaultRow, stl::less_stricmp<string>> m_engineDefaultRows;
	// End of Code Modification - Engine Default Values
};
