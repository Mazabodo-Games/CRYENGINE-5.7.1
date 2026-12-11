// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "ProbeGI.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <numeric>

namespace ProbeGI
{
namespace
{
bool Fail(std::string* error, const char* message)
{
    if (error) *error = message;
    return false;
}
uint32_t NextVersion(uint32_t v) { return v == 0xffffffffu ? 1u : v + 1u; }
bool CellCoordinate(float position, float spacing, int32_t& output)
{
    const double value = std::floor(static_cast<double>(position) / spacing);
    // Leave headroom for grid extents and neighboring interpolation corners.
    if (!std::isfinite(value) || value < -1073741824.0 || value > 1073741823.0) return false;
    output = static_cast<int32_t>(value);
    return true;
}
Vec3 Position(const ProbeDesc& p) { return Vec3(p.position[0], p.position[1], p.position[2]); }

// Code Modification - Probe Sparse Allocation: A slot is retained only while its world cell remains addressable.
uint32_t CellIndex(const ClipmapDesc& clip, const int32_t* cell)
{
    const int32_t n = static_cast<int32_t>(clip.resolution);
    for (int axis = 0; axis < 3; ++axis)
        if (cell[axis] < clip.minCell[axis] || cell[axis] >= clip.minCell[axis] + n)
            return InvalidProbe;
    return clip.indirectionOffset + uint32_t((cell[2] - clip.minCell[2]) * n * n
        + (cell[1] - clip.minCell[1]) * n + cell[0] - clip.minCell[0]);
}
// End of Code Modification - Probe Sparse Allocation
}

bool Bounds::Contains(Vec3 p) const
{
    return p.x >= minimum.x && p.x <= maximum.x && p.y >= minimum.y &&
           p.y <= maximum.y && p.z >= minimum.z && p.z <= maximum.z;
}

bool Field::Configure(const Config& config, std::string* error)
{
    if (error) error->clear();
    if (config.gridResolution < 2 || config.gridResolution > 64)
        return Fail(error, "gridResolution must be between 2 and 64");
    if (!config.clipmapCount || config.clipmapCount > MaxClipmaps)
        return Fail(error, "clipmapCount must be between 1 and 6");
    if (!std::isfinite(config.firstCellSize) || config.firstCellSize < 0.001f)
        return Fail(error, "firstCellSize must be finite and at least 0.001");
    if (!std::isfinite(config.distributionBase) || config.distributionBase < 1.0f)
        return Fail(error, "distributionBase must be finite and at least 1");
    const float largestCell = config.firstCellSize * std::pow(config.distributionBase, float(config.clipmapCount - 1));
    if (!std::isfinite(largestCell) || largestCell > 1000000.0f)
        return Fail(error, "largest clipmap cell exceeds the supported range");
    const uint64_t count = uint64_t(config.gridResolution) * config.gridResolution * config.gridResolution * config.clipmapCount;
    // Code Modification - Probe Sparse Allocation: Only the atlas size constrains the trace budget in sparse mode.
    const uint64_t physicalCount = config.sparseSlots ? std::min<uint64_t>(config.sparseSlots, count) : count;
    if (!config.maxPhysicalProbes || config.maxPhysicalProbes > 1048576 || physicalCount > config.maxPhysicalProbes)
        return Fail(error, "the requested field exceeds the physical probe capacity");
    if (!config.updateBudget || config.updateBudget > physicalCount)
    // End of Code Modification - Probe Sparse Allocation
        return Fail(error, "updateBudget must be positive and no larger than the physical probe count");
    if (!config.rayResolution || config.rayResolution > 32 || !config.irradianceResolution ||
        config.irradianceResolution > 16 || !config.occlusionResolution || config.occlusionResolution > 32)
        return Fail(error, "probe texture resolutions exceed the supported range");
    if (!std::isfinite(config.maxRayDistance) || config.maxRayDistance <= 0 || config.maxRayDistance > 1000000.0f)
        return Fail(error, "maxRayDistance must be finite and positive");
    if (!std::isfinite(config.historyWeight) || config.historyWeight < 0 || config.historyWeight >= 1.0f)
        return Fail(error, "historyWeight must be in [0, 1)");

    Snapshot fresh;
    std::vector<Schedule> schedules;
    try
    {
        fresh.probes.resize(static_cast<size_t>(physicalCount)); // Code Modification - Probe Sparse Allocation
        fresh.clipmaps.resize(config.clipmapCount);
        fresh.indirection.assign(static_cast<size_t>(count), InvalidProbe);
        schedules.resize(static_cast<size_t>(physicalCount)); // Code Modification - Probe Sparse Allocation
    }
    catch (const std::bad_alloc&)
    {
        return Fail(error, "unable to allocate probe field memory");
    }
    // A reconfiguration must never accept a token from the previous field.
    fresh.lightingEpoch = NextVersion(m_current.lightingEpoch);
    m_config = config;
    m_current = std::move(fresh);
    m_previous = Snapshot();
    m_schedule = std::move(schedules);
    m_configured = true;
    m_initialized = false;
    m_selectionSerial = 0;
    ++m_lightingRevision;
    m_counters = Statistics();
    return true;
}

void Field::Reset()
{
    if (!m_configured) return;
    m_current.lightingEpoch = NextVersion(m_current.lightingEpoch);
    std::fill(m_current.probes.begin(), m_current.probes.end(), ProbeDesc{});
    std::fill(m_current.indirection.begin(), m_current.indirection.end(), InvalidProbe);
    std::fill(m_current.clipmaps.begin(), m_current.clipmaps.end(), ClipmapDesc{});
    std::fill(m_schedule.begin(), m_schedule.end(), Schedule{});
    m_previous = Snapshot();
    m_current.frame = 0;
    m_current.sparseAllocations = m_current.sparseRecycles = 0; // Code Modification - Probe Sparse Residency
    m_selectionSerial = 0;
    ++m_lightingRevision;
    m_initialized = false;
}

uint32_t Field::PhysicalIndex(int32_t x, int32_t y, int32_t z, uint32_t clipmap) const
{
    const uint32_t n = m_config.gridResolution;
    return clipmap*n*n*n + (PositiveModulo(z, n)*n + PositiveModulo(y, n))*n + PositiveModulo(x, n);
}

bool Field::BeginFrame(Vec3 cameraPosition, uint64_t frame, std::string* error)
{
    if (error) error->clear();
    if (!m_configured) return Fail(error, "Configure must succeed before BeginFrame");
    if (!IsFinite(cameraPosition)) return Fail(error, "cameraPosition must be finite");
    if (m_initialized && frame < m_current.frame) return Fail(error, "frame numbers must be monotonic");
    const uint32_t n = m_config.gridResolution;
    std::array<std::array<int32_t, 3>, MaxClipmaps> centers{};
    const int32_t margin = static_cast<int32_t>(std::min(m_config.clipmapScrollMargin, (n - 2u) / 4u)); // Code Modification - Probe Clipmap Anchoring
    for (uint32_t level = 0; level < m_config.clipmapCount; ++level)
    {
        const float spacing = m_config.firstCellSize * std::pow(m_config.distributionBase, float(level));
        if (!CellCoordinate(cameraPosition.x, spacing, centers[level][0]) ||
            !CellCoordinate(cameraPosition.y, spacing, centers[level][1]) ||
            !CellCoordinate(cameraPosition.z, spacing, centers[level][2]))
            return Fail(error, "camera position exceeds the supported cell coordinate range");
        // Code Modification - Probe GI Clipmap Stability: Keep the field resident during short camera movements.
        // Shift only enough to recover coverage, and recenter immediately if the old center is out of range.
        if (m_initialized && margin > 0) // Code Modification - Probe Clipmap Anchoring
        {
            const int32_t halfGrid = static_cast<int32_t>(n / 2);
            for (int axis = 0; axis < 3; ++axis)
            {
                const int32_t previous = m_current.clipmaps[level].minCell[axis] + halfGrid;
                const int32_t offset = centers[level][axis] - previous;
                if (std::abs(offset) < halfGrid)
                    centers[level][axis] -= std::min(margin, std::max(-margin, offset));
            }
        }
        // End of Code Modification - Probe GI Clipmap Stability
        // Integer cells can still fit while float world positions collapse.
        // Reject the entire frame before mutating either snapshot or scheduling.
        for (int axis = 0; axis < 3; ++axis)
        {
            const int32_t first = centers[level][axis] - static_cast<int32_t>(n / 2);
            float previous = float(first) * spacing;
            for (uint32_t cell = 1; cell < n; ++cell)
            {
                const float position = float(first + static_cast<int32_t>(cell)) * spacing;
                if (!(position > previous))
                    return Fail(error, "probe positions lose float precision; rebase the world origin or use coarser cell spacing");
                previous = position;
            }
        }
    }

    m_previous = m_current;
    m_current.frame = frame;
    m_camera = cameraPosition;
    bool layoutChanged = false; // Code Modification - Probe Layout Upload: Keep stationary clipmap mappings resident.
    for (uint32_t level = 0; level < m_config.clipmapCount; ++level)
    {
        ClipmapDesc& clip = m_current.clipmaps[level];
        // Code Modification - Probe GI Scheduling: A stationary volume already has the correct slot mapping.
        const int32_t halfGrid = static_cast<int32_t>(n / 2);
        const auto& center = centers[level];
        if (m_initialized && clip.minCell[0] == center[0] - halfGrid
            && clip.minCell[1] == center[1] - halfGrid && clip.minCell[2] == center[2] - halfGrid)
            continue;
        // End of Code Modification - Probe GI Scheduling
        layoutChanged = true; // Code Modification - Probe Layout Upload: A recentered clipmap changes its lookup table.
        clip.resolution = n;
        clip.scrollMargin = static_cast<uint32_t>(margin); // Code Modification - Probe Clipmap Anchoring
        clip.cellSize = m_config.firstCellSize * std::pow(m_config.distributionBase, float(level));
        clip.indirectionOffset = level*n*n*n;
        clip.pad1 = 0; // Code Modification - Probe Clipmap Anchoring
        for (int a = 0; a < 3; ++a) clip.minCell[a] = center[a] - halfGrid;

        if (m_config.sparseSlots) continue; // Code Modification - Probe Sparse Allocation

        for (uint32_t z = 0; z < n; ++z)
        for (uint32_t y = 0; y < n; ++y)
        for (uint32_t x = 0; x < n; ++x)
        {
            const int32_t wx = clip.minCell[0] + static_cast<int32_t>(x);
            const int32_t wy = clip.minCell[1] + static_cast<int32_t>(y);
            const int32_t wz = clip.minCell[2] + static_cast<int32_t>(z);
            const uint32_t index = PhysicalIndex(wx, wy, wz, level);
            m_current.indirection[clip.indirectionOffset + (z*n + y)*n + x] = index;
            ProbeDesc& p = m_current.probes[index];
            if (!(p.flags & Allocated) || p.worldCell[0] != wx || p.worldCell[1] != wy ||
                p.worldCell[2] != wz || p.clipmap != level)
            {
                const uint32_t generation = NextVersion(p.generation);
                p = ProbeDesc{};
                p.position[0] = float(wx) * clip.cellSize;
                p.position[1] = float(wy) * clip.cellSize;
                p.position[2] = float(wz) * clip.cellSize;
                p.worldCell[0] = wx; p.worldCell[1] = wy; p.worldCell[2] = wz;
                p.clipmap = level;
                p.cellSize = clip.cellSize;
                p.generation = generation;
                p.epoch = m_current.lightingEpoch;
                p.flags = Allocated | Dirty;
                m_schedule[index] = Schedule();
            }
        }
    }
    // Code Modification - Probe Sparse Allocation: Rebuild indirection from surviving slots after a scroll.
    if (layoutChanged && m_config.sparseSlots)
    {
        std::fill(m_current.indirection.begin(), m_current.indirection.end(), InvalidProbe);
        for (uint32_t slot = 0; slot < m_current.probes.size(); ++slot)
        {
            ProbeDesc& probe = m_current.probes[slot];
            if (!(probe.flags & Allocated)) continue;
            const uint32_t cell = CellIndex(m_current.clipmaps[probe.clipmap], probe.worldCell);
            if (cell == InvalidProbe)
            {
                probe.flags = 0;
                m_schedule[slot] = Schedule{};
            }
            else
                m_current.indirection[cell] = slot;
        }
    }
    // End of Code Modification - Probe Sparse Allocation
    // Code Modification - Probe Layout Upload: Publish a revision only after all clipmaps are updated.
    if (layoutChanged)
        m_current.layoutRevision = ++m_layoutRevision;
    // End of Code Modification - Probe Layout Upload
    m_initialized = true;
    return true;
}

// Code Modification - Probe Sparse Allocation: Keep requested slots resident and recycle the oldest unused slots.
void Field::AllocateDemand(const std::vector<uint32_t>& logicalMask,
    const std::array<ClipmapDesc, MaxClipmaps>& markedClipmaps, std::vector<uint32_t>& physicalMask)
{
    physicalMask.assign((m_current.probes.size() + 31) / 32, 0);
    if (!m_initialized || !m_config.sparseSlots ||
        logicalMask.size() != (m_current.indirection.size() + 31) / 32)
        return;

    struct Request { uint32_t level, index; std::array<int32_t, 3> cell; };
    std::vector<Request> missing;
    const uint32_t n = m_config.gridResolution;
    const uint32_t cellsPerClipmap = n * n * n;
    const auto mark = [this, &physicalMask](uint32_t slot)
    {
        m_schedule[slot].lastRequest = m_current.frame;
        physicalMask[slot / 32u] |= 1u << (slot % 32u);
    };

    for (uint32_t word = 0; word < logicalMask.size(); ++word)
    {
        if (!logicalMask[word]) continue;
        for (uint32_t bit = 0; bit < 32; ++bit)
        {
            if ((logicalMask[word] & (1u << bit)) == 0) continue;
            const uint32_t logical = 32u * word + bit;
            const uint32_t level = logical / cellsPerClipmap;
            if (level >= m_current.clipmaps.size()) continue;
            const ClipmapDesc& current = m_current.clipmaps[level];
            const ClipmapDesc& previous = markedClipmaps[level];
            const uint32_t wrapped = logical % cellsPerClipmap;
            const uint32_t coordinates[] = {wrapped % n, wrapped / n % n, wrapped / (n * n)};
            Request request{level, InvalidProbe, {}};
            for (int axis = 0; axis < 3; ++axis)
                request.cell[axis] = previous.minCell[axis] + static_cast<int32_t>(
                    PositiveModulo(static_cast<int32_t>(coordinates[axis]) - previous.minCell[axis], n));
            request.index = CellIndex(current, request.cell.data());
            if (request.index == InvalidProbe) continue;
            const uint32_t slot = m_current.indirection[request.index];
            if (slot == InvalidProbe)
                missing.push_back(request);
            else
                mark(slot);
        }
    }

    if (missing.empty()) return;
    std::vector<uint32_t> available;
    available.reserve(m_schedule.size());
    // Code Modification - Probe Sparse Residency: A single jitter phase can miss a still-visible surface.
    for (uint32_t slot = 0; slot < m_schedule.size(); ++slot)
    {
        const bool allocated = (m_current.probes[slot].flags & Allocated) != 0;
        const bool recentlyRequested = m_config.sparseKeepFrames && allocated &&
            m_current.frame - m_schedule[slot].lastRequest <= m_config.sparseKeepFrames;
        if (!recentlyRequested && !m_schedule[slot].inFlight &&
            (physicalMask[slot / 32u] & (1u << (slot % 32u))) == 0)
            available.push_back(slot);
    }
    // End of Code Modification - Probe Sparse Residency
    std::sort(available.begin(), available.end(), [this](uint32_t a, uint32_t b)
    {
        const bool activeA = (m_current.probes[a].flags & Allocated) != 0;
        const bool activeB = (m_current.probes[b].flags & Allocated) != 0;
        if (activeA != activeB) return !activeA;
        return m_schedule[a].lastRequest < m_schedule[b].lastRequest;
    });

    const size_t count = std::min({missing.size(), available.size(), size_t(m_config.updateBudget)});
    for (size_t i = 0; i < count; ++i)
    {
        const uint32_t slot = available[i];
        ProbeDesc& probe = m_current.probes[slot];
        // Code Modification - Probe Sparse Residency: Measure cache pressure without counting cells discarded by scrolling.
        if (probe.flags & Allocated)
        {
            m_current.indirection[CellIndex(m_current.clipmaps[probe.clipmap], probe.worldCell)] = InvalidProbe;
            ++m_current.sparseRecycles;
        }
        ++m_current.sparseAllocations;
        // End of Code Modification - Probe Sparse Residency
        const uint32_t generation = NextVersion(probe.generation);
        const Request& request = missing[i];
        const ClipmapDesc& clip = m_current.clipmaps[request.level];
        probe = ProbeDesc{};
        for (int axis = 0; axis < 3; ++axis)
        {
            probe.worldCell[axis] = request.cell[axis];
            probe.position[axis] = static_cast<float>(request.cell[axis]) * clip.cellSize;
        }
        probe.generation = generation;
        probe.epoch = m_current.lightingEpoch;
        probe.clipmap = request.level;
        probe.cellSize = clip.cellSize;
        probe.flags = Allocated | Dirty;
        m_schedule[slot] = Schedule{};
        m_current.indirection[request.index] = slot;
        mark(slot);
    }
    if (count) m_current.layoutRevision = ++m_layoutRevision;
}
// End of Code Modification - Probe Sparse Allocation

std::vector<UpdateToken> Field::BuildUpdateList(uint32_t budget, Vec3 viewDirection, const std::vector<uint32_t>* visibleMask,
    UpdateSelectionStats* stats)
{
    std::vector<UpdateToken> result;
    if (stats) *stats = {}; // Code Modification - Probe Surface Priority
    if (!m_initialized) return result;
    if (!budget) budget = m_config.updateBudget;
    std::vector<uint32_t> priority, fair;
    std::vector<uint32_t> deferred; // Code Modification - Probe GI Classification: Candidates of the age-only turns only.
    priority.reserve(m_schedule.size());
    // Code Modification - Probe Surface Priority: Track unscheduled cells during the existing candidate scan.
    const bool countInitial = stats && m_config.visiblePriority == VisiblePriority::Initial;
    uint32_t initialRemaining = 0;
    for (uint32_t i = 0; i < m_schedule.size(); ++i)
    {
        if (!(m_current.probes[i].flags & Allocated) || m_schedule[i].inFlight)
            continue;
        // Code Modification - Probe GI Classification
        if (m_classification && (m_current.probes[i].flags & (InvalidLocation | Inactive)))
        {
            deferred.push_back(i);
            continue;
        }
        // End of Code Modification - Probe GI Classification
        priority.push_back(i);
        if (countInitial && m_schedule[i].lastSelection == 0)
            ++initialRemaining;
    }
    // End of Code Modification - Probe Surface Priority
    fair = priority;
    fair.insert(fair.end(), deferred.begin(), deferred.end()); // Code Modification - Probe GI Classification
    const auto ageFirst = [this](uint32_t a, uint32_t b)
    {
        if (m_schedule[a].lastSelection != m_schedule[b].lastSelection)
            return m_schedule[a].lastSelection < m_schedule[b].lastSelection;
        const auto& pa = m_current.probes[a]; const auto& pb = m_current.probes[b];
        const float da = LengthSquared(Position(pa) - m_camera) / (pa.cellSize*pa.cellSize);
        const float db = LengthSquared(Position(pb) - m_camera) / (pb.cellSize*pb.cellSize);
        return da != db ? da < db : a < b;
    };
    // Code Modification - Probe GI Scheduling: Each order can consume at most one budget of unique selections.
    budget = std::min<uint32_t>(budget, static_cast<uint32_t>(fair.size())); // Code Modification - Probe GI Classification: fair holds every candidate.
    std::partial_sort(fair.begin(), fair.begin() + budget, fair.end(), ageFirst);
    const uint32_t priorityBudget = std::min<uint32_t>(budget, static_cast<uint32_t>(priority.size())); // Code Modification - Probe GI Classification
    // Code Modification - Probe Update Priority: Bias only first-time updates so visible probes become available sooner.
    const bool viewPriority = IsFinite(viewDirection) && LengthSquared(viewDirection) > 1.0e-8f;
    const Vec3 forward = viewPriority ? Normalize(viewDirection) : Vec3{};
    const auto viewDistance = [this, forward](uint32_t index)
    {
        const auto& probe = m_current.probes[index];
        const Vec3 delta = Position(probe) - m_camera;
        const float ahead = std::max(0.0f, Dot(delta, forward));
        return (LengthSquared(delta) - 0.75f * ahead * ahead) / (probe.cellSize * probe.cellSize);
    };
    // Code Modification - Probe Surface Priority: Keep the age-only queue independent of visible feedback.
    if (visibleMask && (m_config.visiblePriority == VisiblePriority::Disabled || visibleMask->size() != (m_schedule.size() + 31) / 32))
        visibleMask = nullptr;
    const auto surfacePriority = [this, visibleMask](uint32_t index)
    {
        return visibleMask && ((*visibleMask)[index / 32u] & (1u << (index % 32u))) != 0 &&
            (m_config.visiblePriority != VisiblePriority::Initial || m_schedule[index].lastSelection == 0);
    };
    std::partial_sort(priority.begin(), priority.begin() + priorityBudget, priority.end(), // Code Modification - Probe GI Classification
        [this, &ageFirst, viewPriority, &viewDistance, &surfacePriority](uint32_t a, uint32_t b)
    {
        const bool visibleA = surfacePriority(a), visibleB = surfacePriority(b);
        if (visibleA != visibleB) return visibleA;
        // End of Code Modification - Probe Surface Priority
        const uint32_t fa = m_current.probes[a].flags, fb = m_current.probes[b].flags;
        const uint32_t ra = !(fa & Valid) ? 0u : ((fa & Dirty) ? 1u : 2u);
        const uint32_t rb = !(fb & Valid) ? 0u : ((fb & Dirty) ? 1u : 2u);
        if (ra != rb) return ra < rb;
        if (viewPriority && m_schedule[a].lastSelection == 0 && m_schedule[b].lastSelection == 0)
        {
            const float da = viewDistance(a), db = viewDistance(b);
            if (da != db) return da < db;
        }
        return ageFirst(a, b);
    });
    // End of Code Modification - Probe Update Priority
    result.reserve(budget);
    size_t p = 0, f = 0;
    for (uint32_t i = 0; i < budget; ++i)
    {
        // Reserve one in four selections for age alone. Permanently unknown
        // regions cannot consume every update and starve valid visible probes.
        const bool fairnessTurn = (m_selectionSerial & 3u) == 3u;
        auto& list = fairnessTurn ? fair : priority;
        size_t& cursor = fairnessTurn ? f : p;
        // Code Modification - Probe GI Classification: The priority list can be shorter than the budget; the original lists are
        // equal in size, so this limit is the budget there.
        const size_t limit = fairnessTurn ? budget : priorityBudget;
        while (cursor < limit && m_schedule[list[cursor]].inFlight) ++cursor;
        if (cursor == limit) break;
        // End of Code Modification - Probe GI Classification
        const uint32_t index = list[cursor++];
        auto& schedule = m_schedule[index];
        // Code Modification - Probe Surface Priority: Stop marking after all initial candidates have been scheduled.
        if (stats && !fairnessTurn && surfacePriority(index))
            ++stats->visiblePrioritized;
        if (countInitial && schedule.lastSelection == 0)
            --initialRemaining;
        // End of Code Modification - Probe Surface Priority
        schedule.inFlight = true;
        schedule.lastSelection = ++m_selectionSerial;
        schedule.pendingSequence = m_selectionSerial;
        const ProbeDesc& desc = m_current.probes[index];
        result.push_back(UpdateToken{index, desc.generation, desc.epoch, schedule.pendingSequence, m_lightingRevision, schedule.geometryRevision});
    }
    if (countInitial) stats->needsInitialMarks = initialRemaining > 0; // Code Modification - Probe Surface Priority
    // End of Code Modification - Probe GI Scheduling
    return result;
}

bool Field::TokenMatches(const UpdateToken& token) const
{
    if (token.probe >= m_current.probes.size()) return false;
    const ProbeDesc& p = m_current.probes[token.probe];
    return (p.flags & Allocated) && p.generation == token.generation && p.epoch == token.epoch &&
        token.sequence != 0 && m_schedule[token.probe].pendingSequence == token.sequence;
}

bool Field::Commit(const UpdateToken& token, TraceStatus status, Vec3 cellOffset, bool inactive, uint8_t backfaceRatio) // Code Modification - Probe GI Classification; Probe GI Sphere Debug
{
    if (!TokenMatches(token) || !m_schedule[token.probe].inFlight)
    {
        ++m_counters.rejectedCommits;
        return false;
    }
    ProbeDesc& p = m_current.probes[token.probe];
    Schedule& schedule = m_schedule[token.probe];
    schedule.inFlight = false;
    if (status != TraceStatus::Relocate && status != TraceStatus::Unknown) schedule.backfaceRatio = std::min<uint8_t>(backfaceRatio, uint8_t(254)); // Code Modification - Probe GI Sphere Debug
    // Code Modification - Probe Surface Placement: Transfer the slot to the new position before publishing another sample.
    // Code Modification - Probe GI Relocation: The reserved descriptor word counts the moves; the GPU ignores it. A probe
    // that used every move and still asks for another keeps its position and is reported as an invalid placement, as
    // without relocation, so it is not re-traced forever.
    if (status == TraceStatus::Relocate && (p.flags & Relocated) && p.reserved >= m_relocationSteps && m_relocationSteps > 1u)
        status = TraceStatus::InvalidPlacement;
    // End of Code Modification - Probe GI Relocation
    if (status == TraceStatus::Relocate)
    {
        // Code Modification - Probe GI Relocation: Up to the configured number of moves.
        if (((p.flags & Relocated) && p.reserved >= m_relocationSteps) || !IsFinite(cellOffset) || std::fabs(cellOffset.x) > 0.45f
            || std::fabs(cellOffset.y) > 0.45f || std::fabs(cellOffset.z) > 0.45f)
            return false;
        p.position[0] = (float(p.worldCell[0]) + cellOffset.x) * p.cellSize;
        p.position[1] = (float(p.worldCell[1]) + cellOffset.y) * p.cellSize;
        p.position[2] = (float(p.worldCell[2]) + cellOffset.z) * p.cellSize;
        p.generation = NextVersion(p.generation);
        p.flags = Allocated | Dirty | Relocated;
        ++p.reserved;
        // End of Code Modification - Probe GI Relocation
        return true;
    }
    // End of Code Modification - Probe Surface Placement
    if (status == TraceStatus::Complete)
    {
        // A soft change may arrive while this dispatch is still in flight.
        // Its sample remains usable, but it must not acknowledge newer content.
        const bool needsGeometry = token.geometryRevision != schedule.geometryRevision;
        p.flags = Allocated | Valid | (p.flags & Relocated) | (token.lightingRevision == m_lightingRevision ? 0u : Dirty)
            | (needsGeometry ? (Dirty | GeometryDirty) : 0u)
            | (inactive ? Inactive : 0u); // Code Modification - Probe GI Classification
        schedule.lastCompletion = m_current.frame;
        ++m_counters.completed;
    }
    else if (status == TraceStatus::InvalidPlacement)
    {
        p.flags = Allocated | Dirty | InvalidLocation | (p.flags & Relocated);
        ++m_counters.invalidPlacement;
    }
    else
    {
        // The GPU must skip atlas publication on unknown rays. Keeping a valid
        // previous value is allowed only when no invalidation occurred.
        p.flags |= Dirty;
        ++m_counters.unknown;
    }
    return true;
}

void Field::Cancel(const UpdateToken& token)
{
    if (!TokenMatches(token)) return;
    m_schedule[token.probe].inFlight = false;
    m_current.probes[token.probe].flags |= Dirty;
}

void Field::InvalidateProbe(uint32_t index, bool changeGeneration)
{
    ProbeDesc& p = m_current.probes[index];
    if (!(p.flags & Allocated)) return;
    // Code Modification - Probe Surface Placement: Geometry changes release the previous surface adjustment.
    if (changeGeneration)
    {
        p.generation = NextVersion(p.generation);
        if (p.flags & Relocated)
        {
            for (int axis = 0; axis < 3; ++axis)
                p.position[axis] = float(p.worldCell[axis]) * p.cellSize;
            p.flags &= ~Relocated;
            p.reserved = 0; // Code Modification - Probe GI Relocation
        }
    }
    p.flags = Allocated | Dirty | (p.flags & Relocated);
    // End of Code Modification - Probe Surface Placement
    p.epoch = m_current.lightingEpoch;
    m_schedule[index].inFlight = false;
    // Preserve age through invalidation. Restarting every age on each scene
    // change repeatedly selects the same nearby cells and starves the rest.
}

void Field::MarkLightingDirty()
{
    if (!m_configured) return;
    ++m_lightingRevision;
    for (ProbeDesc& probe : m_current.probes)
        if (probe.flags & Allocated) probe.flags |= Dirty;
}

void Field::InvalidateLighting()
{
    m_current.lightingEpoch = NextVersion(m_current.lightingEpoch);
    ++m_lightingRevision;
    for (uint32_t i = 0; i < m_current.probes.size(); ++i) InvalidateProbe(i, false);
}

void Field::InvalidateAllGeometry()
{
    for (uint32_t i = 0; i < m_current.probes.size(); ++i) InvalidateProbe(i, true);
}

void Field::InvalidateGeometry(const Bounds& changedGeometry, float influenceDistance)
{
    if (!IsFinite(changedGeometry.minimum) || !IsFinite(changedGeometry.maximum) ||
        changedGeometry.minimum.x > changedGeometry.maximum.x || changedGeometry.minimum.y > changedGeometry.maximum.y ||
        changedGeometry.minimum.z > changedGeometry.maximum.z || !std::isfinite(influenceDistance) || influenceDistance < 0)
    {
        InvalidateAllGeometry();
        return;
    }
    const Vec3 reach(influenceDistance, influenceDistance, influenceDistance);
    const Bounds affected{changedGeometry.minimum - reach, changedGeometry.maximum + reach};
    for (uint32_t i = 0; i < m_current.probes.size(); ++i)
        if (affected.Contains(Position(m_current.probes[i]))) InvalidateProbe(i, true);
}

// Code Modification - Probe GI: Revalidate moving occluders without resetting the entire multibounce field.
void Field::RefreshGeometry(const Bounds& changedGeometry, float influenceDistance)
{
    if (!IsFinite(changedGeometry.minimum) || !IsFinite(changedGeometry.maximum) ||
        changedGeometry.minimum.x > changedGeometry.maximum.x || changedGeometry.minimum.y > changedGeometry.maximum.y ||
        changedGeometry.minimum.z > changedGeometry.maximum.z || !std::isfinite(influenceDistance) || influenceDistance < 0)
    {
        InvalidateAllGeometry();
        return;
    }

    const Vec3 reach(influenceDistance, influenceDistance, influenceDistance);
    const Bounds affected{changedGeometry.minimum - reach, changedGeometry.maximum + reach};
    for (uint32_t i = 0; i < m_current.probes.size(); ++i)
    {
        auto& probe = m_current.probes[i];
        if (!(probe.flags & Allocated) || !affected.Contains(Position(probe)))
            continue;
        const float padding = probe.cellSize * 0.5f;
        const Vec3 offset(padding, padding, padding);
        const Bounds unsafe{changedGeometry.minimum - offset, changedGeometry.maximum + offset};
        if (unsafe.Contains(Position(probe)))
            InvalidateProbe(i, true);
        else
        {
            probe.flags |= Dirty | GeometryDirty;
            ++m_schedule[i].geometryRevision;
        }
    }
}
// End of Code Modification - Probe GI

Corners Field::FindCorners(Vec3 worldPosition, bool requireValid) const
{
    Corners result;
    result.probes.fill(InvalidProbe);
    result.weights.fill(0);
    if (!m_initialized || !IsFinite(worldPosition)) return result;
    for (uint32_t level = 0; level < m_current.clipmaps.size(); ++level)
    {
        const ClipmapDesc& clip = m_current.clipmaps[level];
        int32_t base[3];
        if (!CellCoordinate(worldPosition.x, clip.cellSize, base[0]) ||
            !CellCoordinate(worldPosition.y, clip.cellSize, base[1]) ||
            !CellCoordinate(worldPosition.z, clip.cellSize, base[2])) continue;
        bool inside = true;
        for (int a = 0; a < 3; ++a)
            inside = inside && base[a] >= clip.minCell[a] && base[a] + 1 < clip.minCell[a] + int32_t(clip.resolution);
        if (!inside) continue;
        std::array<uint32_t, 8> indices;
        bool valid = true;
        for (uint32_t corner = 0; corner < 8; ++corner)
        {
            // Code Modification - Probe Sparse Allocation: Resolve logical corners through the shared lookup table.
            const int32_t cell[] = {base[0] + int32_t(corner & 1u), base[1] + int32_t((corner >> 1u) & 1u),
                base[2] + int32_t((corner >> 2u) & 1u)};
            const uint32_t index = m_current.indirection[CellIndex(clip, cell)];
            indices[corner] = index;
            valid = valid && index != InvalidProbe && (m_current.probes[index].flags & Valid);
            // End of Code Modification - Probe Sparse Allocation
        }
        if (requireValid && !valid) continue;
        const float t[3] = { Clamp(worldPosition.x / clip.cellSize - float(base[0]), 0, 1),
            Clamp(worldPosition.y / clip.cellSize - float(base[1]), 0, 1), Clamp(worldPosition.z / clip.cellSize - float(base[2]), 0, 1) };
        result.probes = indices;
        result.clipmap = level;
        for (uint32_t corner = 0; corner < 8; ++corner)
            result.weights[corner] = ((corner & 1u) ? t[0] : 1-t[0]) *
                ((corner & 2u) ? t[1] : 1-t[1]) * ((corner & 4u) ? t[2] : 1-t[2]);
        return result;
    }
    return result;
}

Statistics Field::GetStatistics() const
{
    Statistics s = m_counters;
    for (size_t i = 0; i < m_current.probes.size(); ++i)
    {
        const uint32_t flags = m_current.probes[i].flags;
        s.allocated += (flags & Allocated) != 0;
        s.valid += (flags & Valid) != 0;
        s.dirty += (flags & Dirty) != 0;
        s.inFlight += m_schedule[i].inFlight;
    }
    return s;
}
}
