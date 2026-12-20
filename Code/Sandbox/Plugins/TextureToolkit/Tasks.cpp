// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Tasks: Keep the editor responsive during batch work.
#include "StdAfx.h"
#include "Tasks.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <atomic>
#include <thread>

namespace TextureToolkit
{
namespace Tasks
{
namespace
{
std::atomic<bool> g_busy(false);
std::atomic<bool> g_cancelRequested(false);

// Progress is written by the worker and polled by the UI; the string needs the lock.
QMutex  g_progressMutex;
int     g_progressDone = 0;
int     g_progressTotal = 0;
QString g_progressMessage;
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
	// The main thread sits in RunInBackground's event loop while a worker exists, so the blocking
	// queued call is serviced and cannot deadlock.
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

bool TryBeginJob()
{
	bool expected = false;
	if (!g_busy.compare_exchange_strong(expected, true))
	{
		return false;
	}
	// A cancel or progress left by the previous job must not leak into this one.
	g_cancelRequested = false;
	SetProgress(0, 0, QString());
	return true;
}

void EndJob()
{
	g_busy = false;
}

bool IsBusy()
{
	return g_busy;
}

void RequestCancel()
{
	g_cancelRequested = true;
}

bool IsCancelRequested()
{
	return g_cancelRequested;
}

void SetProgress(int done, int total, const QString& message)
{
	QMutexLocker lock(&g_progressMutex);
	g_progressDone = done;
	g_progressTotal = total;
	g_progressMessage = message;
}

int GetProgressDone()
{
	QMutexLocker lock(&g_progressMutex);
	return g_progressDone;
}

int GetProgressTotal()
{
	QMutexLocker lock(&g_progressMutex);
	return g_progressTotal;
}

QString GetProgressMessage()
{
	QMutexLocker lock(&g_progressMutex);
	return g_progressMessage;
}
}
}
// End of Code Modification - Texture Toolkit Tasks
