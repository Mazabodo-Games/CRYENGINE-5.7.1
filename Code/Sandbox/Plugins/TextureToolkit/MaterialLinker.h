// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Material Linking: Propose and apply texture slots of a material.
#pragma once

#include "Core/TextureTypes.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <vector>

namespace TextureToolkit
{
struct SLinkOptions
{
	QString searchFolder;                 //!< Extra folder chosen by the user, may be empty.
	bool    acceptNonStandardNames = true; //!< Any recognized alias, not only engine-ready files.
	bool    adjustMaterialParameters = true; //!< Specular colour 1,1,1 with a specular map, Shininess 255 with _ddna.
	bool    enableHeightFeature = false;  //!< Turn on offset bump mapping when a height map is linked.
	float   minConfidence = 0.7f;
};

struct SSlotProposal
{
	int     subMaterial = -1; //!< -1 for the material itself.
	QString materialName;
	QString slot;             //!< "Diffuse", "Bumpmap", "Specular", "Heightmap", ...
	QString currentFile;
	QString proposedFile;     //!< Game path.
	float   confidence = 0.0f;
	bool    selected = false;
};

struct SLinkResult
{
	QString                    material; //!< .mtl path that was analysed.
	std::vector<SSlotProposal> proposals;
	QStringList                warnings;
	QString                    error;
};

//! material: absolute or game relative .mtl path; empty means the material editor's current material. Main thread.
SLinkResult ProposeLinks(const QString& material, const SLinkOptions& options);

//! Applies the selected proposals through the editor material (with Undo) and saves it. Main thread.
bool ApplyLinks(SLinkResult& result, const SLinkOptions& options, QString& error);

//! Same changes without saving the file, to look at them first. Undo reverts them. Main thread.
bool PreviewLinks(SLinkResult& result, const SLinkOptions& options, QString& error);

QJsonObject LinkResultToJson(const SLinkResult& result);
}
// End of Code Modification - Texture Toolkit Material Linking
