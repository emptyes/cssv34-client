#ifndef TIMEDEMO_MATERIAL_H
#define TIMEDEMO_MATERIAL_H

// Optional, main-thread-only engine/materialsystem interface. Times in seconds.
#define TIMEDEMO_MATERIAL_VERSION "TimeDemoMaterial001"

struct TimeDemoQueueJob
{
	int packetTick;
	double dispatch, execute, present;
};

struct TimeDemoMaterial
{
	bool active, measured, hasPrevious;
	int packetTick, mode;
	double prepare, wait, complete, beginQueue, submit, tail;
	// Overlaps host work. Never add these durations to the EndFrame total.
	TimeDemoQueueJob previous;
};

#endif
