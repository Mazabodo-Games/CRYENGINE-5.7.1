// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Image IO: Read sources with raw channel values and write preset-tagged TIFFs.
#pragma once

#include "Core/TextureTypes.h"

#include <QString>

namespace TextureToolkit
{
//! Reads tif, png, jpg, bmp, gif, tga and dds. Channel values are returned as stored: no alpha
//! premultiplication and no color management. 16 bit tif and png keep their precision.
bool LoadSourceImage(const QString& path, SImage& image, QString& error);

//! Writes an 8 or 16 bit TIFF (by image.sourceBits) with the resource compiler preset embedded,
//! reads it back and compares every sample. Callable from a worker thread.
bool SaveTiffVerified(const QString& path, const SImage& image, const char* preset, QString& error);

//! Compiles the TIFF into a temporary folder to prove the resource compiler accepts it.
bool TestResourceCompiler(const QString& tiffPath, const char* preset, QString& error);

//! Renames source onto target on the same volume, replacing it in one step. A read-only target is refused.
bool ReplaceFileAtomic(const QString& source, const QString& target, QString& error);
}
// End of Code Modification - Texture Toolkit Image IO
