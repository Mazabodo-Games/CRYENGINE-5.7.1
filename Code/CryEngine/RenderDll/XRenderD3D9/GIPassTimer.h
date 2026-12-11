// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once
// The D3D11 types come from the renderer precompiled header (under D3D12 from its own d3d11 declarations), so <d3d11.h> is
// not included here: including it beside the D3D12 declarations redefines them.
#include <wrl/client.h>
#include <string>
#include <algorithm>

namespace GIPassTiming
{
using Microsoft::WRL::ComPtr;
// Code Modification - GI Pass Timing: Shared by Split Radiance Cascades (e_ti_SRC_Stats 3) and Probe GI (-gipasslog); moved
// here from SRCRenderer.cpp unchanged except for the log label. Times each pass with timestamp queries
// recorded on the same context as the dispatches. Under D3D12 the profiler sections (level 2) are written into the
// engine's own command list, so they did not bracket the passes this context submits; these queries do. Results are
// read back frames later without waiting (a slot still in flight skips that frame), averaged over 120 frames and logged.
// Off by default: nothing is created or recorded below level 3.
class PassTimer
{
public:
	static constexpr uint32_t Frames = 4, MaxMarks = 12, Window = 120;

	bool Begin(ID3D11Device* device, ID3D11DeviceContext* context, const char* label)
	{
		m_label = label;
		if (!m_created && !Create(device))
			return false;
		m_slot = m_frame++ % Frames;
		if (m_pending[m_slot] && !Collect(context, m_slot))
			return false;
		context->Begin(m_disjoint[m_slot].Get());
		context->End(m_stamps[m_slot][0].Get());
		m_count = 1;
		QueryPerformanceCounter(&m_cpuStart);
		return true;
	}
	void Mark(ID3D11DeviceContext* context, const char* name)
	{
		if (m_count >= MaxMarks)
			return;
		m_names[m_count] = name;
		context->End(m_stamps[m_slot][m_count++].Get());
	}
	void End(ID3D11DeviceContext* context)
	{
		context->End(m_disjoint[m_slot].Get());
		m_used[m_slot] = m_count;
		m_pending[m_slot] = true;
		LARGE_INTEGER now, frequency;
		QueryPerformanceCounter(&now);
		QueryPerformanceFrequency(&frequency);
		m_cpuSum += double(now.QuadPart - m_cpuStart.QuadPart) * 1000.0 / double(frequency.QuadPart);
		++m_cpuSamples;
	}

private:
	bool Create(ID3D11Device* device)
	{
		D3D11_QUERY_DESC disjoint = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, stamp = { D3D11_QUERY_TIMESTAMP, 0 };
		for (uint32_t f = 0; f < Frames; ++f)
		{
			if (FAILED(device->CreateQuery(&disjoint, m_disjoint[f].ReleaseAndGetAddressOf())))
				return false;
			for (uint32_t i = 0; i < MaxMarks; ++i)
				if (FAILED(device->CreateQuery(&stamp, m_stamps[f][i].ReleaseAndGetAddressOf())))
					return false;
		}
		m_created = true;
		return true;
	}
	bool Collect(ID3D11DeviceContext* context, uint32_t slot)
	{
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
		if (context->GetData(m_disjoint[slot].Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
			return false;
		UINT64 stamps[MaxMarks] = {};
		for (uint32_t i = 0; i < m_used[slot]; ++i)
			if (context->GetData(m_stamps[slot][i].Get(), &stamps[i], sizeof(UINT64), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
				return false;
		m_pending[slot] = false;
		if (disjoint.Disjoint || !disjoint.Frequency || m_used[slot] < 2)
			return true;
		const double toMs = 1000.0 / double(disjoint.Frequency);
		for (uint32_t i = 1; i < m_used[slot]; ++i)
			m_sum[i] += double(stamps[i] - stamps[i - 1]) * toMs;
		m_total += double(stamps[m_used[slot] - 1] - stamps[0]) * toMs;
		if (++m_samples >= Window)
		{
			std::string line;
			char item[64];
			for (uint32_t i = 1; i < m_used[slot]; ++i)
			{
				cry_sprintf(item, " %s=%.3f", m_names[i] ? m_names[i] : "?", m_sum[i] / m_samples);
				line += item;
			}
			CryLogAlways("%s pass timing (GPU ms, %u frames):%s total=%.3f cpuRecord=%.3f",
				m_label, m_samples, line.c_str(), m_total / m_samples, m_cpuSamples ? m_cpuSum / m_cpuSamples : 0.0);
			std::fill(m_sum, m_sum + MaxMarks, 0.0);
			m_total = m_cpuSum = 0.0;
			m_samples = m_cpuSamples = 0;
		}
		return true;
	}

	ComPtr<ID3D11Query> m_disjoint[Frames], m_stamps[Frames][MaxMarks];
	uint32_t m_used[Frames] = {};
	bool m_pending[Frames] = {};
	bool m_created = false;
	uint32_t m_frame = 0, m_slot = 0, m_count = 0, m_samples = 0, m_cpuSamples = 0;
	const char* m_names[MaxMarks] = {};
	const char* m_label = "GI";
	double m_sum[MaxMarks] = {}, m_total = 0.0, m_cpuSum = 0.0;
	LARGE_INTEGER m_cpuStart = {};
};
// End of Code Modification - GI Pass Timing
} // namespace GIPassTiming
