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

int main( int argc, char **argv )
{
	if ( argc < 2 )
	{
		fprintf( stderr, "Usage: check_content file.vtf|file.pcf|binary.dmx ...\n" );
		return 2;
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
