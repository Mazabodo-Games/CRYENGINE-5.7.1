// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Server: Pipe server thread, discovery file and editor-thread dispatch.
#include "StdAfx.h"
#include "BridgeServer.h"
#include "BridgeImporter.h"

#include <IEditor.h>
#include <PathUtils.h>
#include <CrySystem/IProjectManager.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo> // Bridge Export Tool Engine Selection
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

#include <chrono>
#include <future>
#include <memory>
#include <vector>

namespace Private_BridgeServer
{
// A frame larger than this is not a control message; geometry travels through shared memory.
constexpr uint32 kMaxFrameBytes = 64u * 1024u * 1024u;

bool ReadExact(HANDLE pipe, void* pBuffer, DWORD size)
{
	uint8* pBytes = static_cast<uint8*>(pBuffer);
	DWORD done = 0;
	while (done < size)
	{
		DWORD read = 0;
		if (!ReadFile(pipe, pBytes + done, size - done, &read, nullptr) || read == 0)
		{
			return false;
		}
		done += read;
	}
	return true;
}

bool WriteExact(HANDLE pipe, const void* pBuffer, DWORD size)
{
	const uint8* pBytes = static_cast<const uint8*>(pBuffer);
	DWORD done = 0;
	while (done < size)
	{
		DWORD written = 0;
		if (!WriteFile(pipe, pBytes + done, size - done, &written, nullptr) || written == 0)
		{
			return false;
		}
		done += written;
	}
	return true;
}

QByteArray ErrorReply(const QString& message)
{
	QJsonObject reply;
	reply["ok"] = false;
	reply["error"] = message;
	return QJsonDocument(reply).toJson(QJsonDocument::Compact);
}

//! Copies the client's file mapping into memory owned by this process, so the client can release it at once.
bool CopySharedMemory(const QString& name, qint64 size, std::vector<uint8>& blob, QString& error)
{
	if (size <= 0)
	{
		blob.clear();
		return true;
	}
	HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, reinterpret_cast<const wchar_t*>(name.utf16()));
	if (!mapping)
	{
		error = QString("Could not open the shared memory block %1 (error %2).").arg(name).arg(GetLastError());
		return false;
	}
	const void* pView = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, static_cast<SIZE_T>(size));
	if (!pView)
	{
		error = QString("Could not map the shared memory block %1 (error %2).").arg(name).arg(GetLastError());
		CloseHandle(mapping);
		return false;
	}
	blob.resize(static_cast<size_t>(size));
	memcpy(blob.data(), pView, static_cast<size_t>(size));
	UnmapViewOfFile(pView);
	CloseHandle(mapping);
	return true;
}

double NowMilliseconds()
{
	using namespace std::chrono;
	return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
} // namespace Private_BridgeServer

CBridgeServer& CBridgeServer::Get()
{
	static CBridgeServer server;
	return server;
}

void CBridgeServer::Start()
{
	if (m_running)
	{
		return;
	}
	m_pipeName = QString("\\\\.\\pipe\\BridgeExportTool_%1").arg(GetCurrentProcessId());
	const QString folder = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("BridgeExportTool/servers");
	QDir().mkpath(folder);
	m_discoveryFile = QDir(folder).filePath(QString("%1.json").arg(GetCurrentProcessId()));
	m_stopping = false;
	m_running = true;
	m_thread = std::thread([this]() { Run(); });
	PublishDiscovery();
	CryLog("Bridge Export Tool: listening on %s", m_pipeName.toUtf8().constData());
}

void CBridgeServer::Stop()
{
	if (!m_running)
	{
		return;
	}
	m_stopping = true;
	// ConnectNamedPipe blocks; a throw-away client connection wakes the thread so it can see the stop flag.
	HANDLE wake = CreateFileW(reinterpret_cast<const wchar_t*>(m_pipeName.utf16()), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
	if (wake != INVALID_HANDLE_VALUE)
	{
		CloseHandle(wake);
	}
	if (m_thread.joinable())
	{
		m_thread.join();
	}
	m_running = false;
	QFile::remove(m_discoveryFile);
}

// Code Modification - Bridge Export Tool Engine Selection: The DCC tools pick the Sandbox by engine and project when
// several are open, so each server names the engine folder it runs from (the folder above bin\win_x64).
static QString EngineRootFolder()
{
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	QDir folder = QFileInfo(QString::fromWCharArray(path)).absoluteDir(); // bin/win_x64
	folder.cdUp();
	folder.cdUp();
	return folder.absolutePath();
}
// End of Code Modification - Bridge Export Tool Engine Selection

void CBridgeServer::PublishDiscovery()
{
	QJsonObject info;
	info["pid"] = static_cast<qint64>(GetCurrentProcessId());
	info["pipe"] = m_pipeName;
	info["tool"] = "Bridge Export Tool";
	info["engine"] = EngineRootFolder(); // Bridge Export Tool Engine Selection
	if (gEnv && gEnv->pSystem && gEnv->pSystem->GetIProjectManager())
	{
		info["project"] = QString::fromUtf8(gEnv->pSystem->GetIProjectManager()->GetProjectFilePath());
	}
	if (GetIEditor())
	{
		info["level"] = QString::fromUtf8(GetIEditor()->GetLevelName());
		info["assets"] = QString::fromUtf8(PathUtil::GetGameProjectAssetsPath().c_str());
	}
	info["updated"] = QDateTime::currentDateTime().toString(Qt::ISODate);
	QFile file(m_discoveryFile);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		file.write(QJsonDocument(info).toJson());
	}
}

