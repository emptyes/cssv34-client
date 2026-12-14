#ifndef TIMEDEMO_RENDER_H
#define TIMEDEMO_RENDER_H

#include "tier0/platform.h"
#include "timedemo_physics.h"

// Optional engine/client interface. Bump the version if the layout changes.
#define TIMEDEMO_RENDER_VERSION "TimeDemoRender018"

enum TimeDemoPass
{
	TD_OTHER, TD_START, TD_WORLD_LIST, TD_WORLD, TD_ENTITY_LIST, TD_OPAQUE,
	TD_TRANSLUCENT, TD_SHADOWS, TD_LIGHTMAPS, TD_EFFECTS, TD_VGUI_SIMULATE, TD_VGUI_PAINT,
	TD_VGUI_UI, TD_VGUI_CLIENT, TD_VGUI_TOOLS, TD_SWAP, TD_END,
	TD_READ, TD_ENTITIES, TD_MESSAGES, TD_PACKET_END, TD_PANELS, TD_SPECTATOR, TD_GLYPHS,
	TD_PREDICTION, TD_BASELINE, TD_DECODE, TD_POSTDATA, TD_PVS, TD_NET_NOTIFY,
	TD_COUNT
};

// These samples overlap the parent passes. Never add them to frame time.
struct TimeDemoMiss
{
	int index;
	double seconds;

	void Record( int id, double elapsed )
	{
		if ( elapsed > seconds )
		{
			index = id;
			seconds = elapsed;
		}
	}
};

struct TimeDemoPost
{
	TimeDemoMiss slowModel;
	int calls, index, update, observerChanges, observerMode;
	double lock, callbacks, model, animation, longest;
	double lookup, newModel, visibility, lazyLoad;
	int misses;
	char networkClass[64];

	void Merge( const TimeDemoPost &p )
	{
		calls += p.calls;
		lock += p.lock;
		callbacks += p.callbacks;
		model += p.model;
		animation += p.animation;
		lookup += p.lookup;
		newModel += p.newModel;
		visibility += p.visibility;
		lazyLoad += p.lazyLoad;
		misses += p.misses;
		slowModel.Record( p.slowModel.index, p.slowModel.seconds );
		if ( p.observerChanges )
		{
			observerChanges += p.observerChanges;
			observerMode = p.observerMode;
		}
		if ( p.longest > longest )
		{
			longest = p.longest;
			index = p.index;
			update = p.update;
			for ( unsigned i = 0; i < sizeof( networkClass ); ++i )
				networkClass[i] = p.networkClass[i];
		}
	}
};

struct TimeDemoGlyphs
{
	int count, uploads, height, downloads;
	unsigned font, code;
	double raster, upload, lock, longest;
	double lockStart, lockEnd;
	char face[64];
	double longestUpload;
	unsigned uploadCode, uploadFont;
	int batch;
	char uploadFace[64];
};

struct TimeDemoChanged
{
	double predict, shadow, visibility, animation, soundscape, ragdoll;
	double lookup, newModel, models, sounds;
	int modelMisses, soundMisses;
	TimeDemoMiss slowModel, slowSound;
};

struct TimeDemoStart
{
	int calls, created, index, update, activeObjects;
	double callbacks, longest, step, sync, collisions, impacts;
	char networkClass[64];
	TimeDemoChanged peak;
	TimeDemoPhysics internal;
	double lock, interpolate, view, animations, changed, think, simulate, physics, bones, effects, particles, visible;
};

// Nested work already charged to TD_READ, TD_DECODE or TD_PVS.
struct TimeDemoNetwork
{
	int events, sounds, updates, properties;
	double unpack, dispatch, soundQueue, preUpdate, tables, merge;

	int listeners, creates, deletes, enters, leaves;
	int ragdolls, parts;
	double disable, dismantle;
	double spawn, round, props, audio, create, destroy, store;
	struct ListenerPeak
	{
		double seconds;
		char event[64], name[96];
	} listener;
	struct EntityPeak
	{
		double seconds;
		bool creating;
		char name[64];
	} entity;

	void Merge( const TimeDemoNetwork &n )
	{
		events += n.events;
		sounds += n.sounds;
		updates += n.updates;
		properties += n.properties;
		unpack += n.unpack;
		dispatch += n.dispatch;
		soundQueue += n.soundQueue;
		preUpdate += n.preUpdate;
		tables += n.tables;
		merge += n.merge;
		ragdolls += n.ragdolls;
		parts += n.parts;
		disable += n.disable;
		dismantle += n.dismantle;
		listeners += n.listeners;
		creates += n.creates;
		deletes += n.deletes;
		enters += n.enters;
		leaves += n.leaves;
		spawn += n.spawn;
		round += n.round;
		props += n.props;
		audio += n.audio;
		create += n.create;
		destroy += n.destroy;
		store += n.store;
		if ( n.listener.seconds > listener.seconds )
			listener = n.listener;
		if ( n.entity.seconds > entity.seconds )
			entity = n.entity;
	}
};

struct TimeDemoTimes
{
	double seconds[TD_COUNT];
	TimeDemoPost post;
	TimeDemoNetwork network;
	TimeDemoGlyphs glyphs;
	TimeDemoStart start;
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
	bool hasSurface;
	unsigned nameFont, iconFont; // HUD handles at level init, independent of frame samples.
	TimeDemoTimes clientTimes;
	int clientFrame;
	// Shared only while the main thread dispatches a timed OnDataChanged.
	TimeDemoChanged sample;
	TimeDemoChanged *changing;

	// There may be multiple simulation ticks before the screen is drawn.
	void EndClient( int frame )
	{
		End();
		if ( clientFrame != frame )
			clientTimes = {};
		clientFrame = frame;
		clientTimes.post.Merge( times.post );
		clientTimes.network.Merge( times.network );
		// Glyph details are reported for rendering only.
		for ( int i = 0; i < TD_COUNT; ++i )
			clientTimes.seconds[i] += times.seconds[i];
	}

	void Begin()
	{
		changing = nullptr;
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

class CTimeDemoChangedScope
{
public:
	explicit CTimeDemoChangedScope( double TimeDemoChanged::*field )
		: m_Total( nullptr ), m_Begin( 0 )
	{
		if ( g_pTimeDemoRender && g_pTimeDemoRender->changing )
		{
			m_Total = &( g_pTimeDemoRender->changing->*field );
			m_Begin = Plat_FloatTime();
		}
	}
	~CTimeDemoChangedScope()
	{
		if ( m_Total )
			*m_Total += Plat_FloatTime() - m_Begin;
	}
private:
	double *m_Total;
	double m_Begin;
};
#else
extern TimeDemoRender g_TimeDemoRender;
#endif

#endif
