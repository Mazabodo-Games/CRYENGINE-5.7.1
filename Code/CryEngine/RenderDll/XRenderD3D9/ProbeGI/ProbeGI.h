// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "ProbeGIMath.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ProbeGI
{
constexpr uint32_t InvalidProbe = 0xffffffffu;
constexpr uint32_t MaxClipmaps = 6;
enum ProbeFlags : uint32_t { Allocated = 1u, Valid = 2u, Dirty = 4u, GeometryDirty = 8u, InvalidLocation = 16u, Relocated = 32u,
    Inactive = 64u }; // Code Modification - Probe GI Classification: Host-only; no surface within sampling reach.

// This layout is shared verbatim with the GPU. Do not use engine Vec3 types.
struct alignas(16) ProbeDesc
{
    float position[3]; uint32_t generation;
    int32_t worldCell[3]; uint32_t clipmap;
    uint32_t epoch; uint32_t flags; float cellSize; uint32_t reserved;
};
static_assert(sizeof(ProbeDesc) == 48, "ProbeDesc GPU layout changed");

struct alignas(16) ClipmapDesc
{
    int32_t minCell[3]; uint32_t resolution;
    float cellSize; uint32_t indirectionOffset; uint32_t scrollMargin; uint32_t pad1; // Code Modification - Probe Clipmap Anchoring
};
static_assert(sizeof(ClipmapDesc) == 32, "ClipmapDesc GPU layout changed");

enum class VisiblePriority : uint8_t { Disabled, Continuous, Initial }; // Code Modification - Probe Surface Priority

// Code Modification - Probe Surface Priority: Report whether another screen mask can affect the next selection.
struct UpdateSelectionStats
{
    uint32_t visiblePrioritized = 0;
    bool needsInitialMarks = false;
};
// End of Code Modification - Probe Surface Priority

struct Config
{
    uint32_t gridResolution = 8;
    uint32_t clipmapCount = 3;
    float firstCellSize = 1.0f;
    float distributionBase = 2.0f;
    uint32_t updateBudget = 64;
    uint32_t rayResolution = 8;
    uint32_t irradianceResolution = 6;
    uint32_t occlusionResolution = 8;
    uint32_t maxPhysicalProbes = 16384;
    uint32_t sparseSlots = 0; // Code Modification - Probe Sparse Allocation: Separate logical coverage from physical atlas size.
    uint32_t sparseKeepFrames = 0; // Code Modification - Probe Sparse Residency
    float maxRayDistance = 32.0f;
    float historyWeight = 0.9f;
    uint32_t localHistoryGroups = 0; // Code Modification - Probe Local Lighting Groups: Zero uses the original unified cache.
    VisiblePriority visiblePriority = VisiblePriority::Disabled; // Code Modification - Probe Surface Priority
    uint32_t clipmapScrollMargin = 2; // Code Modification - Probe Clipmap Anchoring: Zero makes the layout depend only on position.
};

struct Bounds
{
    Vec3 minimum, maximum;
    bool Contains(Vec3 p) const;
};

struct UpdateToken
{
    uint32_t probe = InvalidProbe;
    uint32_t generation = 0;
    uint32_t epoch = 0;
    // CPU submission identity; this field is not part of the GPU update list.
    uint64_t sequence = 0;
    // Soft content version is intentionally separate from the GPU validity epoch.
    uint64_t lightingRevision = 0;
    uint64_t geometryRevision = 0;
};
enum class TraceStatus : uint32_t
{
    Complete = 0,
    Unknown = 1,
    InvalidPlacement = 2,
    Relocate = 3
};

struct Snapshot
{
    std::vector<ProbeDesc> probes;
    std::vector<ClipmapDesc> clipmaps;
    std::vector<uint32_t> indirection;
    uint32_t lightingEpoch = 1;
    uint64_t frame = 0;
    uint64_t layoutRevision = 0; // Code Modification - Probe Layout Upload: Version the two GPU lookup buffers.
    uint64_t sparseAllocations = 0, sparseRecycles = 0; // Code Modification - Probe Sparse Residency
};

struct Corners
{
    std::array<uint32_t, 8> probes;
    std::array<float, 8> weights;
    uint32_t clipmap = InvalidProbe;
};

struct Statistics
{
    uint32_t allocated = 0, valid = 0, dirty = 0, inFlight = 0;
    uint64_t completed = 0, unknown = 0, invalidPlacement = 0, rejectedCommits = 0;
};

// Dense toroidal clipmaps guarantee that all interpolation cells have storage.
// Work is amortized independently from storage; uninitialized cells stay dark.
class Field
{
public:
    bool Configure(const Config& config, std::string* error = nullptr);
    bool BeginFrame(Vec3 cameraPosition, uint64_t frame, std::string* error = nullptr);
    std::vector<UpdateToken> BuildUpdateList(uint32_t budget = 0, Vec3 viewDirection = {},
        const std::vector<uint32_t>* visibleMask = nullptr, UpdateSelectionStats* stats = nullptr); // Code Modification - Probe Surface Priority
    // Code Modification - Probe Sparse Allocation: Convert logical requests to physical slots before scheduling traces.
    void AllocateDemand(const std::vector<uint32_t>& logicalMask,
        const std::array<ClipmapDesc, MaxClipmaps>& markedClipmaps, std::vector<uint32_t>& physicalMask);
    // End of Code Modification - Probe Sparse Allocation
    bool Commit(const UpdateToken& token, TraceStatus status, Vec3 cellOffset = {}, bool inactive = false,
        uint8_t backfaceRatio = 255); // Code Modification - Probe GI Classification; Probe GI Sphere Debug: backfaceRatio.
    // Code Modification - Probe GI Sphere Debug: Per-slot values the probe debug view shows and the GPU descriptor lacks.
    // lastCompletion is the frame of the last published trace (0 never); backfaceRatio is 0-254, 255 when unknown.
    bool GetProbeDebugInfo(uint32_t index, uint64_t& lastCompletion, uint8_t& backfaceRatio) const
    {
        if (index >= m_schedule.size()) return false;
        lastCompletion = m_schedule[index].lastCompletion;
        backfaceRatio = m_schedule[index].backfaceRatio;
        return true;
    }
    // End of Code Modification - Probe GI Sphere Debug
    void Cancel(const UpdateToken& token);
    void MarkLightingDirty();
    void InvalidateLighting();
    void InvalidateGeometry(const Bounds& changedGeometry, float influenceDistance);
    void InvalidateAllGeometry();
    void RefreshGeometry(const Bounds& changedGeometry, float influenceDistance);
    void Reset();
    Corners FindCorners(Vec3 worldPosition, bool requireValid = false) const;
    const Snapshot& Current() const { return m_current; }
    const Snapshot& Previous() const { return m_previous; }
    const Config& Settings() const { return m_config; }
    Statistics GetStatistics() const;
    bool IsConfigured() const { return m_configured; }
    // Code Modification - Probe GI Relocation: How many times one probe may move before its geometry changes. 1 keeps the
    // single move of the surface placement; the ray relocation converges over a few re-traces.
    void SetRelocationSteps(uint32_t steps) { m_relocationSteps = steps < 1u ? 1u : steps; }
    // Code Modification - Probe GI Classification: Probes stuck in geometry or far from every surface leave the priority
    // queue and are refreshed only by the age-only quarter of the budget, so they stop starving useful probes.
    void SetClassification(bool enabled) { m_classification = enabled; }
    // End of Code Modification - Probe GI Classification
    // End of Code Modification - Probe GI Relocation
    bool IsInitialized() const { return m_initialized; }
private:
    struct Schedule
    {
        uint64_t lastSelection = 0;
        uint64_t lastCompletion = 0;
        uint64_t pendingSequence = 0;
        uint64_t geometryRevision = 0;
        uint64_t lastRequest = 0; // Code Modification - Probe Sparse Allocation
        uint8_t backfaceRatio = 255; // Code Modification - Probe GI Sphere Debug: 0-254 share of back-face hits; 255 not traced yet.
        bool inFlight = false;
    };
    void InvalidateProbe(uint32_t index, bool changeGeneration);
    uint32_t PhysicalIndex(int32_t x, int32_t y, int32_t z, uint32_t clipmap) const;
    bool TokenMatches(const UpdateToken& token) const;
    Config m_config;
    Snapshot m_current, m_previous;
    std::vector<Schedule> m_schedule;
    Vec3 m_camera;
    bool m_configured = false, m_initialized = false;
    uint32_t m_relocationSteps = 1; // Code Modification - Probe GI Relocation
    bool m_classification = false; // Code Modification - Probe GI Classification
    uint64_t m_layoutRevision = 0; // Code Modification - Probe Layout Upload: Keep revisions unique across resets.
    uint64_t m_selectionSerial = 0;
    uint64_t m_lightingRevision = 1;
    Statistics m_counters;
};
}
