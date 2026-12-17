// Flow graph operations offered to external tools. Every command takes and returns JSON.
#pragma once

#include <QJsonObject>
#include <QString>

namespace FlowGraphAIControl
{
//! Runs one command. The result always has "ok"; on failure it also has "error".
QJsonObject RunCommand(const QString& command, const QJsonObject& args);
}
