// Exercise the same predicates as the readers, including in release builds.
#include <stdio.h>
#include "../dmxloader/dmx_validate.h"
#include "../vtf/vtf_validate.h"

#define CHECK(expr) do { if ( !(expr) ) { fprintf( stderr, "line %d: %s\n", __LINE__, #expr ); return 1; } } while (0)

int main()
{
	const ImageFormat rgba = IMAGE_FORMAT_RGBA8888;
	CHECK( IsVTFImageSizeValid( 1, 1, 1, 1, 1, rgba ) );
	CHECK( IsVTFImageSizeValid( 16384, 1, 1, 1, 1, rgba ) );
	CHECK( IsVTFImageSizeValid( 1, 1, 2048, 1, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 16385, 1, 1, 1, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 1, 16385, 1, 1, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 1, 1, 2049, 1, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 0, 1, 1, 1, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 1, 1, 1, 0, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 1, 1, 1, 1, 0, rgba ) );

	// Six complete RGBA mip chains at 4096 square fit just below 512 MiB.
	CHECK( IsVTFImageSizeValid( 4096, 4096, 1, 6, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 4096, 4096, 1, 7, 1, rgba ) );
	CHECK( !IsVTFImageSizeValid( 4096, 4096, 1, 6, 2, rgba ) );
	CHECK( IsVTFImageSizeValid( 4096, 4096, 1, 6, 2, IMAGE_FORMAT_DXT5 ) );

	CHECK( DmxValidate::Index( 0, 1 ) );
	CHECK( DmxValidate::Index( 2, 3 ) );
	CHECK( !DmxValidate::Index( -1, 3 ) );
	CHECK( !DmxValidate::Index( 3, 3 ) );
	CHECK( !DmxValidate::Index( 0, 0 ) );
	CHECK( DmxValidate::Count( 0, 0 ) );
	CHECK( DmxValidate::Count( 3, 3 ) );
	CHECK( !DmxValidate::Count( -1, 3 ) );
	CHECK( !DmxValidate::Count( 4, 3 ) );
	CHECK( DmxValidate::ElementArray( 2, 8 ) );
	CHECK( DmxValidate::ElementArray( 2, 9 ) );
	CHECK( !DmxValidate::ElementArray( 2, 7 ) );
	CHECK( !DmxValidate::ElementArray( -1, 8 ) );
	puts( "VTF and DMX bounds passed" );
	return 0;
}
