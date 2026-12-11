// Checks that BuildFuzzModel() passes the validators and writes the seed files.
#include <stdio.h>
#include <string>
#include "mdl_builder.h"

static void Write( const std::string &path, const std::vector<uint8_t> &d )
{
	FILE *f = fopen( path.c_str(), "wb" );
	if ( f ) { fwrite( d.data(), 1, d.size(), f ); fclose( f ); }
}

int main( int argc, char **argv )
{
	FuzzModelFiles_t m = BuildFuzzModel();
	const studiohdr_t *h = (const studiohdr_t *)m.mdl.data();
	CStudioHdrValidator v( h, (int)m.mdl.size() );
	if ( !v.Validate() ) { printf( "mdl: bad %s (%d)\n", v.Error(), v.ErrorIndex() ); return 1; }
	const vertexFileHeader_t *pVvd = (const vertexFileHeader_t *)m.vvd.data();
	const char *err = "";
	if ( !ValidateVertexData( pVvd, (int)m.vvd.size(), 0, true ) ) { printf( "vvd: bad data\n" ); return 1; }
	if ( !ValidateVertexBones( h, pVvd, 0, &err ) ) { printf( "vvd: bad %s\n", err ); return 1; }
	if ( !ValidateHardwareData( h, (const OptimizedModel::FileHeader_t *)m.vtx.data(), (int)m.vtx.size(), &err ) ) { printf( "vtx: bad %s\n", err ); return 1; }
	printf( "model OK: mdl %zu, vvd %zu, vtx %zu bytes\n", m.mdl.size(), m.vvd.size(), m.vtx.size() );
	if ( argc > 1 )
	{
		std::string dir = argv[1];
		Write( dir + "/seed.mdl", m.mdl );
		Write( dir + "/seed.vvd", m.vvd );
		Write( dir + "/seed.vtx", m.vtx );
	}
	return 0;
}
