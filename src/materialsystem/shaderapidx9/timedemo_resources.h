#ifndef TIMEDEMO_RESOURCES_H
#define TIMEDEMO_RESOURCES_H

#include "timedemo_material.h"
#include "tier0/platform.h"
#include "tier1/strtools.h"

TimeDemoResources *TimeDemoResourceTarget();

class CTimeDemoResource
{
public:
	CTimeDemoResource( int TimeDemoResources::*counter, const char *name )
		: m_Target( TimeDemoResourceTarget() ), m_Name( name ), m_Start( 0 )
	{
		if ( m_Target )
		{
			++( m_Target->*counter );
			m_Start = Plat_FloatTime();
		}
	}

	~CTimeDemoResource()
	{
		if ( !m_Target )
			return;
		const double elapsed = Plat_FloatTime() - m_Start;
		m_Target->seconds += elapsed;
		if ( elapsed > m_Target->peak )
		{
			m_Target->peak = elapsed;
			Q_strncpy( m_Target->name, m_Name && *m_Name ? m_Name : "(unnamed)", sizeof( m_Target->name ) );
		}
	}

private:
	TimeDemoResources *m_Target;
	const char *m_Name;
	double m_Start;
};

#endif
