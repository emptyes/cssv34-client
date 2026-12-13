// Compare the optimized Source delta reader with the wire format, one bit at a time.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include "tier1/bitbuf.h"

#define CHECK( expr ) do { if ( !(expr) ) { std::fprintf( stderr, "line %d: %s\n", __LINE__, #expr ); std::abort(); } } while ( 0 )

static unsigned ReferenceDelta( bf_read &in )
{
	unsigned width = 0;
	while ( !in.ReadOneBit() )
	{
		if ( in.IsOverflowed() || ++width > 32 )
		{
			in.SetOverflowFlag();
			return 0;
		}
	}
	unsigned value = 0;
	for ( unsigned i = 0; i < width; ++i )
		value |= unsigned( in.ReadOneBit() ) << i;
	const unsigned base = width == 32 ? ~0u : ( 1u << width ) - 1;
	if ( value > ~0u - base )
		in.SetOverflowFlag();
	return in.IsOverflowed() ? 0 : base + value;
}

static void CheckDelta( const unsigned char *data, int offset, int end )
{
	bf_read actual( data, 32, end );
	CHECK( actual.Seek( offset ) );
	bf_read reference = actual;
	CHECK( actual.ReadUBitVar() == ReferenceDelta( reference ) );
	CHECK( actual.GetNumBitsRead() == reference.GetNumBitsRead() );
	CHECK( actual.IsOverflowed() == reference.IsOverflowed() );
}

int main()
{
	std::mt19937 random( 34 );
	alignas(4) unsigned char data[256] = {};
	for ( int offset = 0; offset < 32; ++offset )
	{
		for ( int i = 0; i < 2048; ++i )
		{
			const unsigned value = i < 32 ? (unsigned)i : ( i == 32 ? ~0u : random() );
			bf_write out( data, sizeof( data ) );
			if ( offset )
				out.WriteUBitLong( 0, offset );
			out.WriteUBitVar( value );
			const int end = out.GetNumBitsWritten();
			bf_read in( data, sizeof( data ), end );
			CHECK( in.Seek( offset ) );
			CHECK( in.ReadUBitVar() == value && !in.IsOverflowed() && in.GetNumBitsRead() == end );
			CheckDelta( data, offset, end + 16 );
			CheckDelta( data, offset, offset + random() % ( end - offset ) );
		}
		std::memset( data, 0, sizeof( data ) );
		CheckDelta( data, offset, offset + 66 );
		// 32 prefix zeros plus a nonzero payload exceeds the unsigned range.
		data[( offset + 32 ) / 8] |= 1u << ( offset & 7 );
		data[( offset + 33 ) / 8] |= 1u << ( ( offset + 1 ) & 7 );
		CheckDelta( data, offset, offset + 65 );
		std::memset( data, 0, sizeof( data ) );
	}

	for ( auto &b : data )
		b = (unsigned char)random();
	for ( int start = 0; start < 32; ++start )
	{
		for ( int count = 0; count <= 1024; ++count )
		{
			unsigned char bytes[136] = {}, expected[136] = {};
			const int pad = count % 5;
			bf_read in( data, sizeof( data ), start + count );
			CHECK( in.Seek( start ) );
			bf_read reference = in;
			in.ReadBits( bytes + pad, count );
			for ( int i = 0; i < count; ++i )
				expected[pad + i/8] |= reference.ReadOneBit() << ( i & 7 );
			CHECK( !in.IsOverflowed() && in.GetNumBitsRead() == start + count );
			CHECK( std::memcmp( bytes, expected, sizeof( bytes ) ) == 0 );
		}
	}
	std::puts( "bitbuf: delta values, offsets, short tails and byte copies OK" );
}
