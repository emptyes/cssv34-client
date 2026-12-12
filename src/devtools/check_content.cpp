// Smoke test for trusted game content. Link against the client's Linux release libraries.
#include <cstdio>
#include <cstring>
#include <climits>
#include <vector>
#include <strings.h>
#include "tier1/utlbuffer.h"
#include "vtf/vtf.h"
#include "dmxloader/dmxelement.h"
#include "dmxloader/dmxloader.h"

static bool CheckContent( const char *path )
{
	const char *ext = strrchr( path, '.' );
	if ( !ext )
		return false;
	FILE *file = fopen( path, "rb" );
	if ( !file )
	{
		perror( path );
		return false;
	}
	long size = fseek( file, 0, SEEK_END ) == 0 ? ftell( file ) : -1;
	if ( size <= 0 || size > INT_MAX || fseek( file, 0, SEEK_SET ) != 0 )
	{
		fclose( file );
		return false;
	}
	std::vector<unsigned char> data( size );
	size_t bytes = fread( data.data(), 1, data.size(), file );
	fclose( file );
	if ( bytes != data.size() )
		return false;

	CUtlBuffer buf( data.data(), (int)size, CUtlBuffer::READ_ONLY );
	if ( !strcasecmp( ext, ".vtf" ) )
	{
		IVTFTexture *texture = CreateVTFTexture();
		if ( !texture )
			return false;
		bool ok = texture->Unserialize( buf ) && buf.IsValid() && texture->ImageData() != NULL;
		if ( ok )
			printf( "%s: %dx%d, %d frames, %d mips\n", path, texture->Width(), texture->Height(),
				texture->FrameCount(), texture->MipCount() );
		DestroyVTFTexture( texture );
		return ok;
	}
	if ( !strcasecmp( ext, ".dmx" ) || !strcasecmp( ext, ".pcf" ) )
	{
		DECLARE_DMX_CONTEXT();
		CDmxElement *root = NULL;
		if ( !UnserializeDMX( buf, &root, path ) || !root )
			return false;
		bool ok = buf.IsValid();
		if ( !strcasecmp( ext, ".pcf" ) )
		{
			const CDmxAttribute *defs = root->GetAttribute( "particleSystemDefinitions" );
			ok = ok && ( !strcasecmp( root->GetTypeString(), "DmeParticleSystemDefinition" )
				|| ( defs && defs->GetType() == AT_ELEMENT_ARRAY ) );
		}
		if ( ok )
			printf( "%s: %s, %d attributes\n", path, root->GetTypeString(), root->AttributeCount() );
		CleanupDMX( root );
		return ok;
	}
	return false;
}

// VTF 7.0 stores the smallest mip first. Give each frame/face/mip a unique
// value so that a shift by even one face is visible in the decoded pixels.
static bool CheckLegacyCube( IVTFTexture *texture, int skip )
{
	VTFFileHeaderV7_1_t header = {};
	memcpy( header.fileTypeString, "VTF", 4 );
	header.version[0] = 7;
	header.headerSize = sizeof( header );
	header.width = header.height = 2;
	header.flags = TEXTUREFLAGS_ENVMAP;
	header.numFrames = 2;
	header.startFrame = 0xffff;
	header.imageFormat = IMAGE_FORMAT_RGBA8888;
	header.numMipLevels = 2;
	header.lowResImageFormat = IMAGE_FORMAT_DXT1;
	std::vector<unsigned char> data( sizeof( header ) );
	memcpy( data.data(), &header, sizeof( header ) );
	for ( int mip = 1; mip >= skip; --mip )
		for ( int frame = 0; frame < 2; ++frame )
			for ( int face = 0; face < 6; ++face )
				data.insert( data.end(), mip ? 4 : 16, 1 + mip * 12 + frame * 6 + face );

	CUtlBuffer buf( data.data(), (int)data.size(), CUtlBuffer::READ_ONLY );
	if ( !texture->Unserialize( buf, true ) || texture->FileSize( skip ) != (int)data.size() )
		return false;
	buf.SeekGet( CUtlBuffer::SEEK_HEAD, 0 );
	if ( !texture->Unserialize( buf, false, skip ) || texture->MipCount() != 2 - skip ||
		texture->FaceCount() != 7 || texture->FrameCount() != 2 || buf.GetBytesRemaining() != 0 )
		return false;

	for ( int mip = 0; mip < 2 - skip; ++mip )
	{
		for ( int frame = 0; frame < 2; ++frame )
		{
			for ( int face = 0; face < 7; ++face )
			{
				int offset, size;
				texture->ImageFileInfo( frame, face, mip, &offset, &size );
				const int diskFace = face == 6 ? 5 : face;
				const int expected = 1 + ( mip + skip ) * 12 + frame * 6 + diskFace;
				if ( size != ( mip + skip ? 4 : 16 ) || offset < 0 || offset > (int)data.size() - size )
					return false;
				const unsigned char *pixels = texture->ImageData( frame, face, mip );
				if ( !pixels || pixels[0] != expected || memcmp( pixels, data.data() + offset, size ) )
					return false;
			}
		}
	}
	return true;
}

// A single-level image still reserves a full mip chain per frame in memory.
// The second frame must start after the unused levels of the first frame.
static bool CheckSingleMip( IVTFTexture *texture )
{
	VTFFileHeaderV7_1_t header = {};
	memcpy( header.fileTypeString, "VTF", 4 );
	header.version[0] = 7;
	header.version[1] = 1;
	header.headerSize = sizeof( header );
	header.width = 4;
	header.height = 2;
	header.numFrames = 2;
	header.imageFormat = IMAGE_FORMAT_RGBA8888;
	header.numMipLevels = 1;
	header.lowResImageFormat = IMAGE_FORMAT_DXT1;
	std::vector<unsigned char> data( sizeof( header ) );
	memcpy( data.data(), &header, sizeof( header ) );
	data.insert( data.end(), 32, 0x11 );
	data.insert( data.end(), 32, 0x22 );

	CUtlBuffer buf( data.data(), (int)data.size(), CUtlBuffer::READ_ONLY );
	if ( !texture->Unserialize( buf ) || texture->MipCount() != 3 || texture->FrameCount() != 2 )
		return false;
	for ( int frame = 0; frame < 2; ++frame )
	{
		if ( memcmp( texture->ImageData( frame, 0, 0 ), data.data() + sizeof( header ) + frame * 32, 32 ) )
			return false;
	}
	return buf.GetBytesRemaining() == 0;
}

int main( int argc, char **argv )
{
	if ( argc < 2 )
	{
		fprintf( stderr, "Usage: check_content file.vtf|file.pcf|binary.dmx ...\n" );
		return 2;
	}
	if ( argc == 2 && !strcmp( argv[1], "--test-vtf" ) )
	{
		IVTFTexture *texture = CreateVTFTexture();
		if ( !texture )
			return 1;
		bool ok = CheckLegacyCube( texture, 0 ) && CheckLegacyCube( texture, 1 );
		printf( "VTF 7.0 cubemap: %s\n", ok ? "OK" : "FAILED" );
		bool single = CheckSingleMip( texture );
		printf( "VTF single mip: %s\n", single ? "OK" : "FAILED" );
		DestroyVTFTexture( texture );
		return ok && single ? 0 : 1;
	}
	int failed = 0;
	for ( int i = 1; i < argc; ++i )
	{
		if ( !CheckContent( argv[i] ) )
		{
			fprintf( stderr, "%s: FAILED\n", argv[i] );
			++failed;
		}
	}
	printf( "%d files checked, %d failed\n", argc - 1, failed );
	return failed ? 1 : 0;
}
