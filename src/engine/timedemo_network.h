#ifndef TIMEDEMO_NETWORK_H
#define TIMEDEMO_NETWORK_H

#include "timedemo_render.h"

// Main-thread network handlers only. Do not change the enclosing pass:
// the existing console totals must stay comparable across builds.
class CTimeDemoNetworkScope
{
public:
	CTimeDemoNetworkScope( TimeDemoPass parent, double TimeDemoNetwork::*field )
		: m_Total( g_TimeDemoRender.active && g_TimeDemoRender.current == parent ?
			&( g_TimeDemoRender.times.network.*field ) : nullptr ),
		  m_Start( m_Total ? Plat_FloatTime() : 0 )
	{
	}

	~CTimeDemoNetworkScope()
	{
		if ( m_Total )
			*m_Total += Plat_FloatTime() - m_Start;
	}

private:
	double *m_Total;
	double m_Start;
};

#endif
