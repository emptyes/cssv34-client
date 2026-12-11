//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Real-Time Hierarchical Telemetry Profiling
//
// $NoKeywords: $
//=============================================================================//

#ifndef VPROF_TELEMETRY_H
#define VPROF_TELEMETRY_H

// Profiling build (waf configure --enable-tracy): the engine's profiling zones (tmZone, and the
// VPROF macros in vprof.h) are sent to the Tracy profiler. In normal builds they compile to nothing.
#if defined( TRACY_ENABLE ) && !defined( RC_INVOKED )
// Some headers (Havok's base_types.h for MSVC) "#define inline __forceinline", which breaks the
// standard headers that Tracy includes: hide such a macro while including it.
#pragma push_macro( "inline" )
#undef inline
#include <string.h>
#include "tracy/Tracy.hpp"
#pragma pop_macro( "inline" )

#define TRACY_ZONE_VAR_CAT_( a, b )		a##b
#define TRACY_ZONE_VAR_CAT( a, b )		TRACY_ZONE_VAR_CAT_( a, b )
// A scoped Tracy zone named by a string literal (the zone also records the function, file and line)
#define TRACY_SOURCE_ZONE( name )		ZoneNamedN( TRACY_ZONE_VAR_CAT( __tracy_zone_, __LINE__ ), name, true )

// A scoped Tracy zone whose name is only known at run time (some VPROF names are chosen at run
// time, e.g. from a convar or a virtual GetName()): the source location is static, the name is sent
// with each zone. Only costs anything while the profiler is connected (TRACY_ON_DEMAND).
inline void TracyNameZone( tracy::ScopedZone &zone, const char *pszName )
{
	if ( pszName && zone.IsActive() )
		zone.Name( pszName, strlen( pszName ) );
}
#define TRACY_RUNTIME_ZONE( name ) \
	ZoneNamed( TRACY_ZONE_VAR_CAT( __tracy_zone_, __LINE__ ), true ); \
	TracyNameZone( TRACY_ZONE_VAR_CAT( __tracy_zone_, __LINE__ ), ( name ) )

// The first argument after the flags is a printf format; it's used as the zone name as is.
#define tmZone( level, flags, fmt, ... )	TRACY_SOURCE_ZONE( fmt )
#else
#define tmZone(...)
#endif
#define tmTryLockEx(...)
#define tmSetLockStateEx(...)
#define tmEndTryLockEx(...)
#define tmZoneFiltered(...)
#define tmDynamicString(...) ""
#define tmEnter(...)
#define tmMessage(...)
#define tmBeginTimeSpanAt(...)
#define tmEndTimeSpanAt(...)
#define tmLeave(...)
#define TM_MESSAGE(...)
#define TM_ENTER(...)
#define TM_LEAVE(...)
#define TM_ZONE(...)
#define TM_ZONE_DEFAULT(...)
#define TM_ZONE_DEFAULT_PARAM(...)
#define TelemetryTick(...)
#define tmPlotI32(...)
#define TelemetrySetLockName(...)
#define tmEndTryLock(...)
#define tmTryLock(...)
#define tmSetLockState(...)

typedef unsigned long long TmU64;

#endif // VPROF_TELEMETRY_H
