// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Image IO: Read sources with raw channel values and write preset-tagged TIFFs.
// The editor's own loaders premultiply unassociated alpha, apply color management and drop to 8 bit, so
// the formats are decoded here sample by sample.
#include "StdAfx.h"
#include "ImageIo.h"
#include "Tasks.h"

#include <CryCore/ToolsHelpers/ResourceCompilerHelper.h>
#include <CryCore/ToolsHelpers/ResourceCompilerHelper.inl>
#include <CryCore/ToolsHelpers/SettingsManagerHelpers.inl>
#include <CryCore/ToolsHelpers/EngineSettingsManager.inl>

#include <Util/Image.h>
#include <Util/ImageUtil.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUuid>

#include <tiffio.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace TextureToolkit
{
namespace
{
// Larger images exceed what the editor process can hold while converting a set.
const int kMaxDimension = 32768;
const uint64_t kMaxPixels = 1ull << 28;

bool Allocate(SImage& image, int width, int height, int channels, int bits, QString& error)
{
	if (width <= 0 || height <= 0 || width > kMaxDimension || height > kMaxDimension
	    || static_cast<uint64_t>(width) * height > kMaxPixels)
	{
		error = QStringLiteral("Unsupported image size %1 x %2.").arg(width).arg(height);
		return false;
	}
	image.width = width;
	image.height = height;
	image.channels = channels;
	image.sourceBits = bits;
	image.data.assign(static_cast<size_t>(width) * height * channels, 0);
	return true;
}

//! Reads one sample of the file's depth into the 16 bit range; 8 bit values are expanded exactly.
inline uint16_t ReadSample(const uint8_t* pData, size_t index, int bits)
{
	if (bits == 8)
		return static_cast<uint16_t>(pData[index] * 257);
	uint16_t value;
	std::memcpy(&value, pData + index * 2, 2);
	return value;
}

//////////////////////////////////////////////////////////////////////////
// TIFF. libtiff is fed through QFile so that non-ANSI paths work.

tsize_t TiffRead(thandle_t handle, tdata_t pData, tsize_t size)
{
	return static_cast<tsize_t>(reinterpret_cast<QFile*>(handle)->read(static_cast<char*>(pData), size));
}

tsize_t TiffWrite(thandle_t handle, tdata_t pData, tsize_t size)
{
	return static_cast<tsize_t>(reinterpret_cast<QFile*>(handle)->write(static_cast<const char*>(pData), size));
}

toff_t TiffSeek(thandle_t handle, toff_t offset, int origin)
{
	QFile* pFile = reinterpret_cast<QFile*>(handle);
	qint64 position = static_cast<qint64>(offset);
	if (origin == SEEK_CUR)
		position += pFile->pos();
	else if (origin == SEEK_END)
		position += pFile->size();
	return pFile->seek(position) ? static_cast<toff_t>(position) : static_cast<toff_t>(-1);
}

int    TiffClose(thandle_t) { return 0; }
toff_t TiffSize(thandle_t handle) { return static_cast<toff_t>(reinterpret_cast<QFile*>(handle)->size()); }
int    TiffMap(thandle_t, tdata_t*, toff_t*) { return 0; }
void   TiffUnmap(thandle_t, tdata_t, toff_t) {}

TIFF* OpenTiff(QFile& file, const char* mode)
{
	return TIFFClientOpen(file.fileName().toUtf8().constData(), mode, reinterpret_cast<thandle_t>(&file),
	                      TiffRead, TiffWrite, TiffSeek, TiffClose, TiffSize, TiffMap, TiffUnmap);
}

struct STiffHandle
{
	TIFF* pTiff = nullptr;
	~STiffHandle()
	{
		if (pTiff)
			TIFFClose(pTiff);
	}
};

//! Returns colour stored multiplied by alpha to its straight value; the albedo composite multiplies it again.
//! Colour brighter than alpha cannot be premultiplied, so such a file is mislabelled and stays as stored.
void Unpremultiply(SImage& image)
{
	const size_t count = static_cast<size_t>(image.width) * image.height;
	for (size_t i = 0; i < count; ++i)
	{
		const uint16_t* pPixel = image.data.data() + i * 4;
		if (std::max({ pPixel[0], pPixel[1], pPixel[2] }) > pPixel[3])
			return;
	}
	for (size_t i = 0; i < count; ++i)
	{
		uint16_t* pPixel = image.data.data() + i * 4;
		const uint32_t alpha = pPixel[3];
		for (int c = 0; alpha != 0 && c < 3; ++c)
			pPixel[c] = static_cast<uint16_t>((pPixel[c] * 65535u + alpha / 2) / alpha);
	}
}

bool DecodeTiff(TIFF* pTiff, SImage& image, QString& error)
{
	uint32 width = 0, height = 0;
	uint16 bits = 1, samples = 1, photometric = 0, planar = PLANARCONFIG_CONTIG;
	uint16 format = SAMPLEFORMAT_UINT, orientation = ORIENTATION_TOPLEFT, compression = COMPRESSION_NONE;
	TIFFGetField(pTiff, TIFFTAG_IMAGEWIDTH, &width);
	TIFFGetField(pTiff, TIFFTAG_IMAGELENGTH, &height);
	TIFFGetFieldDefaulted(pTiff, TIFFTAG_BITSPERSAMPLE, &bits);
	TIFFGetFieldDefaulted(pTiff, TIFFTAG_SAMPLESPERPIXEL, &samples);
	TIFFGetFieldDefaulted(pTiff, TIFFTAG_PLANARCONFIG, &planar);
	TIFFGetFieldDefaulted(pTiff, TIFFTAG_SAMPLEFORMAT, &format);
	TIFFGetFieldDefaulted(pTiff, TIFFTAG_ORIENTATION, &orientation);
	TIFFGetFieldDefaulted(pTiff, TIFFTAG_COMPRESSION, &compression);
	if (!TIFFGetField(pTiff, TIFFTAG_PHOTOMETRIC, &photometric))
		photometric = samples >= 3 ? PHOTOMETRIC_RGB : PHOTOMETRIC_MINISBLACK;

	if ((bits != 8 && bits != 16) || (format != SAMPLEFORMAT_UINT && format != SAMPLEFORMAT_VOID))
	{
		error = QStringLiteral("Only 8 and 16 bit integer TIFF files are supported.");
		return false;
	}
	if (!TIFFIsCODECConfigured(compression))
	{
		error = QStringLiteral("The TIFF uses a compression this build cannot decode.");
		return false;
	}
	if (photometric == PHOTOMETRIC_YCBCR && compression == COMPRESSION_JPEG)
	{
		TIFFSetField(pTiff, TIFFTAG_JPEGCOLORMODE, JPEGCOLORMODE_RGB);
		photometric = PHOTOMETRIC_RGB;
	}
	const bool palette = photometric == PHOTOMETRIC_PALETTE;
	const bool gray = photometric == PHOTOMETRIC_MINISBLACK || photometric == PHOTOMETRIC_MINISWHITE;
	if (!palette && !gray && photometric != PHOTOMETRIC_RGB)
	{
		error = QStringLiteral("Unsupported TIFF color model (only gray, palette and RGB).");
		return false;
	}
	if (orientation > ORIENTATION_BOTLEFT)
	{
		error = QStringLiteral("Rotated TIFF orientations are not supported.");
		return false;
	}
	const int colorSamples = photometric == PHOTOMETRIC_RGB ? 3 : 1;
	if (samples < colorSamples)
	{
		error = QStringLiteral("The TIFF has fewer channels than its color model needs.");
		return false;
	}

	// The first extra sample is the alpha. Gray with alpha is widened to RGBA so alpha is always channel 3.
	const bool hasAlpha = samples > colorSamples;
	const int channels = hasAlpha ? 4 : ((photometric == PHOTOMETRIC_RGB || palette) ? 3 : 1);
	if (!Allocate(image, static_cast<int>(width), static_cast<int>(height), channels, bits, error))
		return false;

	uint16 extraCount = 0;
	uint16* pExtraTypes = nullptr;
	const bool associatedAlpha = hasAlpha && TIFFGetField(pTiff, TIFFTAG_EXTRASAMPLES, &extraCount, &pExtraTypes)
	                             && extraCount > 0 && pExtraTypes[0] == EXTRASAMPLE_ASSOCALPHA;

	uint16* pRed = nullptr;
	uint16* pGreen = nullptr;
	uint16* pBlue = nullptr;
	bool wideColorMap = false;
	if (palette)
	{
		if (bits != 8 || !TIFFGetField(pTiff, TIFFTAG_COLORMAP, &pRed, &pGreen, &pBlue))
		{
			error = QStringLiteral("Unsupported TIFF palette.");
			return false;
		}
		for (int i = 0; i < 256; ++i)
			wideColorMap = wideColorMap || pRed[i] > 255 || pGreen[i] > 255 || pBlue[i] > 255;
	}

	const bool tiled = TIFFIsTiled(pTiff) != 0;
	uint32 blockWidth = width, blockHeight = height;
	if (tiled)
	{
		TIFFGetField(pTiff, TIFFTAG_TILEWIDTH, &blockWidth);
		TIFFGetField(pTiff, TIFFTAG_TILELENGTH, &blockHeight);
	}
	else
	{
		TIFFGetFieldDefaulted(pTiff, TIFFTAG_ROWSPERSTRIP, &blockHeight);
		blockHeight = std::min(blockHeight, height);
	}
	const tsize_t blockSize = tiled ? TIFFTileSize(pTiff) : TIFFStripSize(pTiff);
	const tsize_t rowSize = tiled ? TIFFTileRowSize(pTiff) : TIFFScanlineSize(pTiff);
	const bool separate = planar == PLANARCONFIG_SEPARATE;
	const int stride = separate ? 1 : samples;
	if (blockWidth == 0 || blockHeight == 0 || blockSize <= 0 || rowSize < static_cast<tsize_t>(blockWidth) * stride * (bits / 8))
	{
		error = QStringLiteral("Unsupported TIFF layout.");
		return false;
	}

	std::vector<uint8_t> block(static_cast<size_t>(blockSize));
	const int usedSamples = colorSamples + (hasAlpha ? 1 : 0);
	const int planes = separate ? usedSamples : 1;
	for (int plane = 0; plane < planes; ++plane)
	{
		for (uint32 top = 0; top < height; top += blockHeight)
		{
			for (uint32 left = 0; left < width; left += blockWidth)
			{
				const tsize_t read = tiled
				                     ? TIFFReadEncodedTile(pTiff, TIFFComputeTile(pTiff, left, top, 0, static_cast<uint16>(plane)), block.data(), blockSize)
				                     : TIFFReadEncodedStrip(pTiff, TIFFComputeStrip(pTiff, top, static_cast<uint16>(plane)), block.data(), blockSize);
				const uint32 rows = std::min(blockHeight, height - top);
				if (read < static_cast<tsize_t>(rows) * rowSize)
				{
					error = QStringLiteral("The TIFF data is truncated or corrupt.");
					return false;
				}
				const uint32 columns = std::min(blockWidth, width - left);
				for (uint32 y = 0; y < rows; ++y)
				{
					const uint8_t* pRow = block.data() + y * rowSize;
					uint16_t* pOut = image.data.data() + (static_cast<size_t>(top + y) * width + left) * channels;
					for (uint32 x = 0; x < columns; ++x, pOut += channels)
					{
						const int first = separate ? plane : 0;
						const int last = separate ? plane + 1 : usedSamples;
						for (int sample = first; sample < last; ++sample)
						{
							uint16_t value = ReadSample(pRow, static_cast<size_t>(x) * stride + (separate ? 0 : sample), bits);
							if (hasAlpha && sample == colorSamples)
							{
								pOut[3] = value;
							}
							else if (palette)
							{
								const int index = value / 257;
								const uint16 colors[3] = { pRed[index], pGreen[index], pBlue[index] };
								for (int c = 0; c < 3; ++c)
									pOut[c] = static_cast<uint16_t>(wideColorMap ? (colors[c] >> 8) * 257 : colors[c] * 257);
							}
							else if (gray)
							{
								if (photometric == PHOTOMETRIC_MINISWHITE)
									value = static_cast<uint16_t>(65535 - value);
								for (int c = 0; c < std::min(channels, 3); ++c)
									pOut[c] = value;
							}
							else
							{
								pOut[sample] = value;
							}
						}
					}
				}
			}
		}
	}

	if (associatedAlpha)
		Unpremultiply(image);

	if (orientation == ORIENTATION_TOPRIGHT || orientation == ORIENTATION_BOTRIGHT)
	{
		for (uint32 y = 0; y < height; ++y)
		{
			uint16_t* pRow = image.data.data() + static_cast<size_t>(y) * width * channels;
			for (uint32 x = 0; x < width / 2; ++x)
				std::swap_ranges(pRow + x * channels, pRow + (x + 1) * channels, pRow + (width - 1 - x) * channels);
		}
	}
	if (orientation == ORIENTATION_BOTRIGHT || orientation == ORIENTATION_BOTLEFT)
	{
		const size_t pitch = static_cast<size_t>(width) * channels;
		for (uint32 y = 0; y < height / 2; ++y)
		{
			std::swap_ranges(image.data.begin() + y * pitch, image.data.begin() + (y + 1) * pitch,
			                 image.data.begin() + (height - 1 - y) * pitch);
		}
	}
	return true;
}

bool LoadTiff(const QString& path, SImage& image, QByteArray* pResourceBlocks, QString& error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("Cannot open %1.").arg(path);
		return false;
	}
	STiffHandle tiff;
	tiff.pTiff = OpenTiff(file, "rm");
	if (!tiff.pTiff)
	{
		error = QStringLiteral("%1 is not a readable TIFF.").arg(path);
		return false;
	}
	if (pResourceBlocks)
	{
		uint32 size = 0;
		const char* pData = nullptr;
		if (TIFFGetField(tiff.pTiff, TIFFTAG_PHOTOSHOP, &size, &pData) && pData)
			*pResourceBlocks = QByteArray(pData, static_cast<int>(size));
	}
	return DecodeTiff(tiff.pTiff, image, error);
}

//////////////////////////////////////////////////////////////////////////
// TGA: uncompressed and run length encoded; true color, gray and palette.

bool DecodeTga(const uint8_t* pData, size_t size, SImage& image, QString& error)
{
	const QString unsupported = QStringLiteral("Unsupported TGA variant (8, 24 or 32 bit only).");
	const QString truncated = QStringLiteral("The TGA data is truncated or corrupt.");
	if (size < 18)
	{
		error = truncated;
		return false;
	}
	const int idLength = pData[0];
	const int colorMapType = pData[1];
	const int imageType = pData[2];
	const int mapFirst = pData[3] | (pData[4] << 8);
	const int mapLength = pData[5] | (pData[6] << 8);
	const int mapBits = pData[7];
	const int width = pData[12] | (pData[13] << 8);
	const int height = pData[14] | (pData[15] << 8);
	const int depth = pData[16];
	const int descriptor = pData[17];

	const bool rle = imageType >= 9;
	const int baseType = rle ? imageType - 8 : imageType;
	const bool paletted = baseType == 1;
	const bool gray = baseType == 3;
	if (baseType < 1 || baseType > 3
	    || (paletted && (colorMapType != 1 || depth != 8 || (mapBits != 24 && mapBits != 32)))
	    || (gray && depth != 8) || (baseType == 2 && depth != 24 && depth != 32))
	{
		error = unsupported;
		return false;
	}

	size_t offset = 18 + static_cast<size_t>(idLength);
	const uint8_t* pMap = nullptr;
	if (colorMapType == 1)
	{
		const size_t mapSize = static_cast<size_t>(mapLength) * ((mapBits + 7) / 8);
		if (offset + mapSize > size)
		{
			error = truncated;
			return false;
		}
		pMap = pData + offset;
		offset += mapSize;
	}

	const int channels = gray ? 1 : ((paletted ? mapBits : depth) == 32 ? 4 : 3);
	if (!Allocate(image, width, height, channels, 8, error))
		return false;

	const int pixelBytes = depth / 8;
	const size_t count = static_cast<size_t>(width) * height;
	const bool topDown = (descriptor & 0x20) != 0;
	const bool rightToLeft = (descriptor & 0x10) != 0;

	// Run length packets may cross scanlines, so the image is decoded as one pixel stream.
	size_t remaining = 0;
	bool repeat = false;
	const uint8_t* pRepeat = nullptr;
	for (size_t i = 0; i < count; ++i)
	{
		if (rle && remaining == 0)
		{
			if (offset >= size)
			{
				error = truncated;
				return false;
			}
			const uint8_t header = pData[offset++];
			remaining = (header & 0x7f) + 1;
			repeat = (header & 0x80) != 0;
			pRepeat = nullptr;
		}
		const uint8_t* pPixel = (rle && repeat) ? pRepeat : nullptr;
		if (!pPixel)
		{
			if (offset + pixelBytes > size)
			{
				error = truncated;
				return false;
			}
			pPixel = pData + offset;
			offset += pixelBytes;
			pRepeat = pPixel;
		}
		if (rle)
			--remaining;

		if (paletted)
		{
			const int index = pPixel[0] - mapFirst;
			if (index < 0 || index >= mapLength)
			{
				error = truncated;
				return false;
			}
			pPixel = pMap + static_cast<size_t>(index) * (mapBits / 8);
		}

		const size_t x = rightToLeft ? width - 1 - i % width : i % width;
		const size_t y = topDown ? i / width : height - 1 - i / width;
		uint16_t* pOut = image.data.data() + (y * width + x) * channels;
		if (gray)
		{
			pOut[0] = static_cast<uint16_t>(pPixel[0] * 257);
			continue;
		}
		pOut[0] = static_cast<uint16_t>(pPixel[2] * 257);
		pOut[1] = static_cast<uint16_t>(pPixel[1] * 257);
		pOut[2] = static_cast<uint16_t>(pPixel[0] * 257);
		if (channels == 4)
			pOut[3] = static_cast<uint16_t>(pPixel[3] * 257);
	}
	return true;
}

//////////////////////////////////////////////////////////////////////////
// PNG, JPG, BMP, GIF through the system codecs, without any color transform.

struct SComScope
{
	// A thread already initialized with another model keeps it; only a successful call is balanced.
	const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	~SComScope()
	{
		if (SUCCEEDED(result))
			CoUninitialize();
	}
};

struct SPixelLayout
{
	const GUID* pFormat;
	int         channels;     //!< Channels returned.
	int         fileChannels; //!< Samples per pixel in the decoded buffer.
	int         bits;
	bool        blueFirst;
};

bool DecodeWithSystemCodec(const QString& path, SImage& image, QString& error)
{
	using Microsoft::WRL::ComPtr;
	const SComScope com; // Declared first so every interface is released before COM is.
	const QString failed = QStringLiteral("Cannot decode %1.").arg(path);

	ComPtr<IWICImagingFactory> pFactory;
	ComPtr<IWICBitmapDecoder> pDecoder;
	ComPtr<IWICBitmapFrameDecode> pFrame;
	const std::wstring widePath = QDir::toNativeSeparators(path).toStdWString();
	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory)))
	    || FAILED(pFactory->CreateDecoderFromFilename(widePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &pDecoder))
	    || FAILED(pDecoder->GetFrame(0, &pFrame)))
	{
		error = failed;
		return false;
	}

	UINT width = 0, height = 0;
	WICPixelFormatGUID format;
	if (FAILED(pFrame->GetSize(&width, &height)) || FAILED(pFrame->GetPixelFormat(&format)))
	{
		error = failed;
		return false;
	}

	static const SPixelLayout layouts[] =
	{
		{ &GUID_WICPixelFormat8bppGray,  1, 1, 8,  false },
		{ &GUID_WICPixelFormat16bppGray, 1, 1, 16, false },
		{ &GUID_WICPixelFormat24bppBGR,  3, 3, 8,  true  },
		{ &GUID_WICPixelFormat24bppRGB,  3, 3, 8,  false },
		{ &GUID_WICPixelFormat32bppBGR,  3, 4, 8,  true  },
		{ &GUID_WICPixelFormat32bppBGRA, 4, 4, 8,  true  },
		{ &GUID_WICPixelFormat32bppRGBA, 4, 4, 8,  false },
		{ &GUID_WICPixelFormat48bppRGB,  3, 3, 16, false },
		{ &GUID_WICPixelFormat48bppBGR,  3, 3, 16, true  },
		{ &GUID_WICPixelFormat64bppRGBA, 4, 4, 16, false },
		{ &GUID_WICPixelFormat64bppBGRA, 4, 4, 16, true  },
	};
	const auto findLayout = [](const GUID& guid) -> const SPixelLayout*
	{
		for (const SPixelLayout& layout : layouts)
		{
			if (IsEqualGUID(*layout.pFormat, guid))
				return &layout;
		}
		return nullptr;
	};

	SPixelLayout layout = {};
	ComPtr<IWICBitmapSource> pSource = pFrame;
	if (const SPixelLayout* pNative = findLayout(format))
	{
		layout = *pNative;
	}
	else
	{
		// Only conversions that keep the stored values: palette lookup and bit depth expansion.
		const GUID* pTarget = nullptr;
		bool opaquePalette = false;
		if (IsEqualGUID(format, GUID_WICPixelFormatBlackWhite) || IsEqualGUID(format, GUID_WICPixelFormat2bppGray)
		    || IsEqualGUID(format, GUID_WICPixelFormat4bppGray))
		{
			pTarget = &GUID_WICPixelFormat8bppGray;
		}
		else if (IsEqualGUID(format, GUID_WICPixelFormat1bppIndexed) || IsEqualGUID(format, GUID_WICPixelFormat2bppIndexed)
		         || IsEqualGUID(format, GUID_WICPixelFormat4bppIndexed) || IsEqualGUID(format, GUID_WICPixelFormat8bppIndexed))
		{
			pTarget = &GUID_WICPixelFormat32bppRGBA;
			ComPtr<IWICPalette> pPalette;
			BOOL transparent = FALSE;
			if (SUCCEEDED(pFactory->CreatePalette(&pPalette)) && SUCCEEDED(pFrame->CopyPalette(pPalette.Get())))
				pPalette->HasAlpha(&transparent);
			opaquePalette = !transparent;
		}
		else if (IsEqualGUID(format, GUID_WICPixelFormat16bppBGR555) || IsEqualGUID(format, GUID_WICPixelFormat16bppBGR565))
		{
			pTarget = &GUID_WICPixelFormat24bppBGR;
		}
		else if (IsEqualGUID(format, GUID_WICPixelFormat16bppBGRA5551))
		{
			pTarget = &GUID_WICPixelFormat32bppBGRA;
		}

		ComPtr<IWICFormatConverter> pConverter;
		if (!pTarget || FAILED(pFactory->CreateFormatConverter(&pConverter))
		    || FAILED(pConverter->Initialize(pFrame.Get(), *pTarget, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
		{
			error = QStringLiteral("Unsupported pixel format (for example CMYK or floating point): %1.").arg(path);
			return false;
		}
		pSource = pConverter;
		layout = *findLayout(*pTarget);
		if (opaquePalette)
			layout.channels = 3;
	}

	if (!Allocate(image, static_cast<int>(width), static_cast<int>(height), layout.channels, layout.bits, error))
		return false;

	const uint64_t stride = static_cast<uint64_t>(width) * layout.fileChannels * (layout.bits / 8);
	const uint64_t bytes = stride * height;
	if (bytes > 0xffffffffull)
	{
		error = failed;
		return false;
	}
	std::vector<uint8_t> buffer(static_cast<size_t>(bytes));
	if (FAILED(pSource->CopyPixels(nullptr, static_cast<UINT>(stride), static_cast<UINT>(bytes), buffer.data())))
	{
		error = failed;
		return false;
	}

	const size_t count = static_cast<size_t>(width) * height;
	for (size_t i = 0; i < count; ++i)
	{
		uint16_t* pOut = image.data.data() + i * layout.channels;
		for (int c = 0; c < layout.channels; ++c)
		{
			const int sample = (layout.blueFirst && c < 3) ? 2 - c : c;
			pOut[c] = ReadSample(buffer.data(), i * layout.fileChannels + sample, layout.bits);
		}
	}
	return true;
}

//////////////////////////////////////////////////////////////////////////

bool DecodeDds(const QString& path, SImage& image, QString& error)
{
	bool loaded = false;
	// The engine's DDS reader goes through the renderer and the package system.
	Tasks::RunOnMainThread([&]()
	{
		CImageEx source;
		const QByteArray utf8 = path.toUtf8();
		if (!CImageUtil::LoadFullResolutionDds(utf8.constData(), source) || !source.IsValid())
			return;
		const size_t count = static_cast<size_t>(source.GetWidth()) * source.GetHeight();
		const uint8_t* pPixels = reinterpret_cast<const uint8_t*>(source.GetData());
		bool hasAlpha = source.HasAlphaChannel();
		for (size_t i = 0; !hasAlpha && i < count; ++i)
			hasAlpha = pPixels[i * 4 + 3] != 255;
		const int channels = hasAlpha ? 4 : 3;
		if (!Allocate(image, source.GetWidth(), source.GetHeight(), channels, 8, error))
			return;
		for (size_t i = 0; i < count; ++i)
		{
			for (int c = 0; c < channels; ++c)
				image.data[i * channels + c] = static_cast<uint16_t>(pPixels[i * 4 + c] * 257);
		}
		loaded = true;
	});
	if (!loaded && error.isEmpty())
		error = QStringLiteral("Cannot decode %1.").arg(path);
	return loaded;
}

//////////////////////////////////////////////////////////////////////////
// Writing.

//! The same resource block the engine writes, so the resource compiler picks up the preset.
QByteArray MakePresetBlock(const char* preset)
{
	const QByteArray keyValue = QByteArray("/preset=") + preset;
	QByteArray value;
	value.append('\x1C').append('\x02').append('\x28');
	value.append(static_cast<char>((keyValue.size() >> 8) & 0xFF)).append(static_cast<char>(keyValue.size() & 0xFF));
	value.append(keyValue);

	QByteArray block("8BIM");
	block.append('\x04').append('\x04').append('\0').append('\0');
	for (int shift = 24; shift >= 0; shift -= 8)
		block.append(static_cast<char>((value.size() >> shift) & 0xFF));
	block.append(value);
	return block;
}

bool WriteTiff(const QString& path, const SImage& image, int bits, const QByteArray& presetBlock, QString& error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadWrite | QIODevice::Truncate))
	{
		error = QStringLiteral("Cannot create %1: %2").arg(path, file.errorString());
		return false;
	}
	bool written = false;
	{
		STiffHandle tiff;
		tiff.pTiff = OpenTiff(file, "wm");
		if (tiff.pTiff)
		{
			TIFFSetField(tiff.pTiff, TIFFTAG_IMAGEWIDTH, static_cast<uint32>(image.width));
			TIFFSetField(tiff.pTiff, TIFFTAG_IMAGELENGTH, static_cast<uint32>(image.height));
			TIFFSetField(tiff.pTiff, TIFFTAG_SAMPLESPERPIXEL, image.channels);
			TIFFSetField(tiff.pTiff, TIFFTAG_BITSPERSAMPLE, bits);
			TIFFSetField(tiff.pTiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
			TIFFSetField(tiff.pTiff, TIFFTAG_ROWSPERSTRIP, 1);
			TIFFSetField(tiff.pTiff, TIFFTAG_COMPRESSION, COMPRESSION_NONE);
			// No extra-sample tag on 4 channels, like the engine: declaring unassociated alpha would make
			// the editor's TIFF loader premultiply the color.
			TIFFSetField(tiff.pTiff, TIFFTAG_PHOTOMETRIC, image.channels == 1 ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_RGB);
			TIFFSetField(tiff.pTiff, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT);
			if (!presetBlock.isEmpty())
				TIFFSetField(tiff.pTiff, TIFFTAG_PHOTOSHOP, static_cast<uint32>(presetBlock.size()), presetBlock.constData());

			const size_t rowSamples = static_cast<size_t>(image.width) * image.channels;
			std::vector<uint8_t> row(rowSamples * (bits / 8));
			written = true;
			for (int y = 0; written && y < image.height; ++y)
			{
				const uint16_t* pIn = image.data.data() + y * rowSamples;
				if (bits == 16)
				{
					std::memcpy(row.data(), pIn, row.size());
				}
				else
				{
					for (size_t i = 0; i < rowSamples; ++i)
						row[i] = static_cast<uint8_t>((pIn[i] + 128u) / 257u);
				}
				written = TIFFWriteScanline(tiff.pTiff, row.data(), y, 0) >= 0;
			}
			written = written && TIFFFlush(tiff.pTiff) == 1;
		}
	}
	written = file.flush() && file.error() == QFileDevice::NoError && written;
	if (!written)
		error = QStringLiteral("Writing %1 failed.").arg(path);
	return written;
}

//! The resource compiler command line is widened character by character, so it only takes ASCII.
QString MakeAsciiPath(const QString& path)
{
	const auto isAscii = [](const QString& text)
	{
		return std::all_of(text.begin(), text.end(), [](QChar c) { return c.unicode() < 128; });
	};
	if (isAscii(path))
		return path;
	const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
	wchar_t shortPath[MAX_PATH * 2];
	const DWORD length = GetShortPathNameW(native.c_str(), shortPath, MAX_PATH * 2);
	if (length == 0 || length >= MAX_PATH * 2)
		return QString();
	const QString result = QDir::fromNativeSeparators(QString::fromWCharArray(shortPath, static_cast<int>(length)));
	return isAscii(result) ? result : QString();
}
} // namespace