QString CBridgeServer::GetStatusJson()
{
	QJsonObject status;
	status["running"] = m_running.load();
	status["pipe"] = m_pipeName;
	status["discovery"] = m_discoveryFile;
	status["pid"] = static_cast<qint64>(GetCurrentProcessId());
	status["level"] = QString::fromUtf8(GetIEditor()->GetLevelName());
	status["level_ready"] = GetIEditor()->IsDocumentReady();
	status["assets"] = QString::fromUtf8(PathUtil::GetGameProjectAssetsPath().c_str());
	// Code Modification - Bridge Export Tool Engine Selection: Engine and project for the DCC's Settings.
	status["engine"] = EngineRootFolder();
	if (gEnv && gEnv->pSystem && gEnv->pSystem->GetIProjectManager())
		status["project"] = QString::fromUtf8(gEnv->pSystem->GetIProjectManager()->GetProjectFilePath());
	// End of Code Modification - Bridge Export Tool Engine Selection
	{
		std::lock_guard<std::mutex> lock(m_timingsMutex);
		status["last"] = m_lastTimings;
	}
	return QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact));
}

QString CBridgeServer::GetTimingsJson()
{
	std::lock_guard<std::mutex> lock(m_timingsMutex);
	return QString::fromUtf8(QJsonDocument(m_lastTimings).toJson(QJsonDocument::Compact));
}

void CBridgeServer::SetLastTimings(const QJsonObject& timings)
{
	std::lock_guard<std::mutex> lock(m_timingsMutex);
	m_lastTimings = timings;
}

bool CBridgeServer::RunOnEditorThread(const std::function<void()>& function)
{
	auto pDone = std::make_shared<std::promise<void>>();
	std::future<void> done = pDone->get_future();
	QMetaObject::invokeMethod(QCoreApplication::instance(), [function, pDone]()
	{
		function();
		pDone->set_value();
	}, Qt::QueuedConnection);
	while (done.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready)
	{
		if (m_stopping)
		{
			return false;
		}
	}
	return true;
}

void CBridgeServer::Run()
{
	auto createInstance = [this]()
	{
		return CreateNamedPipeW(
			reinterpret_cast<const wchar_t*>(m_pipeName.utf16()),
			PIPE_ACCESS_DUPLEX,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
			PIPE_UNLIMITED_INSTANCES,
			1 << 16, 1 << 16, 0, nullptr);
	};
	HANDLE pipe = createInstance();
	while (!m_stopping)
	{
		if (pipe == INVALID_HANDLE_VALUE)
		{
			CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Bridge Export Tool: could not create the pipe (error %u).", GetLastError());
			return;
		}
		const BOOL connected = ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
		// The next instance exists before this client is served, so a client that reconnects right away (status
		// check followed by a send) never finds the pipe name missing; it simply waits for its turn.
		HANDLE next = m_stopping ? INVALID_HANDLE_VALUE : createInstance();
		if (connected && !m_stopping)
		{
			// One client at a time keeps the editor-side import strictly ordered; DCC clients send short bursts.
			ServeClient(pipe);
		}
		DisconnectNamedPipe(pipe);
		CloseHandle(pipe);
		pipe = next;
	}
	if (pipe != INVALID_HANDLE_VALUE)
	{
		CloseHandle(pipe);
	}
}

