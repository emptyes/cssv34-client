#ifndef TIMEDEMO_MATERIAL_H
#define TIMEDEMO_MATERIAL_H

// Optional, main-thread-only engine/materialsystem interface. Times in seconds.
#define TIMEDEMO_MATERIAL_VERSION "TimeDemoMaterial002"

// Scoped to a synchronous glyph upload on the calling thread.
#define TIMEDEMO_TEXTURE_VERSION "TimeDemoTexture001"
struct TimeDemoTextureSample
{
	double lock;
	int calls;
};
struct TimeDemoTextureHook
{
	TimeDemoTextureSample *(*swapTarget)( TimeDemoTextureSample *target );
};

// Render thread only. One queue can contain more than one swap.
struct TimeDemoPresent
{
	int swaps, calls;
	double lock, flush, endScene, prepare, api, cleanup, beginScene;
};

#define TIMEDEMO_PRESENT_VERSION "TimeDemoPresent001"
struct TimeDemoPresentHook
{
	void (*setTarget)( TimeDemoPresent *target );
};

struct TimeDemoQueueJob
{
	int packetTick;
	double dispatch, execute, present;
	TimeDemoPresent stages;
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