bool LoadSourceImage(const QString& path, SImage& image, QString& error)
{
	image = SImage();
	error.clear();
	const QString extension = QFileInfo(path).suffix().toLower();
	bool loaded = false;
	if (extension == "tif" || extension == "tiff")
	{
		loaded = LoadTiff(path, image, nullptr, error);
	}
	else if (extension == "tga")
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
		{
			error = QStringLiteral("Cannot open %1.").arg(path);
			return false;
		}
		const QByteArray bytes = file.readAll();
		loaded = DecodeTga(reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size()), image, error);
	}
	else if (extension == "png" || extension == "jpg" || extension == "jpeg" || extension == "bmp" || extension == "gif")
	{
		loaded = DecodeWithSystemCodec(path, image, error);
	}
	else if (extension == "dds")
	{
		loaded = DecodeDds(path, image, error);
	}
	else
	{
		error = QStringLiteral("Unsupported image format: %1.").arg(path);
	}
	if (!loaded)
		image = SImage();
	return loaded;
}

bool ReplaceFileAtomic(const QString& source, const QString& target, QString& error)
{
	const std::wstring from = QDir::toNativeSeparators(source).toStdWString();
	const std::wstring to = QDir::toNativeSeparators(target).toStdWString();
	if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		return true;
	error = QStringLiteral("Cannot write %1 (error %2). It may be read-only or open in another program.").arg(target).arg(GetLastError());
	return false;
}