void CBridgeServer::ServeClient(void* pipeHandle)
{
	using namespace Private_BridgeServer;
	HANDLE pipe = static_cast<HANDLE>(pipeHandle);
	while (!m_stopping)
	{
		uint32 size = 0;
		if (!ReadExact(pipe, &size, sizeof(size)) || size == 0 || size > kMaxFrameBytes)
		{
			return;
		}
		QByteArray request(static_cast<int>(size), Qt::Uninitialized);
		if (!ReadExact(pipe, request.data(), size))
		{
			return;
		}
		const QByteArray reply = HandleRequest(request);
		const uint32 replySize = static_cast<uint32>(reply.size());
		if (!WriteExact(pipe, &replySize, sizeof(replySize)) || !WriteExact(pipe, reply.constData(), replySize))
		{
			return;
		}
		FlushFileBuffers(pipe);
	}
}

QByteArray CBridgeServer::HandleRequest(const QByteArray& requestBytes)
{
	using namespace Private_BridgeServer;
	const double receivedAt = NowMilliseconds();
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(requestBytes, &parseError);
	if (!document.isObject())
	{
		return ErrorReply(QString("Invalid request: %1").arg(parseError.errorString()));
	}
	const QJsonObject request = document.object();
	const QString command = request.value("cmd").toString();

	if (command == "hello" || command == "status")
	{
		QByteArray reply;
		RunOnEditorThread([this, &reply]()
		{
			PublishDiscovery();
			QJsonObject object = QJsonDocument::fromJson(GetStatusJson().toUtf8()).object();
			object["ok"] = true;
			object["protocol"] = 1;
			reply = QJsonDocument(object).toJson(QJsonDocument::Compact);
		});
		return reply.isEmpty() ? ErrorReply("The editor is shutting down.") : reply;
	}

	if (command == "send_props")
	{
		std::vector<uint8> blob;
		QString error;
		const double copyStart = NowMilliseconds();
		if (!CopySharedMemory(request.value("shm").toString(), static_cast<qint64>(request.value("size").toDouble()), blob, error))
		{
			return ErrorReply(error);
		}
		const double copyMs = NowMilliseconds() - copyStart;
		QJsonObject reply;
		const bool ran = RunOnEditorThread([&]()
		{
			const double startedAt = NowMilliseconds();
			reply = CBridgeImporter::ImportProps(request, blob);
			QJsonObject timings = reply.value("timings").toObject();
			timings["shared_memory_copy_ms"] = copyMs;
			timings["queue_wait_ms"] = startedAt - receivedAt - copyMs;
			timings["server_total_ms"] = NowMilliseconds() - receivedAt;
			reply["timings"] = timings;
			SetLastTimings(timings);
		});
		if (!ran)
		{
			return ErrorReply("The editor is shutting down.");
		}
		return QJsonDocument(reply).toJson(QJsonDocument::Compact);
	}

	// Code Modification - Bridge Export Tool Characters: characters compile through the Resource Compiler even with
	// Sandbox open; the DCC then asks for the copied textures to be converted now instead of at the next start.
	if (command == "run_pending_textures")
	{
		const bool ran = RunOnEditorThread([]() { CBridgeImporter::RunPendingTextureJobs(); });
		return ran ? QByteArray("{\"ok\":true}") : ErrorReply("The editor is shutting down.");
	}
	// End of Code Modification - Bridge Export Tool Characters

	// Code Modification - Bridge Export Tool LODs: LOD jobs run after the reply, so the DCC polls their state. The status
	// is answered on this thread: the editor thread may be busy building a LOD for seconds.
	if (command == "lod_status")
	{
		return CBridgeImporter::GetLodStatusJson().toUtf8();
	}
	if (command == "add_lods")
	{
		QString reply;
		const QString cgf = request.value("cgf").toString();
		const QByteArray lods = QJsonDocument(request.value("lods").toObject()).toJson(QJsonDocument::Compact);
		const bool ran = RunOnEditorThread([&]() { reply = CBridgeImporter::AddLods(cgf, lods); });
		return ran ? reply.toUtf8() : ErrorReply("The editor is shutting down.");
	}
	if (command == "run_pending_lods")
	{
		const bool ran = RunOnEditorThread([]() { CBridgeImporter::RunPendingLodJobs(); });
		return ran ? QByteArray("{\"ok\":true}") : ErrorReply("The editor is shutting down.");
	}
	// End of Code Modification - Bridge Export Tool LODs

	if (command == "undo")
	{
		// Used by the automated tests to prove that one undo step removes the whole placement.
		RunOnEditorThread([]() { GetIEditor()->GetIUndoManager()->Undo(); });
		QJsonObject reply;
		reply["ok"] = true;
		return QJsonDocument(reply).toJson(QJsonDocument::Compact);
	}

	return ErrorReply(QString("Unknown command: %1").arg(command));
}
// End of Code Modification - Bridge Export Tool Server
