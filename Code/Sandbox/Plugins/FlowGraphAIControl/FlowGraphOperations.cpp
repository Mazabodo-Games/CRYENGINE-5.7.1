// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "FlowGraphOperations.h"

// Only headers of classes exported by Sandbox.exe and EditorCommon.dll are used, so the editor itself stays unmodified.
#include "HyperGraph/FlowGraph.h"
#include "HyperGraph/FlowGraphManager.h"
#include "HyperGraph/HyperGraphNode.h"
#include "Objects/EntityObject.h"
#include "Prefabs/PrefabManager.h"

#include <CryAction/ICustomActions.h>
#include <CryAISystem/IAIAction.h>
#include <CryAISystem/IAISystem.h>
#include <CryAISystem/IAgent.h>
#include <CryFlowGraph/IFlowGraphModuleManager.h>
#include <CryFlowGraph/IFlowSystem.h>
#include <CryString/CryPath.h>
#include <CrySystem/Scaleform/IFlashUI.h>
#include <IEditor.h>
#include <IObjectManager.h>
#include <IUndoObject.h>
#include <Objects/IObjectLayer.h>
#include <Objects/ObjectLoader.h>
#include <PathUtils.h>
#include <Util/FileUtil.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegExp>

#include <map>
#include <set>

namespace FlowGraphAIControl
{
namespace
{
// Member pointers to the protected state of CHyperGraph. CHyperGraph is not exported by Sandbox.exe,
// so its non-virtual functions (GetAllEdges, SetModified) cannot be linked from a plugin.
struct SGraphState : public CHyperGraph
{
	// Every link is stored twice in the map, once under each of its two nodes.
	static size_t EdgeCount(const CHyperGraph& graph)          { return (graph.*(&SGraphState::m_edgesMap)).size() / 2; }
	static void   SetModifiedState(CHyperGraph& graph, bool b) { graph.*(&SGraphState::m_bModified) = b; }
};

// Loading a graph may open a modal warning, which would block an unattended editor.
struct SQuietWarnings
{
	SQuietWarnings()
		: pVar(gEnv->pConsole->GetCVar("sys_no_crash_dialog"))
		, previous(pVar ? pVar->GetIVal() : 0)
	{
		if (pVar)
			pVar->Set(1);
	}
	~SQuietWarnings()
	{
		if (pVar)
			pVar->Set(previous);
	}
	ICVar* pVar;
	int    previous;
};

QJsonObject Ok(QJsonObject result = QJsonObject())
{
	result["ok"] = true;
	return result;
}

QJsonObject Fail(const QString& error)
{
	QJsonObject result;
	result["ok"] = false;
	result["error"] = error;
	return result;
}

QString Str(const char* sz) { return QString::fromUtf8(sz ? sz : ""); }

CFlowGraphManager* Graphs() { return GetIEditor()->GetFlowGraphManager(); }

IFlowGraphModuleManager* Modules() { return gEnv->pFlowSystem ? gEnv->pFlowSystem->GetIModuleManager() : nullptr; }

QString GuidText(const CryGUID& guid) { return Str(guid.ToString().c_str()); }

// The manager only maps running module instances to modules, so the editor graph is matched by the module's root graph.
IFlowGraphModule* ModuleOfRootGraph(IFlowGraph* pRuntimeGraph)
{
	if (!Modules())
		return nullptr;
	IModuleIteratorPtr pIterator = Modules()->CreateModuleIterator();
	const size_t count = pIterator ? pIterator->Count() : 0;
	for (size_t i = 0; i < count; ++i)
	{
		IFlowGraphModule* pModule = pIterator->Next();
		if (pModule && pModule->GetRootGraph() == pRuntimeGraph)
			return pModule;
	}
	return nullptr;
}

//////////////////////////////////////////////////////////////////////////
// Graph identification
//////////////////////////////////////////////////////////////////////////

struct SGraphId
{
	QString type;
	QString name;
};

SGraphId Identify(CHyperFlowGraph* pGraph)
{
	// Owner names are used because the editor leaves some graph names empty after saving them.
	if (IUIAction* pAction = pGraph->GetUIAction())
		return { "ui_action", Str(pAction->GetName()) };
	if (IAIAction* pAction = pGraph->GetAIAction())
		return { "ai_action", Str(pAction->GetName()) };
	if (ICustomAction* pAction = pGraph->GetCustomAction())
		return { "custom_action", Str(pAction->GetCustomActionGraphName()) };
	if (CEntityObject* pEntity = pGraph->GetEntity())
		return { "entity", Str(pEntity->GetName().c_str()) };
	if (IFlowGraph* pRuntimeGraph = pGraph->GetIFlowGraph())
	{
		if (IFlowGraphModule* pModule = ModuleOfRootGraph(pRuntimeGraph))
			return { "module", Str(pModule->GetName()) };
		if (pRuntimeGraph->GetType() == IFlowGraph::eFGT_MaterialFx)
			return { "material_fx", Str(pGraph->GetName()) };
	}
	return { "other", Str(pGraph->GetName()) };
}

QJsonObject Describe(CHyperFlowGraph* pGraph)
{
	const SGraphId id = Identify(pGraph);
	QJsonObject info;
	info["type"] = id.type;
	info["name"] = id.name;
	info["id"] = id.type + ":" + id.name;
	info["group"] = Str(pGraph->GetGroupName().GetString());
	info["file"] = Str(pGraph->GetFilename().GetString());
	info["edges"] = static_cast<int>(SGraphState::EdgeCount(*pGraph));
	info["modified"] = pGraph->IsModified();

	int nodes = 0;
	IHyperGraphEnumerator* pEnum = pGraph->GetNodesEnumerator();
	for (IHyperNode* pNode = pEnum->GetFirst(); pNode; pNode = pEnum->GetNext())
		++nodes;
	pEnum->Release();
	info["nodes"] = nodes;

	if (CEntityObject* pEntity = pGraph->GetEntity())
	{
		info["entity_guid"] = GuidText(pEntity->GetId());
		info["id"] = QString("entity:") + GuidText(pEntity->GetId());
		if (pEntity->IsPartOfPrefab())
		{
			CBaseObject* pPrefab = pEntity->GetPrefab();
			info["prefab"] = pPrefab ? Str(pPrefab->GetName().c_str()) : QString();
		}
	}
	return info;
}

// Selector: "type:name", "entity:{GUID}" or a bare name when only one graph has it.
CHyperFlowGraph* FindGraph(const QString& selector, QString& error)
{
	static const QStringList types = { "ui_action", "ai_action", "custom_action", "entity", "module", "material_fx", "other" };
	QString type;
	QString name = selector;
	const int separator = selector.indexOf(':');
	if (separator > 0 && types.contains(selector.left(separator)))
	{
		type = selector.left(separator);
		name = selector.mid(separator + 1);
	}
	if (type == "entity")
		name.remove('{').remove('}');

	std::vector<CHyperFlowGraph*> matches;
	CFlowGraphManager* pManager = Graphs();
	for (size_t i = 0; i < pManager->GetFlowGraphCount(); ++i)
	{
		CHyperFlowGraph* pGraph = pManager->GetFlowGraph(i);
		if (!pGraph)
			continue;
		const SGraphId id = Identify(pGraph);
		if (!type.isEmpty() && id.type != type)
			continue;
		const bool bGuidMatch = pGraph->GetEntity() && GuidText(pGraph->GetEntity()->GetId()).compare(name, Qt::CaseInsensitive) == 0;
		if (bGuidMatch || id.name.compare(name, Qt::CaseInsensitive) == 0)
			matches.push_back(pGraph);
	}

	if (matches.size() == 1)
		return matches.front();
	if (matches.empty())
	{
		error = QString("graph '%1' not found").arg(selector);
		return nullptr;
	}
	QStringList ids;
	for (CHyperFlowGraph* pGraph : matches)
		ids << Describe(pGraph)["id"].toString();
	error = QString("graph '%1' is ambiguous, use one of: %2").arg(selector, ids.join(", "));
	return nullptr;
}

//////////////////////////////////////////////////////////////////////////
// XML
//////////////////////////////////////////////////////////////////////////

XmlNodeRef ToXml(CHyperFlowGraph* pGraph)
{
	// Saving clears the modified flag; keep it so unsaved edits are still reported.
	const bool bWasModified = pGraph->IsModified();
	XmlNodeRef node = XmlHelpers::CreateXmlNode("Graph");
	pGraph->Serialize(node, false);
	SGraphState::SetModifiedState(*pGraph, bWasModified);
	return node;
}

int ChildCount(const XmlNodeRef& node, const char* szTag)
{
	XmlNodeRef child = node->findChild(szTag);
	return child ? child->getChildCount() : 0;
}

std::set<QString> RegisteredNodeClasses()
{
	std::set<QString> classes = { "_comment", "_commentbox", "_blackbox" };
	IFlowNodeTypeIteratorPtr pIterator = gEnv->pFlowSystem->CreateNodeTypeIterator();
	IFlowNodeTypeIterator::SNodeType type;
	while (pIterator->Next(type))
		classes.insert(Str(type.typeName));
	return classes;
}

// Rejects input that would crash the editor, open a dialog or silently lose data.
QStringList Validate(const XmlNodeRef& graph, CHyperFlowGraph* pTarget)
{
	QStringList problems;
	std::set<QString> classes = RegisteredNodeClasses();

	// Classes already present stay allowed, so a graph with missing nodes can still be edited.
	if (XmlNodeRef currentNodes = ToXml(pTarget)->findChild("Nodes"))
	{
		for (int i = 0; i < currentNodes->getChildCount(); ++i)
			classes.insert(Str(currentNodes->getChild(i)->getAttr("Class")));
	}

	std::set<int> ids;
	std::vector<std::pair<int, XmlNodeRef>> blackBoxes;
	if (XmlNodeRef nodes = graph->findChild("Nodes"))
	{
		for (int i = 0; i < nodes->getChildCount(); ++i)
		{
			XmlNodeRef node = nodes->getChild(i);
			int id = 0;
			const QString nodeClass = Str(node->getAttr("Class"));
			if (!node->getAttr("Id", id) || !ids.insert(id).second)
				problems << QString("node #%1 has a missing or repeated Id").arg(i);
			if (!classes.count(nodeClass))
				problems << QString("node %1: unknown class '%2'").arg(id).arg(nodeClass);
			if (nodeClass == "_commentbox" && !node->findChild("ResizeBorder"))
				problems << QString("comment box %1 needs a <ResizeBorder> element").arg(id);
			if (XmlNodeRef children = node->findChild("BlackBoxChildren"))
				blackBoxes.emplace_back(id, children);
		}
	}

	// The editor loads nodes in file order and a box only picks up children that already exist.
	for (const auto& box : blackBoxes)
	{
		for (int i = 0; i < box.second->getNumAttributes(); ++i)
		{
			const char* szKey = nullptr;
			const char* szValue = nullptr;
			box.second->getAttributeByIndex(i, &szKey, &szValue);
			const int childId = atoi(szValue);
			if (!ids.count(childId) || childId >= box.first)
				problems << QString("black box %1: child %2 must exist and have a smaller Id than the box").arg(box.first).arg(childId);
		}
	}

	if (XmlNodeRef edges = graph->findChild("Edges"))
	{
		for (int i = 0; i < edges->getChildCount(); ++i)
		{
			int from = 0;
			int to = 0;
			edges->getChild(i)->getAttr("nodeOut", from);
			edges->getChild(i)->getAttr("nodeIn", to);
			if (!ids.count(from) || !ids.count(to))
				problems << QString("edge #%1 refers to a node that does not exist (%2 -> %3)").arg(i).arg(from).arg(to);
		}
	}
	return problems;
}

// Ports the editor had to invent while loading, because a link used a name the node does not have.
int MissingPortCount(CHyperFlowGraph* pGraph)
{
	int count = 0;
	IHyperGraphEnumerator* pEnum = pGraph->GetNodesEnumerator();
	for (IHyperNode* pNode = pEnum->GetFirst(); pNode; pNode = pEnum->GetNext())
		count += static_cast<CHyperNode*>(pNode)->GetMissingPortCount();
	pEnum->Release();
	return count;
}

void MarkChanged(CHyperFlowGraph* pGraph)
{
	SGraphState::SetModifiedState(*pGraph, true);
	if (CEntityObject* pEntity = pGraph->GetEntity())
	{
		pEntity->SetLayerModified();
		if (pEntity->IsPartOfPrefab())
		{
			// The open Flow Graph view does these two calls after an edit; without them the prefab keeps the old graph.
			pEntity->UpdateGroup();
			pEntity->UpdatePrefab();
		}
		GetIEditor()->SetModifiedFlag();
	}
}

void Load(CHyperFlowGraph* pGraph, XmlNodeRef xml)
{
	SQuietWarnings quiet;
	// Recorded before Serialize, which clears the graph before it records its own undo state.
	pGraph->RecordUndo();

	CEntityObject* pEntity = pGraph->GetEntity();
	if (pEntity && pEntity->IsPartOfPrefab())
	{
		// Prefab graphs store entity GUIDs relative to the prefab, so they have to be remapped to the instance.
		GetIEditor()->GetPrefabManager()->SetSkipPrefabUpdate(true);
		{
			CObjectArchive archive(GetIEditor()->GetObjectManager(), xml, true);
			pGraph->ExtractObjectsPrefabIdToGlobalIdMappingFromPrefab(archive);
			pGraph->Serialize(xml, true, &archive);
		}
		GetIEditor()->GetPrefabManager()->SetSkipPrefabUpdate(false);
	}
	else
	{
		pGraph->Serialize(xml, true);
	}
}

//////////////////////////////////////////////////////////////////////////
// Graph commands
//////////////////////////////////////////////////////////////////////////

QJsonObject ListGraphs(const QJsonObject& args)
{
	const QString type = args["type"].toString();
	QJsonArray graphs;
	CFlowGraphManager* pManager = Graphs();
	for (size_t i = 0; i < pManager->GetFlowGraphCount(); ++i)
	{
		CHyperFlowGraph* pGraph = pManager->GetFlowGraph(i);
		if (pGraph && (type.isEmpty() || Identify(pGraph).type == type))
			graphs.append(Describe(pGraph));
	}
	QJsonObject result;
	result["graphs"] = graphs;
	return Ok(result);
}

QJsonObject ExportGraph(const QJsonObject& args)
{
	QString error;
	CHyperFlowGraph* pGraph = FindGraph(args["graph"].toString(), error);
	if (!pGraph)
		return Fail(error);
	const QString path = args["path"].toString();
	if (path.isEmpty() || !ToXml(pGraph)->saveToFile(path.toUtf8().constData()))
		return Fail("cannot write the XML file: " + path);
	return Ok(Describe(pGraph));
}

QJsonObject ImportGraph(const QJsonObject& args)
{
	QString error;
	CHyperFlowGraph* pGraph = FindGraph(args["graph"].toString(), error);
	if (!pGraph)
		return Fail(error);

	const QString path = args["path"].toString();
	XmlNodeRef xml = XmlHelpers::LoadXmlFromFile(path.toUtf8().constData());
	if (!xml || !(xml->isTag("Graph") || xml->isTag("FlowGraph")))
		return Fail("not a flow graph XML file: " + path);

	const QStringList problems = Validate(xml, pGraph);
	if (!problems.isEmpty())
		return Fail(problems.join("; "));

	const int wantedNodes = ChildCount(xml, "Nodes");
	const int wantedEdges = ChildCount(xml, "Edges");
	const XmlNodeRef backup = ToXml(pGraph);
	const bool bWasModified = pGraph->IsModified();
	const int oldMissingPorts = MissingPortCount(pGraph);

	QString failure;
	{
		CUndo undo("AI Flow Graph Edit");
		Load(pGraph, xml);

		const XmlNodeRef loaded = ToXml(pGraph);
		const int nodes = ChildCount(loaded, "Nodes");
		const int edges = ChildCount(loaded, "Edges");
		const int missingPorts = MissingPortCount(pGraph) - oldMissingPorts;
		if ((nodes < wantedNodes || edges < wantedEdges || missingPorts > 0) && !args["allow_drop"].toBool())
		{
			failure = QString("the editor kept %1 of %2 nodes and %3 of %4 links, and %5 link(s) use port names the node does not have; the previous graph was restored")
			          .arg(nodes).arg(wantedNodes).arg(edges).arg(wantedEdges).arg(qMax(0, missingPorts));
			Load(pGraph, backup);
			undo.Cancel();
		}
	}

	if (!failure.isEmpty())
	{
		SGraphState::SetModifiedState(*pGraph, bWasModified);
		return Fail(failure);
	}
	MarkChanged(pGraph);
	return Ok(Describe(pGraph));
}

QString UIActionFolder()
{
	ICVar* pFolderVar = gEnv->pConsole->GetCVar("gfx_uiaction_folder");
	return Str(pFolderVar ? pFolderVar->GetString() : "Libs/UI") + "/UIActions";
}

bool SaveModuleGraph(CHyperFlowGraph* pGraph, const QString& moduleName)
{
	IFlowGraphModuleManager* pModules = Modules();
	const string name = moduleName.toUtf8().constData();
	const string filename = pModules->GetModulePath(name.c_str());

	// A module file is the graph plus the module header and ports, which only the module manager writes.
	XmlNodeRef root = gEnv->pSystem->CreateXmlNode("Graph");
	if (!pModules->SaveModule(name.c_str(), root))
		return false;
	pGraph->Serialize(root, false);
	return XmlHelpers::SaveXmlNode(root, filename.c_str());
}

QJsonObject SaveLevel(const QJsonObject&)
{
	if (!GetIEditor()->IsDocumentReady())
		return Fail("no level is loaded");
	// A failed save opens a modal dialog, which would block an unattended editor.
	QDirIterator files(Str(GetIEditor()->GetLevelPath()), { "*.level", "*.lyr" }, QDir::Files, QDirIterator::Subdirectories);
	while (files.hasNext())
	{
		const QString file = files.next();
		if (!QFileInfo(file).isWritable())
			return Fail("the level cannot be saved, this file is read-only: " + file);
	}
	if (GetIEditor()->GetICommandManager()->Execute("general.save_level") != "true")
		return Fail("the editor could not save the level");
	QJsonObject result;
	result["saved_to"] = Str(GetIEditor()->GetLevelPath());
	return Ok(result);
}

// Same reconnection the editor's AI manager does after actions are reloaded: every action needs a connected editor graph.
void SyncAIActionGraphs()
{
	IAIActionManager* pActions = gEnv->pAISystem->GetAIActionManager();
	pActions->ReloadActions();
	int i = 0;
	while (IAIAction* pAction = pActions->GetAIAction(i++))
	{
		if (CHyperFlowGraph* pGraph = Graphs()->FindGraphForAction(pAction))
		{
			pGraph->SetIFlowGraph(pAction->GetFlowGraph());
			continue;
		}
		CHyperFlowGraph* pGraph = Graphs()->CreateGraphForAction(pAction);
		pGraph->AddRef();
		pGraph->SetName("");
		pGraph->Load(("Libs/ActionGraphs/" + Str(pAction->GetName()) + ".xml").toUtf8().constData());
	}
}

QJsonObject SaveGraph(const QJsonObject& args)
{
	QString error;
	CHyperFlowGraph* pGraph = FindGraph(args["graph"].toString(), error);
	if (!pGraph)
		return Fail(error);

	const SGraphId id = Identify(pGraph);
	if (id.type == "entity")
		return SaveLevel(args); // Entity and prefab graphs live in the level files.

	QString filename = Str(pGraph->GetFilename().GetString());
	bool bSaved = false;
	if (id.type == "module")
	{
		bSaved = SaveModuleGraph(pGraph, id.name);
		filename = Str(Modules()->GetModulePath(id.name.toUtf8().constData()));
	}
	else if (pGraph->GetIFlowGraph() && pGraph->GetIFlowGraph()->GetType() == IFlowGraph::eFGT_Module)
	{
		// A plain save would drop the module header and ports from the file.
		return Fail("this module graph has no loaded module and cannot be saved");
	}
	else
	{
		if (filename.isEmpty() && id.type == "ui_action")
			filename = UIActionFolder() + "/" + id.name + ".xml";
		if (filename.isEmpty() && id.type == "ai_action" && !Str(pGraph->GetName()).isEmpty())
			filename = Str(pGraph->GetName()) + ".xml";
		if (filename.isEmpty())
			return Fail("the graph has no file to save to");
		bSaved = pGraph->Save(filename.toUtf8().constData());
		if (bSaved && pGraph->GetAIAction())
		{
			pGraph->GetAIAction()->Invalidate();
			SyncAIActionGraphs();
		}
	}

	if (!bSaved)
		return Fail("save failed: " + filename);
	QJsonObject result = Describe(pGraph);
	result["saved_to"] = filename;
	return Ok(result);
}

bool IsValidFileName(const QString& name)
{
	return !name.isEmpty() && !name.contains(QRegExp("[\\\\/:*?\"<>|]"));
}

QJsonObject SetModulePorts(const QString& moduleName, const QJsonArray& ports)
{
	static const std::map<QString, EFlowDataTypes> types = {
		{ "any", eFDT_Any }, { "int", eFDT_Int }, { "float", eFDT_Float }, { "entityid", eFDT_EntityId },
		{ "vec3", eFDT_Vec3 }, { "string", eFDT_String }, { "bool", eFDT_Bool }
	};
	const string name = moduleName.toUtf8().constData();
	IFlowGraphModule* pModule = Modules() ? Modules()->GetModule(name.c_str()) : nullptr;
	if (!pModule)
		return Fail("module not found: " + moduleName);

	// Everything is checked first, because the old ports are removed and the file is rewritten without undo.
	std::vector<IFlowGraphModule::SModulePortConfig> configs;
	std::set<QString> names;
	for (const QJsonValue& value : ports)
	{
		const QJsonObject port = value.toObject();
		const QString portName = port["name"].toString();
		const bool bInput = port["input"].toBool(true);
		const auto type = types.find(port["type"].toString("any").toLower());
		if (portName.isEmpty() || type == types.end() || !names.insert((bInput ? "in:" : "out:") + portName).second)
			return Fail("every port needs a unique name and a type of any, int, float, entityid, vec3, string or bool");
		IFlowGraphModule::SModulePortConfig config;
		config.name = portName.toUtf8().constData();
		config.type = type->second;
		config.input = bInput;
		configs.push_back(config);
	}

	pModule->RemoveModulePorts();
	for (const IFlowGraphModule::SModulePortConfig& config : configs)
		pModule->AddModulePort(config);

	Modules()->CreateModuleNodes(name.c_str(), pModule->GetId());
	Graphs()->UpdateNodePrototypeWithoutReload(Modules()->GetStartNodeName(name.c_str()));
	Graphs()->UpdateNodePrototypeWithoutReload(Modules()->GetReturnNodeName(name.c_str()));
	Graphs()->UpdateNodePrototypeWithoutReload(Modules()->GetCallerNodeName(name.c_str()));
	// Reloading clears the modified flag of every graph, which would hide unsaved edits from the editor's save prompts.
	std::vector<std::pair<CHyperFlowGraph*, bool>> modified;
	for (size_t i = 0; i < Graphs()->GetFlowGraphCount(); ++i)
		modified.emplace_back(Graphs()->GetFlowGraph(i), Graphs()->GetFlowGraph(i)->IsModified());
	Graphs()->ReloadGraphs();
	for (const auto& entry : modified)
		SGraphState::SetModifiedState(*entry.first, entry.second);

	CHyperFlowGraph* pGraph = Graphs()->FindGraph(pModule->GetRootGraph());
	if (!pGraph || !SaveModuleGraph(pGraph, moduleName))
		return Fail("the ports were set but the module file could not be saved");
	return Ok(Describe(pGraph));
}

bool WriteEmptyGraph(const char* szPath)
{
	XmlNodeRef root = XmlHelpers::CreateXmlNode("Graph");
	root->newChild("Nodes");
	root->newChild("Edges");
	return root->saveToFile(szPath);
}

QJsonObject CreateUIAction(const QString& name)
{
	if (!gEnv->pFlashUI)
		return Fail("FlashUI is not available");

	string folder = PathUtil::Make(PathUtil::GetGameFolder(), string(UIActionFolder().toUtf8().constData()));
	folder = PathUtil::GamePathToCryPakPath(folder);
	CFileUtil::CreateDirectory(folder.c_str());

	const string filename = PathUtil::Make(folder, string(name.toUtf8().constData()) + ".xml");
	if (CFileUtil::FileExists(filename.c_str()) || CFileUtil::FileExists(PathUtil::ReplaceExtension(filename, "lua").c_str()))
		return Fail("a UI Action with this name already exists");
	if (!WriteEmptyGraph(filename.c_str()) || !gEnv->pFlashUI->LoadActionFromFile(filename.c_str(), IUIAction::eUIAT_FlowGraph))
		return Fail("cannot create the UI Action file: " + Str(filename.c_str()));

	// Same steps the editor's UI manager runs for a new action.
	int i = 0;
	while (IUIAction* pAction = gEnv->pFlashUI->GetUIAction(i++))
	{
		if (pAction->GetType() != IUIAction::eUIAT_FlowGraph || Graphs()->FindGraphForUIAction(pAction))
			continue;
		CHyperFlowGraph* pGraph = Graphs()->CreateGraphForUIAction(pAction);
		const QString file = UIActionFolder() + "/" + Str(pAction->GetName()) + ".xml";
		pGraph->SetName(pAction->GetName());
		pGraph->Load(file.toUtf8().constData());
	}

	QString error;
	CHyperFlowGraph* pGraph = FindGraph("ui_action:" + name, error);
	return pGraph ? Ok(Describe(pGraph)) : Fail(error);
}

QJsonObject CreateEntityGraph(const QJsonObject& args)
{
	const QString name = args["name"].toString();
	CBaseObject* pObject = GetIEditor()->GetObjectManager()->FindObject(name.toUtf8().constData());
	if (!pObject || !pObject->IsKindOf(RUNTIME_CLASS(CEntityObject)))
		return Fail("entity not found: " + name);

	CEntityObject* pEntity = static_cast<CEntityObject*>(pObject);
	if (!pEntity->GetFlowGraph())
	{
		// Creates the graph with undo support and opens it, like the object's context menu.
		CUndo undo("Create Flow graph");
		pEntity->OpenFlowGraph(args["group"].toString().toUtf8().constData());
		GetIEditor()->SetModifiedFlag();
	}
	if (!pEntity->GetFlowGraph())
		return Fail("the editor did not create the graph");
	QJsonObject result = Describe(pEntity->GetFlowGraph());
	// An empty entity graph is not written into the level.
	result["note"] = "add at least one node before saving the level";
	return Ok(result);
}

QJsonObject CreateModule(const QJsonObject& args)
{
	const QString name = args["name"].toString();
	IFlowGraphModuleManager* pModules = Modules();
	if (!pModules)
		return Fail("the module manager is not available");
	const string moduleName = name.toUtf8().constData();
	if (pModules->GetModule(moduleName.c_str()))
		return Fail("a module with this name already exists");

	const bool bGlobal = args["global"].toBool(true);
	if (!bGlobal && !GetIEditor()->IsDocumentReady())
		return Fail("no level is loaded");
	const string folder = PathUtil::Make(bGlobal ? PathUtil::GetGameFolder() : string(GetIEditor()->GetLevelPath()),
	                                     string(bGlobal ? pModules->GetGlobalModulesPath() : pModules->GetLevelModulesPath()));
	CFileUtil::CreateDirectory(PathUtil::AddSlash(folder).c_str());
	const string filename = PathUtil::Make(folder, moduleName + ".xml");
	if (CFileUtil::FileExists(filename.c_str()))
		return Fail("the module file already exists: " + Str(filename.c_str()));

	XmlNodeRef root = XmlHelpers::CreateXmlNode("Graph");
	root->setAttr("isModule", true);
	root->setAttr("moduleName", moduleName.c_str());
	root->newChild("Nodes");
	root->newChild("Edges");
	if (!root->saveToFile(filename.c_str()))
		return Fail("cannot write " + Str(filename.c_str()));

	// Loading an existing module again would delete its caller nodes in every graph, so this only runs for new ones.
	IFlowGraphModule* pModule = pModules->LoadModuleFile(moduleName.c_str(), filename.c_str(), bGlobal);
	CHyperFlowGraph* pGraph = pModule ? Graphs()->FindGraph(pModule->GetRootGraph()) : nullptr;
	if (!pGraph)
		return Fail("the module was written but not loaded");

	const string start = pModules->GetStartNodeName(moduleName.c_str());
	const string end = pModules->GetReturnNodeName(moduleName.c_str());
	Graphs()->UpdateNodePrototypeWithoutReload(start.c_str());
	Graphs()->UpdateNodePrototypeWithoutReload(end.c_str());
	Graphs()->UpdateNodePrototypeWithoutReload(pModules->GetCallerNodeName(moduleName.c_str()));
	Gdiplus::PointF startPos(80.0f, 10.0f);
	Gdiplus::PointF endPos(560.0f, 10.0f);
	pGraph->CreateNode(start.c_str(), startPos);
	pGraph->CreateNode(end.c_str(), endPos);
	if (!SaveModuleGraph(pGraph, name))
		return Fail("the module was created but could not be saved");

	if (args.contains("ports"))
		return SetModulePorts(name, args["ports"].toArray());
	return Ok(Describe(pGraph));
}

QJsonObject CreateAIAction(const QString& name)
{
	IAIActionManager* pActions = gEnv->pAISystem ? gEnv->pAISystem->GetAIActionManager() : nullptr;
	if (!pActions)
		return Fail("the AI system is not available");
	const QString file = "Libs/ActionGraphs/" + name + ".xml";
	const string path = PathUtil::GamePathToCryPakPath(PathUtil::Make(PathUtil::GetGameFolder(), string(file.toUtf8().constData())));
	if (CFileUtil::FileExists(path.c_str()))
		return Fail("an AI Action with this name already exists");
	if (!WriteEmptyGraph(path.c_str()))
		return Fail("cannot write " + Str(path.c_str()));
	SyncAIActionGraphs();

	IAIAction* pAction = pActions->GetAIAction(name.toUtf8().constData());
	if (!pAction)
		return Fail("the AI system did not load the new action");
	CHyperFlowGraph* pGraph = Graphs()->FindGraphForAction(pAction);
	return pGraph ? Ok(Describe(pGraph)) : Fail("the editor has no graph for the new action");
}

QJsonObject CreateGraph(const QJsonObject& args)
{
	const QString type = args["type"].toString();
	const QString name = args["name"].toString();
	if (type == "entity")
		return CreateEntityGraph(args);
	if (!IsValidFileName(name))
		return Fail("invalid graph name");
	if (type == "ui_action")
		return CreateUIAction(name);
	if (type == "module")
		return CreateModule(args);
	if (type == "ai_action")
		return CreateAIAction(name);
	return Fail("type must be ui_action, entity, module or ai_action");
}

QJsonObject ModulePorts(const QJsonObject& args)
{
	if (!args["ports"].isArray())
		return Fail("ports must be a list; an empty list removes every port");
	return SetModulePorts(args["name"].toString(), args["ports"].toArray());
}

QJsonObject OpenGraph(const QJsonObject& args)
{
	QString error;
	CHyperFlowGraph* pGraph = FindGraph(args["graph"].toString(), error);
	if (!pGraph)
		return Fail(error);
	Graphs()->OpenView(pGraph);
	return Ok(Describe(pGraph));
}

//////////////////////////////////////////////////////////////////////////
// Node catalog
//////////////////////////////////////////////////////////////////////////

const char* FlowTypeName(int type)
{
	switch (type)
	{
	case eFDT_Void:     return "Void";
	case eFDT_Int:      return "Int";
	case eFDT_Float:    return "Float";
	case eFDT_EntityId: return "EntityId";
	case eFDT_Vec3:     return "Vec3";
	case eFDT_String:   return "String";
	case eFDT_Bool:     return "Bool";
	default:            return "Any";
	}
}

QJsonObject ExportNodeCatalog(const QJsonObject& args)
{
	const QString path = args["path"].toString();
	IFlowSystem* pFlowSystem = gEnv->pFlowSystem;
	if (path.isEmpty() || !pFlowSystem)
		return Fail("a path and a flow system are required");

	// Same approach the editor uses to build its node prototypes: create each type once in a throwaway graph.
	IFlowGraphPtr pScratchGraph = pFlowSystem->CreateFlowGraph();
	IFlowNodeTypeIteratorPtr pTypes = pFlowSystem->CreateNodeTypeIterator();
	IFlowNodeTypeIterator::SNodeType type;

	QJsonArray nodes;
	while (pTypes->Next(type))
	{
		const TFlowNodeId nodeId = pScratchGraph->CreateNode(type.typeName, type.typeName);
		IFlowNodeData* pData = pScratchGraph->GetNodeData(nodeId);
		if (!pData)
			continue;

		SFlowNodeConfig config;
		pData->GetConfiguration(config);
		const uint32 category = config.GetCategory();

		QJsonObject node;
		node["class"] = Str(type.typeName);
		node["description"] = Str(config.sDescription);
		node["category"] = (category & EFLN_OBSOLETE) ? "obsolete" : (category & EFLN_DEBUG) ? "debug" : (category & EFLN_ADVANCED) ? "advanced" : (category & EFLN_APPROVED) ? "approved" : "other";
		node["targets_entity"] = (config.nFlags & EFLN_TARGET_ENTITY) != 0;
		node["hidden"] = (config.nFlags & EFLN_HIDE_UI) != 0;

		QJsonArray inputs;
		for (const SInputPortConfig* pPort = config.pInputPorts; pPort && pPort->name; ++pPort)
		{
			string defaultValue;
			pPort->defaultData.GetValueWithConversion(defaultValue);
			QJsonObject port;
			port["name"] = Str(pPort->name);
			port["label"] = Str(pPort->humanName ? pPort->humanName : pPort->name);
			port["type"] = FlowTypeName(pPort->defaultData.IsLocked() ? pPort->defaultData.GetType() : eFDT_Any);
			port["default"] = Str(defaultValue.c_str());
			port["ui"] = Str(pPort->sUIConfig);
			port["description"] = Str(pPort->description);
			inputs.append(port);
		}
		QJsonArray outputs;
		for (const SOutputPortConfig* pPort = config.pOutputPorts; pPort && pPort->name; ++pPort)
		{
			QJsonObject port;
			port["name"] = Str(pPort->name);
			port["label"] = Str(pPort->humanName ? pPort->humanName : pPort->name);
			port["type"] = FlowTypeName(pPort->type);
			port["description"] = Str(pPort->description);
			outputs.append(port);
		}
		node["inputs"] = inputs;
		node["outputs"] = outputs;
		nodes.append(node);
	}

	QJsonObject catalog;
	catalog["editor_nodes"] = QJsonArray({ "_comment", "_commentbox", "_blackbox" });
	catalog["nodes"] = nodes;

	QFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return Fail("cannot write " + path);
	file.write(QJsonDocument(catalog).toJson(QJsonDocument::Compact));
	QJsonObject result;
	result["count"] = nodes.size();
	return Ok(result);
}

//////////////////////////////////////////////////////////////////////////
// Scene objects
//////////////////////////////////////////////////////////////////////////

QJsonObject DescribeObject(CBaseObject* pObject)
{
	QJsonObject info;
	info["name"] = Str(pObject->GetName().c_str());
	info["guid"] = GuidText(pObject->GetId());
	info["type"] = Str(pObject->GetTypeName().c_str());
	info["layer"] = pObject->GetLayer() ? Str(pObject->GetLayer()->GetName().c_str()) : QString();
	const Vec3 pos = pObject->GetWorldPos();
	info["pos"] = QJsonArray({ pos.x, pos.y, pos.z });

	if (pObject->IsKindOf(RUNTIME_CLASS(CEntityObject)))
	{
		CEntityObject* pEntity = static_cast<CEntityObject*>(pObject);
		const QString entityClass = Str(pEntity->GetEntityClass().c_str());
		info["entity_class"] = entityClass;
		info["flow_node_class"] = "entity:" + entityClass;
		info["has_flowgraph"] = pEntity->GetFlowGraph() != nullptr;
	}
	if (pObject->IsPartOfPrefab())
	{
		info["guid_in_prefab"] = GuidText(pObject->GetIdInPrefab());
		info["prefab"] = pObject->GetPrefab() ? Str(pObject->GetPrefab()->GetName().c_str()) : QString();
	}
	return info;
}

QJsonObject ListObjects(const QJsonObject& args)
{
	const QString filter = args["filter"].toString();
	const int limit = args["limit"].toInt(200);
	CBaseObjectsArray objects;
	GetIEditor()->GetObjectManager()->GetObjects(objects);

	QJsonArray list;
	int matches = 0;
	for (CBaseObject* pObject : objects)
	{
		const QString text = Str(pObject->GetName().c_str()) + " " + Str(pObject->GetTypeName().c_str());
		if (!filter.isEmpty() && !text.contains(filter, Qt::CaseInsensitive))
			continue;
		if (++matches <= limit)
			list.append(DescribeObject(pObject));
	}
	QJsonObject result;
	result["objects"] = list;
	result["matches"] = matches;
	return Ok(result);
}

CBaseObject* FindObject(const QString& nameOrGuid)
{
	IObjectManager* pObjects = GetIEditor()->GetObjectManager();
	if (CBaseObject* pObject = pObjects->FindObject(nameOrGuid.toUtf8().constData()))
		return pObject;
	// Parsing a text that is not a GUID asserts, so the format is checked first.
	static const QRegExp guidFormat("\\{?[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\}?");
	if (!guidFormat.exactMatch(nameOrGuid))
		return nullptr;
	const CryGUID guid = CryGUID::FromString(QString(nameOrGuid).remove('{').remove('}').toUtf8().constData());
	return guid == CryGUID::Null() ? nullptr : pObjects->FindObject(guid);
}

QJsonObject GetObject(const QJsonObject& args)
{
	CBaseObject* pObject = FindObject(args["object"].toString());
	return pObject ? Ok(DescribeObject(pObject)) : Fail("object not found: " + args["object"].toString());
}

QJsonObject AddObject(const QJsonObject& args)
{
	if (!GetIEditor()->IsDocumentReady())
		return Fail("no level is loaded");
	const QByteArray type = args["type"].toString("Entity").toUtf8();
	const QByteArray file = args["class"].toString().toUtf8();
	const QString name = args["name"].toString();
	if (!name.isEmpty() && GetIEditor()->GetObjectManager()->FindObject(name.toUtf8().constData()))
		return Fail("an object with this name already exists");

	CUndo undo("AI Add Object");
	CBaseObject* pObject = GetIEditor()->NewObject(type.constData(), file.isEmpty() ? nullptr : file.constData());
	if (!pObject)
		return Fail("the editor could not create this object type or class");
	if (!name.isEmpty())
		pObject->SetName(name.toUtf8().constData());
	const QJsonArray pos = args["pos"].toArray();
	if (pos.size() == 3)
		pObject->SetPos(Vec3(static_cast<float>(pos[0].toDouble()), static_cast<float>(pos[1].toDouble()), static_cast<float>(pos[2].toDouble())));
	pObject->SetLayerModified();
	GetIEditor()->SetModifiedFlag();
	return Ok(DescribeObject(pObject));
}

QJsonObject Ping(const QJsonObject&)
{
	const bool bLevel = GetIEditor()->IsDocumentReady();
	QJsonObject result;
	result["level"] = bLevel ? Str(GetIEditor()->GetLevelName()) : QString();
	result["level_path"] = bLevel ? Str(GetIEditor()->GetLevelPath()) : QString();
	result["game_folder"] = Str(PathUtil::GetGameFolder().c_str());
	result["graphs"] = static_cast<int>(Graphs()->GetFlowGraphCount());
	return Ok(result);
}
}

QJsonObject RunCommand(const QString& command, const QJsonObject& args)
{
	using TCommand = QJsonObject (*)(const QJsonObject&);
	static const std::map<QString, TCommand> commands = {
		{ "ping",                &Ping },
		{ "list_graphs",         &ListGraphs },
		{ "export_graph",        &ExportGraph },
		{ "import_graph",        &ImportGraph },
		{ "save_graph",          &SaveGraph },
		{ "create_graph",        &CreateGraph },
		{ "set_module_ports",    &ModulePorts },
		{ "open_graph",          &OpenGraph },
		{ "export_node_catalog", &ExportNodeCatalog },
		{ "list_objects",        &ListObjects },
		{ "describe_object",     &GetObject },
		{ "add_object",          &AddObject },
		{ "save_level",          &SaveLevel },
	};

	const auto found = commands.find(command);
	if (found == commands.end())
		return Fail("unknown command: " + command);
	if (GetIEditor()->IsInGameMode())
		return Fail("leave game mode before editing flow graphs");
	return found->second(args);
}
}
