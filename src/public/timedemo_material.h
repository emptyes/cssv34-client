#ifndef TIMEDEMO_MATERIAL_H
#define TIMEDEMO_MATERIAL_H

// Optional, main-thread-only engine/materialsystem interface. Times in seconds.
#define TIMEDEMO_MATERIAL_VERSION "TimeDemoMaterial005"

// Scoped to a synchronous glyph upload on the calling thread.
#define TIMEDEMO_TEXTURE_VERSION "TimeDemoTexture002"
struct TimeDemoTextureSample
{
	double lock, lockStart, lockEnd;
	int calls;
};
struct TimeDemoTextureHook
{
	TimeDemoTextureSample *(*swapTarget)( TimeDemoTextureSample *target );
};

// Creation requests inside a timed render job. This excludes work done
// by other threads and does not measure deferred driver compilation.
struct TimeDemoResources
{
	int vertex, pixel, textures;
	double seconds, peak;
	char name[64];
};

// Render thread only. One queue can contain more than one swap.
struct TimeDemoPresent
{
	int swaps, calls;
	// Keep the longest actual call, not the span between multiple swaps.
	double apiStart, apiEnd;
	// Render thread cycles for this same call, zero when unavailable.
	unsigned long long apiCycles;
	unsigned buffers, interval, swapEffect;
	bool windowed, ex;
	double lock, flush, endScene, prepare, api, cleanup, beginScene;
	TimeDemoResources resources;
};

#define TIMEDEMO_PRESENT_VERSION "TimeDemoPresent004"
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
	double waitStart, waitEnd;

	double PresentOverlap() const { return PresentOverlap( waitStart, waitEnd ); }

	double PresentOverlap( double start, double finish ) const
	{
		const TimeDemoPresent &p = previous.stages;
		const double begin = start > p.apiStart ? start : p.apiStart;
		const double end = finish < p.apiEnd ? finish : p.apiEnd;
		return end > begin ? end - begin : 0;
	}
};

#endif
