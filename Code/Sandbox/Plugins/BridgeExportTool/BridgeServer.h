// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Server: Named pipe server for the Blender and 3ds Max bridge clients.
// Control messages are small JSON documents framed by a 4 byte little-endian length. Bulk geometry never goes
// through the pipe: the client creates a named file mapping and only sends its name and size, so a large mesh costs
// one memcpy on this side instead of a serialisation round trip.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <atomic>
#include <mutex>
#include <thread>

class CBridgeServer
{
public:
	static CBridgeServer& Get();

	void    Start();
	void    Stop();

	QString GetPipeName() const { return m_pipeName; }
	//! Writes the discovery file again, for instance after a level change.
	void    PublishDiscovery();
	//! JSON summary of the server (pipe, project, level, last request timings).
	QString GetStatusJson();
	//! Timings of the last import, as JSON.
	QString GetTimingsJson();
	void    SetLastTimings(const QJsonObject& timings);

private:
	CBridgeServer() = default;

	void       Run();
	void       ServeClient(void* pipeHandle);
	QByteArray HandleRequest(const QByteArray& request);
	//! Runs the function on the editor thread and waits; gives up when the server is stopping, so editor
	//! shutdown can never dead-lock against a client request.
	bool       RunOnEditorThread(const std::function<void()>& function);

	QString           m_pipeName;
	QString           m_discoveryFile;
	std::thread       m_thread;
	std::atomic<bool> m_stopping { false };
	std::atomic<bool> m_running { false };
	std::mutex        m_timingsMutex;
	QJsonObject       m_lastTimings;
};
// End of Code Modification - Bridge Export Tool Server
