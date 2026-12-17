#ifndef TIMEDEMO_STATS_H
#define TIMEDEMO_STATS_H

#include <algorithm>

struct TimeDemoFrameStats_t
{
	int		m_nFrames;
	float	m_flLow1FPS;
	float	m_flLow01FPS;
	float	m_flP99MS;
	float	m_flMaxMS;
};

// Consumes the frame times in seconds after playback stops. Only the slowest
// 1% and the next sample (p99) contribute to the report.
inline bool ComputeTimeDemoFrameStats( float *times, int count, TimeDemoFrameStats_t &stats )
{
	stats = {};
	if ( count < 2 )
		return false;

	const int p99 = count / 100;
	auto slower = []( float a, float b ) { return a > b; };
	std::nth_element( times, times + p99, times + count, slower );
	// Keep the same summation order as the full descending sort.
	std::sort( times, times + p99, slower );

	auto LowFPS = [&]( int n ) -> float
	{
		if ( !n )
			n = 1;
		double total = 0.0;
		for ( int i = 0; i < n; ++i )
			total += times[i];
		return total > 0.0 ? (float)( n / total ) : 0.0f;
	};

	stats.m_nFrames = count;
	stats.m_flLow1FPS = LowFPS( p99 );
	stats.m_flLow01FPS = LowFPS( count / 1000 );
	stats.m_flP99MS = times[p99] * 1000.0f;
	stats.m_flMaxMS = times[0] * 1000.0f;
	return true;
}

#endif
