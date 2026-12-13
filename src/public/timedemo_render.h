#ifndef TIMEDEMO_RENDER_H
#define TIMEDEMO_RENDER_H

#include "tier0/platform.h"

// Optional engine/client interface. Bump the version if the layout changes.
#define TIMEDEMO_RENDER_VERSION "TimeDemoRender001"

enum TimeDemoPass
{
	TD_OTHER, TD_START, TD_WORLD_LIST, TD_WORLD, TD_ENTITY_LIST, TD_OPAQUE,
	TD_TRANSLUCENT, TD_SHADOWS, TD_LIGHTMAPS, TD_EFFECTS, TD_VGUI, TD_SWAP, TD_END,
	TD_COUNT
};

struct TimeDemoTimes
{
	double seconds[TD_COUNT];
};

// Main thread only. Charge each interval to the innermost pass, including
// when rendering additional views. These are elapsed times, not GPU timings.
struct TimeDemoRender
{
	TimeDemoTimes times;
	double last;
	TimeDemoPass current;
	bool active;
	bool hasClient;

	void Begin()
	{
		times = {};
		current = TD_OTHER;
		last = Plat_FloatTime();
		active = true;
	}

	void SwitchTo( TimeDemoPass pass )
	{
		double now = Plat_FloatTime();
		times.seconds[current] += now - last;
		last = now;
		current = pass;
	}

	void End()
	{
		SwitchTo( TD_OTHER );
		active = false;
	}
};

class CTimeDemoPass
{
public:
	CTimeDemoPass( TimeDemoRender *timer, TimeDemoPass pass )
		: m_Timer( timer && timer->active ? timer : nullptr )
	{
		if ( m_Timer )
		{
			m_Previous = timer->current;
			timer->SwitchTo( pass );
		}
	}

	~CTimeDemoPass()
	{
		if ( m_Timer )
			m_Timer->SwitchTo( m_Previous );
	}

private:
	TimeDemoRender *m_Timer;
	TimeDemoPass m_Previous;
};

#ifdef CLIENT_DLL
extern TimeDemoRender *g_pTimeDemoRender;
#else
extern TimeDemoRender g_TimeDemoRender;
#endif

#endif
