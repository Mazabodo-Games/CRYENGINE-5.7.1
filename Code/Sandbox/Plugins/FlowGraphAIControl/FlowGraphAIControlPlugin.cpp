// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Sandbox plugin that lets an external tool or script read and edit flow graphs and scene objects.
// Two entry points share the same commands:
//  - Python: flowgraph_ai.run("command", "{json arguments}")
//  - Files:  <project>/user/flowgraph_ai/requests/*.json, answered in ../responses, for tools outside the editor process.
#include "StdAfx.h"
#include "FlowGraphOperations.h"

#include <BoostPythonMacros.h>
#include <IEditor.h>
#include <IPlugin.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTimer>

#include <CryCore/Platform/platform_impl.inl>
#include <CryString/CryPath.h>
#include <CrySystem/ConsoleRegistration.h>

DECLARE_PYTHON_MODULE(flowgraph_ai);

namespace
{
int CV_fg_ai_bridge = 1;

const char* PyRun(const char* szCommand, const char* szArguments)
{
	// Python copies the text, but the pointer has to outlive this function.
	static QByteArray s_result;
	const QByteArray arguments(szArguments && *szArguments ? szArguments : "{}");
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(arguments, &parseError);
	QJsonObject result;
	if (parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		result["ok"] = false;
		result["error"] = "arguments must be a JSON object";
	}
	else if (!GetIEditor()->GetDocument())
	{
		result["ok"] = false;
		result["error"] = "the editor is still starting";
	}
	else
	{
		result = FlowGraphAIControl::RunCommand(QString::fromUtf8(szCommand ? szCommand : ""), document.object());
	}
	s_result = QJsonDocument(result).toJson(QJsonDocument::Compact);
	return s_result.constData();
}

QString BridgeFolder()
{
	CryPathString path;
	gEnv->pCryPak->AdjustFileName("%USER%/flowgraph_ai", path, ICryPak::FLAGS_FOR_WRITING);
	return QDir::fromNativeSeparators(QString::fromUtf8(path.c_str()));
}

void ProcessRequests()
{
	// Dialogs and game mode make editing unsafe, so requests wait. A command may pump messages, hence the busy flag.
	static bool s_busy = false;
	// The timer can fire while the splash screen pumps messages, before a document exists.
	if (s_busy || !CV_fg_ai_bridge || !GetIEditor()->GetDocument() || GetIEditor()->IsInGameMode() || QApplication::activeModalWidget())
		return;

	const QString root = BridgeFolder();
	const QDir requests(root + "/requests");
	const QStringList files = requests.entryList({ "*.json" }, QDir::Files, QDir::Name);
	if (files.isEmpty())
		return;

	const QString source = requests.filePath(files.first());
	const QString claimed = source + ".running";
	// Renaming claims the request, so two editors never run the same one.
	if (!QFile::rename(source, claimed))
		return;

	s_busy = true;
	QByteArray data;
	{
		QFile file(claimed);
		if (file.open(QIODevice::ReadOnly))
			data = file.readAll();
	}
	const QJsonObject request = QJsonDocument::fromJson(data).object();
	const QJsonObject response = FlowGraphAIControl::RunCommand(request["command"].toString(), request["args"].toObject());

	// Written under a temporary name first, so the reader never sees half a file.
	QDir().mkpath(root + "/responses");
	const QString target = root + "/responses/" + files.first();
	QFile file(target + ".tmp");
	if (file.open(QIODevice::WriteOnly))
	{
		file.write(QJsonDocument(response).toJson());
		file.close();
		QFile::remove(target);
		QFile::rename(target + ".tmp", target);
	}
	QFile::remove(claimed);
	s_busy = false;
}

class CFlowGraphAIControlPlugin : public IPlugin
{
public:
	CFlowGraphAIControlPlugin()
	{
		// Code Modification - Console Help Format: Split the help into short lines so the console shows it without running off screen.
		REGISTER_CVAR2("fg_ai_bridge", &CV_fg_ai_bridge, 1, VF_NULL,
		               "Lets external tools run flow graph commands\n"
		               "through <project>/user/flowgraph_ai.\n"
		               "0 = off\n"
		               "1 = on");
		// End of Code Modification - Console Help Format
		QDir().mkpath(BridgeFolder() + "/requests");
		m_timer.setInterval(250);
		QObject::connect(&m_timer, &QTimer::timeout, &ProcessRequests);
		m_timer.start();
	}

	virtual int32       GetPluginVersion() override     { return 1; }
	virtual const char* GetPluginName() override        { return "FlowGraph AI Control"; }
	virtual const char* GetPluginDescription() override { return "Flow graph and scene commands for scripts and AI tools"; }

private:
	QTimer m_timer;
};
}

REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(PyRun, flowgraph_ai, run,
                                     "Runs a FlowGraph AI Control command with JSON arguments and returns a JSON result.",
                                     "flowgraph_ai.run(str command, str jsonArguments)");

REGISTER_PLUGIN(CFlowGraphAIControlPlugin);
