#pragma once

#include "tier0/platform.h"
#include "tier0/basetypes.h"
#include "bitmap/imageformat.h"

//-----------------------------------------------------------------------------
// VTF files also come from untrusted sources (sprays of other players, textures
// of downloaded maps). Reject images whose size the int based image math below
// can't represent: an overflowed size used to allocate a smaller buffer than the
// mip levels then written into it.
//-----------------------------------------------------------------------------
static const int VTF_MAX_DIMENSION = 16384;
static const int VTF_MAX_DEPTH = 2048;
static const int64 VTF_MAX_IMAGE_BYTES = 512 * 1024 * 1024;

static inline bool IsVTFImageSizeValid( int nWidth, int nHeight, int nDepth, int nFaces, int nFrames, ImageFormat fmt )
{
	if ( nWidth <= 0 || nHeight <= 0 || nDepth <= 0 || nFaces <= 0 || nFrames <= 0 )
		return false;

	if ( nWidth > VTF_MAX_DIMENSION || nHeight > VTF_MAX_DIMENSION || nDepth > VTF_MAX_DEPTH )
		return false;

	// upper bound of one face of one frame with all mip levels: compressed formats
	// are rounded up to 4x4 blocks and counted as at least one byte per texel
	const bool bCompressed = ImageLoader::IsCompressed( fmt );
	const int64 nBytesPerTexel = MAX( ImageLoader::SizeInBytes( fmt ), 1 );

	int64 nFaceBytes = 0;
	int w = nWidth, h = nHeight, d = nDepth;
	for ( ;; )
	{
		int64 bw = bCompressed ? ( ( w + 3 ) & ~3 ) : w;
		int64 bh = bCompressed ? ( ( h + 3 ) & ~3 ) : h;
		nFaceBytes += bw * bh * d * nBytesPerTexel;

		if ( w == 1 && h == 1 && d == 1 )
			break;
		w = MAX( w >> 1, 1 );
		h = MAX( h >> 1, 1 );
		d = MAX( d >> 1, 1 );
	}

	return nFaceBytes * nFaces * nFrames <= VTF_MAX_IMAGE_BYTES;
}
