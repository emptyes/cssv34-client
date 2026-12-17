// Compare the report with a full sort, including the original rounding rules.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "../engine/timedemo_stats.h"

#define CHECK( expr ) do { if ( !(expr) ) { std::fprintf( stderr, "line %d: %s\n", __LINE__, #expr ); std::abort(); } } while ( 0 )

static void Check( std::vector<float> times )
{
	const int count = (int)times.size();
	std::vector<float> sorted = times;
	std::sort( sorted.rbegin(), sorted.rend() );

	TimeDemoFrameStats_t stats = { 1, 1, 1, 1, 1 };
	CHECK( ComputeTimeDemoFrameStats( times.data(), count, stats ) == ( count >= 2 ) );
	if ( count < 2 )
	{
		CHECK( !stats.m_nFrames && !stats.m_flLow1FPS && !stats.m_flLow01FPS );
		CHECK( !stats.m_flP99MS && !stats.m_flMaxMS );
		return;
	}

	auto LowFPS = [&]( double fraction )
	{
		int n = std::max( 1, (int)( count * fraction ) );
		double total = 0.0;
		for ( int i = 0; i < n; ++i )
			total += sorted[i];
		return total > 0 ? (float)( n / total ) : 0.0f;
	};
	CHECK( stats.m_nFrames == count );
	CHECK( stats.m_flLow1FPS == LowFPS( 0.01 ) );
	CHECK( stats.m_flLow01FPS == LowFPS( 0.001 ) );
	CHECK( stats.m_flP99MS == sorted[(int)( count * 0.01 )] * 1000.0f );
	CHECK( stats.m_flMaxMS == sorted[0] * 1000.0f );
}

int main()
{
	std::mt19937 random( 34 );
	for ( int count : { 0, 1, 2, 99, 100, 101, 999, 1000, 1001, 1999, 2000, 18607, 100000 } )
	{
		std::vector<float> times( count );
		Check( times );
		for ( auto &t : times )
			t = ( 1 + random() % 25000 ) * 0.000001f;
		Check( times );
		std::sort( times.begin(), times.end() );
		Check( times );
		std::reverse( times.begin(), times.end() );
		Check( times );
		std::fill( times.begin(), times.end(), 0.001f );
		if ( count )
			times[count / 2] = 0.012f;
		Check( times );
	}
	std::puts( "Timedemo: low FPS, p99 and max match a full sort" );
}
