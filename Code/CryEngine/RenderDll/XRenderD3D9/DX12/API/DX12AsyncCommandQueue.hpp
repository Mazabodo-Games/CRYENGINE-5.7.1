// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <atomic>

#include <CryThreading/IThreadManager.h>
#include <concqueue/concqueue.hpp>
#include "DX12Base.hpp"
#include <CryThreading/CryThread.h>

namespace NCryDX12
{

class CCommandList;
class CCommandListPool;

class CAsyncCommandQueue : public IThread
{
public:
	static const int MAX_FRAMES_GPU_LAG = 1;   // Maximum number of frames GPU can lag behind CPU. TODO: tie to cvar

	CAsyncCommandQueue();
	~CAsyncCommandQueue();

	bool IsSynchronous();
	void Init(CCommandListPool* pCommandListPool);
	void Clear();
	void Flush(UINT64 lowerBoundFenceValue = ~0ULL);

	// Code Modification - DX12 Swap Chain Present: Report completion to the chain that submitted this task.
	void Present(IDXGISwapChain3ToCall* pSwapChain, std::atomic<HRESULT>& presentResult, UINT SyncInterval, UINT Flags, const DXGI_SWAP_CHAIN_DESC& Desc, std::atomic<bool>& presentPending);
	void ResetCommandList(CCommandList* pCommandList);
	void ExecuteCommandLists(UINT NumCommandLists, ID3D12CommandList* const* ppCommandLists);
	void Signal(ID3D12Fence* pFence, const UINT64 Value);
	void Wait(ID3D12Fence* pFence, const UINT64 Value);
	void Wait(ID3D12Fence** pFences, const UINT64(&Values)[CMDQUEUE_NUM]);

#ifdef DX12_LINKEDADAPTER
	void SyncAdapters(ID3D12Fence* pFence, const UINT64 Value);
#endif

private:

	enum eTaskType
	{
		eTT_ExecuteCommandList,
		eTT_ResetCommandList,
		eTT_PresentBackbuffer,
		eTT_SignalFence,
		eTT_WaitForFence,
		eTT_WaitForFences,
		eTT_SyncAdapters
	};

	struct STaskArgs
	{
		CCommandListPool*   pCommandListPool;
		volatile int*       QueueFramesCounter;
	};

	struct SExecuteCommandlist
	{
		ID3D12CommandList* pCommandList;

		void               Process(const STaskArgs& args);
	};

	struct SResetCommandlist
	{
		CCommandList* pCommandList;

		void          Process(const STaskArgs& args);
	};

	struct SSignalFence
	{
		ID3D12Fence* pFence;
		UINT64       FenceValue;

		void         Process(const STaskArgs& args);
	};

	struct SWaitForFence
	{
		ID3D12Fence* pFence;
		UINT64       FenceValue;

		void         Process(const STaskArgs& args);
	};

	struct SWaitForFences
	{
		ID3D12Fence** pFences;
		UINT64        FenceValues[CMDQUEUE_NUM];

		void          Process(const STaskArgs& args);
	};

#ifdef DX12_LINKEDADAPTER
	struct SSyncAdapters
	{
		ID3D12Fence* pFence;
		UINT64       FenceValue;

		void         Process(const STaskArgs& args);
	};
#endif

	struct SPresentBackbuffer
	{
		IDXGISwapChain3ToCall*      pSwapChain;
		// Code Modification - DX12 Swap Chain Present: The caller also reads the last result during asynchronous submission.
		std::atomic<HRESULT>*       pPresentResult;
		UINT                        SyncInterval;
		UINT                        Flags;
		const DXGI_SWAP_CHAIN_DESC* Desc;
		// Code Modification - DX12 Swap Chain Present: The chain waits for this task before destroying its state.
		std::atomic<bool>*          pPresentPending;
		// Code Modification - DLSS Reflex and Frame Generation: Render frame id of the presented frame (PCL present markers).
		uint32                      FrameIndex;

		void                        Process(const STaskArgs& args);
	};

	struct SSubmissionTask
	{
		eTaskType type;

		union
		{
			SExecuteCommandlist ExecuteCommandList;
			SResetCommandlist   ResetCommandList;
			SSignalFence        SignalFence;
			SWaitForFence       WaitForFence;
			SWaitForFences      WaitForFences;

#ifdef DX12_LINKEDADAPTER
			SSyncAdapters       SyncAdapters;
#endif

			SPresentBackbuffer  PresentBackbuffer;
		} Data;

		template<typename TaskType>
		void Process(const STaskArgs& args)
		{
			TaskType* pTask = reinterpret_cast<TaskType*>(&Data);
			pTask->Process(args);
		}
	};

	template<typename TaskType>
	void AddTask(SSubmissionTask& task)
	{
		if (!IsSynchronous())
		{
			// Code Modification - DX12 Submission Drain: Count the task before publishing it to the worker.
			m_pendingTasks.fetch_add(1, std::memory_order_relaxed);
			m_TaskQueue.enqueue(task);
			m_TaskEvent.Release();
		}
		else
		{
			Flush();
			STaskArgs taskArgs = { m_pCmdListPool, &m_QueuedFramesCounter };
			task.Process<TaskType>(taskArgs);
		}
	}

	void ThreadEntry() override;

	volatile int                            m_QueuedFramesCounter;
	// Code Modification - DX12 Submission Drain: Idle means that every submitted CPU task has finished.
	std::atomic<bool>                       m_stopRequested{ false };
	std::atomic<unsigned int>               m_pendingTasks{ 0 };
	// End of Code Modification - DX12 Submission Drain

	CCommandListPool*                       m_pCmdListPool;
	ConcQueue<UnboundMPSC, SSubmissionTask> m_TaskQueue;
	CryFastSemaphore                        m_TaskEvent;
};

}
