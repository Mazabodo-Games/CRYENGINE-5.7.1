// Code Modification - Texture Toolkit Alias Files: Load the editable name lists from Editor/TextureToolkit/NameAliases.
#pragma once

#include "Core/TextureTypes.h"

#include <QString>

namespace TextureToolkit
{
//! Folder holding the XML alias lists.
QString GetAliasFolder();

//! Reads every *.xml of the folder. Returns false with a message when the folder yields no alias.
bool LoadAliasTable(SAliasTable& table, QString& error);
}
// End of Code Modification - Texture Toolkit Alias Files
