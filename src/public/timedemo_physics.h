#ifndef TIMEDEMO_PHYSICS_H
#define TIMEDEMO_PHYSICS_H

// Optional client/VPhysics interface. All durations in seconds. PSI is
// nested inside simulation, which can run zero or more fixed steps.
#define TIMEDEMO_PHYSICS_VERSION "TimeDemoPhysics007"
struct TimeDemoPhysics
{
	int calls, objects, pending, steps, cores, hulls;
	double lock, cleanup, sleep, prepare, simulation, friction, finish;
	int queued, listeners;
	int awakened, grewContacts, wakeSearches;
	int wakeCandidates, wakeOld, wakeMatched, wakeRemoved, wakeDeferred;
	int wakeNewPairs, wakeCreated;
	struct Creation
	{
		int count;
		double seconds;
	} mindist, recursive, watcher;
	double wakeTree, wakeFilter, wakeRemove, wakeDelegate;
	double wakeSearch, wakeInit, wakeContacts, wakeEvents;
	bool measureWake;
	double revive, activeValues, callbacks, wheels;
	double setup, solve, integrate, hull, distances, events;
};

struct TimeDemoPhysicsHook
{
	void (*setTarget)( TimeDemoPhysics *target );
};

// IVP is a static library without a tier0 dependency. VPhysics supplies
// the clock only for the duration of a profiled client simulation.
struct TimeDemoPhysicsClock
{
	TimeDemoPhysics *target;
	double (*now)();
};

extern thread_local TimeDemoPhysicsClock g_TimeDemoPhysicsClock;

#endif