bool SaveTiffVerified(const QString& path, const SImage& image, const char* preset, QString& error)
{
	error.clear();
	if (!image.IsValid() || (image.channels != 1 && image.channels != 3 && image.channels != 4))
	{
		error = QStringLiteral("Only 1, 3 or 4 channel images can be written.");
		return false;
	}
	const int bits = image.sourceBits == 16 ? 16 : 8;
	const QByteArray presetBlock = preset && preset[0] ? MakePresetBlock(preset) : QByteArray();
	// Not an image extension, so the asset monitor ignores the unfinished file.
	const QString temporary = path + ".ttk-" + QUuid::createUuid().toString().mid(1, 8) + ".tmp";

	bool saved = WriteTiff(temporary, image, bits, presetBlock, error);
	if (saved)
	{
		SImage readback;
		QByteArray readBlock;
		saved = LoadTiff(temporary, readback, &readBlock, error);
		if (saved)
		{
			saved = readback.width == image.width && readback.height == image.height
			        && readback.channels == image.channels && readback.sourceBits == bits
			        && readback.data.size() == image.data.size() && readBlock.startsWith(presetBlock);
			for (size_t i = 0; saved && i < image.data.size(); ++i)
			{
				const uint16_t expected = bits == 16 ? image.data[i] : static_cast<uint16_t>((image.data[i] + 128u) / 257u * 257u);
				saved = readback.data[i] == expected;
			}
			if (!saved)
				error = QStringLiteral("The written TIFF does not read back identically: %1.").arg(path);
		}
	}
	saved = saved && ReplaceFileAtomic(temporary, path, error);
	if (!saved)
		QFile::remove(temporary);
	return saved;
}

