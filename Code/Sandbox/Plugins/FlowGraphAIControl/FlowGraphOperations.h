// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Flow graph operations offered to external tools. Every command takes and returns JSON.
#pragma once

#include <QJsonObject>
#include <QString>

namespace FlowGraphAIControl
{
//! Runs one command. The result always has "ok"; on failure it also has "error".
QJsonObject RunCommand(const QString& command, const QJsonObject& args);
}
