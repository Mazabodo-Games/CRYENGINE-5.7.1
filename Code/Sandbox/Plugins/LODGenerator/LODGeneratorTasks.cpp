// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Background Tasks: Worker thread, main-thread dispatch and cooperative cancel.
#include "StdAfx.h"
#include "LODGeneratorTasks.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace LODGeneratorTasks
{
namespace
{
std::atomic<bool> g_cancelRequested(false);
std::atomic<int>  g_stepProgressPermille(-1);
}

bool IsMainThread()
{
	return !QCoreApplication::instance() || QThread::currentThread() == QCoreApplication::instance()->thread();
}

void RunOnMainThread(const std::function<void()>& function)
{
	if (IsMainThread())
	{
		function();
		return;
	}
	// The main thread is always inside RunInBackground's event loop while a worker exists, so the
	// blocking queued call is serviced promptly and cannot deadlock.
	QMetaObject::invokeMethod(QCoreApplication::instance(), function, Qt::BlockingQueuedConnection);
}

bool RunInBackground(const std::function<void()>& function)
{
	auto guardedCall = [&function]() -> bool
	{
		try
		{
			function();
			return true;
		}
		catch (...)
		{
			return false;
		}
	};

	if (!IsMainThread())
	{
		return guardedCall();
	}

	QEventLoop loop;
	std::atomic<bool> finished(false);
	bool succeeded = false;
	std::thread worker([&]()
	{
		succeeded = guardedCall();
		finished = true;
		// Queued: if the loop has not started yet the quit request waits in its event queue.
		QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
	});
	if (!finished)
	{
		// Deferred deletes posted from inside this loop are held by Qt until the loop exits, so the
		// owning window cannot be destroyed underneath the running job.
		loop.exec(QEventLoop::AllEvents);
	}
	worker.join();
	return succeeded;
}

void ParallelFor(int count, const std::function<void(int)>& function)
{
	if (count <= 0)
	{
		return;
	}
	const int threadCount = std::max(1, std::min(count, static_cast<int>(std::thread::hardware_concurrency())));
	if (threadCount == 1)
	{
		for (int index = 0; index < count && !IsCancelRequested(); ++index)
		{
			function(index);
		}
		return;
	}

	std::atomic<int> nextIndex(0);
	auto run = [&]()
	{
		for (;;)
		{
			if (IsCancelRequested())
			{
				return;
			}
			const int index = nextIndex.fetch_add(1);
			if (index >= count)
			{
				return;
			}
			function(index);
		}
	};
	std::vector<std::thread> workers;
	workers.reserve(threadCount - 1);
	for (int worker = 1; worker < threadCount; ++worker)
	{
		workers.emplace_back(run);
	}
	run();
	for (std::thread& worker : workers)
	{
		worker.join();
	}
}

void ResetCancel()
{
	g_cancelRequested = false;
	g_stepProgressPermille = -1;
}

void RequestCancel()
{
	g_cancelRequested = true;
}

bool IsCancelRequested()
{
	return g_cancelRequested;
}

void SetStepProgress(float fraction)
{
	g_stepProgressPermille = fraction < 0.0f ? -1 : static_cast<int>(clamp_tpl(fraction, 0.0f, 1.0f) * 1000.0f + 0.5f);
}

float GetStepProgress()
{
	const int permille = g_stepProgressPermille;
	return permille < 0 ? -1.0f : static_cast<float>(permille) / 1000.0f;
}
} // namespace LODGeneratorTasks
// End of Code Modification - LOD Generator Background Tasks