bool TestResourceCompiler(const QString& tiffPath, const char* preset, QString& error)
{
	error.clear();
	QTemporaryDir workspace;
	if (!workspace.isValid())
	{
		error = QStringLiteral("Cannot create a temporary folder for the resource compiler test.");
		return false;
	}
	const QString folder = MakeAsciiPath(workspace.path());
	if (folder.isEmpty())
	{
		error = QStringLiteral("The temporary folder has no ASCII path for the resource compiler.");
		return false;
	}

	// The input may be a staged file with another extension, and its name may not be ASCII.
	QString name = QFileInfo(tiffPath).fileName();
	const int extension = name.indexOf(".tif", 0, Qt::CaseInsensitive);
	if (extension > 0)
		name.truncate(extension);
	for (QChar& c : name)
	{
		if (c.unicode() >= 128 || c == '"' || c == '%')
			c = '_';
	}
	const QString input = folder + '/' + name + ".tif";
	if (!QFile::copy(tiffPath, input))
	{
		error = QStringLiteral("Cannot copy %1 for the resource compiler test.").arg(tiffPath);
		return false;
	}

	const QByteArray inputPath = input.toLatin1();
	const QByteArray options = QStringLiteral("/targetroot=\"%1\" /preset=%2 /refresh /nomsgbox").arg(folder, QLatin1String(preset)).toLatin1();
	const auto result = CResourceCompilerHelper::CallResourceCompiler(inputPath.constData(), options.constData(), nullptr, false,
	                                                                  CResourceCompilerHelper::eRcExePath_editor, true, true);
	if (result != CResourceCompilerHelper::eRcCallResult_success || QFileInfo(folder + '/' + name + ".dds").size() <= 0)
	{
		error = QStringLiteral("The resource compiler did not accept %1 with preset %2.").arg(QFileInfo(tiffPath).fileName(), QLatin1String(preset));
		return false;
	}
	return true;
}
}
// End of Code Modification - Texture Toolkit Image IO
