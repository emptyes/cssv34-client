//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================//

#include "client_pch.h"
#include "enginestats.h"
#include "iprediction.h"
#include "cl_demo.h"
#include "cl_demoactionmanager.h"
#include "cl_pred.h"

#include "baseautocompletefilelist.h"
#include "demofile/demoformat.h"
#include "gl_matsysiface.h"
#include "materialsystem/imaterialsystemhardwareconfig.h"
#include "tier0/etwprof.h"
#include "tier0/icommandline.h"
#include "vengineserver_impl.h"
#include "console.h"
#include "dt_common_eng.h"
#include "net_chan.h"
#include "gl_model_private.h"
#include "decal.h"
#include "icliententitylist.h"
#include "icliententity.h"
#include "cl_demouipanel.h"
#include "materialsystem/materialsystem_config.h"
#include "tier2/tier2.h"
#include "vgui_baseui_interface.h"
#include "con_nprint.h"
#include "networkstringtableclient.h"

#ifdef DEDICATED
#include "server.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static ConVar demo_recordcommands( "demo_recordcommands", "1", FCVAR_CHEAT, "Record commands typed at console into .dem files." );
static ConVar demo_quitafterplayback( "demo_quitafterplayback", "0", 0, "Quits game after demo playback." );
static ConVar demo_debug( "demo_debug", "0", 0, "Demo debug info." );
static ConVar demo_interpolateview( "demo_interpolateview", "1", 0, "Do view interpolation during dem playback." );
static ConVar demo_pauseatservertick( "demo_pauseatservertick", "0", 0, "Pauses demo playback at server tick" );
static ConVar timedemo_runcount( "timedemo_runcount", "0", 0, "Runs time demo X number of times." );
static ConVar timedemo_profile( "timedemo_profile", "1", 0,
	"Detailed timedemo profiling: 0 off, 1 on, 2 compare with timedemo_runcount 5.", true, 0, true, 2 );

static bool DetailedTimeDemo( int mode, int remaining )
{
	// The repeat command decrements runcount before loading the next pass.
	// Five passes: cold detailed, then detailed / light / light / detailed.
	return mode == 1 || ( mode == 2 && remaining != 3 && remaining != 2 );
}

// singeltons:
static char g_pStatsFile[MAX_OSPATH] = { 0 };
static bool s_bBenchframe = false;

static CDemoRecorder s_ClientDemoRecorder;
CDemoRecorder *g_pClientDemoRecorder = &s_ClientDemoRecorder;
IDemoRecorder *demorecorder = g_pClientDemoRecorder;

static CDemoPlayer s_ClientDemoPlayer;
CDemoPlayer *g_pClientDemoPlayer = &s_ClientDemoPlayer;
IDemoPlayer *demoplayer = g_pClientDemoPlayer;

extern CNetworkStringTableContainer *networkStringTableContainerClient;

// This is the number of units under which we are allowed to interpolate, otherwise pop.
// This fixes problems with in-level transitions.
static ConVar demo_interplimit( "demo_interplimit", "4000", 0, "How much origin velocity before it's considered to have 'teleported' causing interpolation to reset." );
static ConVar demo_avellimit( "demo_avellimit", "2000", 0, "Angular velocity limit before eyes considered snapped for demo playback." );

#define DEMO_HEADER_FILE	"demoheader.tmp"

// Fast forward convars
static ConVar demo_fastforwardstartspeed( "demo_fastforwardstartspeed", "2", 0, "Go this fast when starting to hold FF button." );
static ConVar demo_fastforwardfinalspeed( "demo_fastforwardfinalspeed", "20", 0, "Go this fast when starting to hold FF button." );
static ConVar demo_fastforwardramptime( "demo_fastforwardramptime", "5", 0, "How many seconds it takes to get to full FF speed." );

float scr_demo_override_fov = 0.0f;

//-----------------------------------------------------------------------------
// Purpose: Implements IDemo and handles demo file i/o
// Demos are more or less driven off of network traffic, but there are a few
//  other kinds of data items that are also included in the demo file:  specifically
//  commands that the client .dll itself issued to the engine are recorded, though they
//  probably were not the result of network traffic.
// At the start of a connection to a map/server, all of the signon, etc. network packets
//  are buffered.  This allows us to actually decide to start recording the demo at a later
//  time.  Once we actually issue the recording command, we don't actually start recording 
//  network traffic, but instead we ask the server for an "uncompressed" packet (otherwise
//  we wouldn't be able to deal with the incoming packets during playback because we'd be missing the
//  data to delta from ) and go into a waiting state.  Once an uncompressed packet is received, 
//  we unset the waiting state and start recording network packets from that point forward.
// Demo's record the elapsed time based on the current client clock minus the time the demo was started
// During playback, the elapsed time for playback ( based on the host_time, which is subject to the
//  host_frametime cvar ) is compared with the elapsed time on the message from the demo file.  
// If it's not quite time for the message yet, the demo input stream is rewound
// The demo system sits at the point where the client is checking to see if any network messages
//  have arrived from the server.  If the message isn't ready for processing, the demo system
//  just responds that there are no messages waiting and the client continues on
// Once a true network message with entity data is read from the demo stream, a couple of other
//  actions occur.  First, the timestamp in the demo file and the view origin/angles corresponding
//  to the message are cached off.  Then, we search ahead (into the future) to find out the next true network message
//  we are going to read from the demo file.  We store of it's elapsed time and view origin/angles
// Every frame that the client is rendering, even if there is no data from the demo system,
//  the engine asks the demo system to compute an interpolated origin and view angles.  This
//  is done by taking the current time on the host and figuring out how far that puts us between
//  the last read origin from the demo file and the time when we'll actually read out and use the next origin
// We use Quaternions to avoid gimbel lock on interpolating the view angles
// To make a movie recorded at a fixed frame rate you would simply set the host_framerate to the
//  desired playback fps ( e.g., 0.02 == 50 fps ), then issue the startmovie command, and then
//  play the demo.  The demo system will think that the engine is running at 50 fps and will pull
//  messages accordingly, even though movie recording kills the actually framerate.
// It will also render frames with render origin/angles interpolated in-between the previous and next origins
//  even if the recording framerate was not 50 fps or greater.  The interpolation provides a smooth visual playback 
//  of the demo information to the client without actually adding latency to the view position (because we are
//  looking into the future for the position, not buffering the past data ).
//-----------------------------------------------------------------------------

static bool IsControlCommand( unsigned char cmd )
{
	return ( (cmd == dem_signon) || (cmd == dem_stop) ||
		     (cmd == dem_synctick) || (cmd == dem_datatables ) ||
			 (cmd == dem_stringtables) );
}


// Puts a flashing overlay on the screen during demo recording/playback
static ConVar cl_showdemooverlay( "cl_showdemooverlay", "0", 0, "How often to flash demo recording/playback overlay (0 - disable overlay, -1 - show always)" );

class DemoOverlay
{
public:
	DemoOverlay();
	~DemoOverlay();

public:
	void Tick();
	void DrawOverlay( float fSetting );

protected:
	float m_fLastTickTime;
	float m_fLastTickOverlay;
	enum Overlay { OVR_NONE = 0, OVR_REC = 1 << 1, OVR_PLAY = 1 << 2 };
	bool m_bTick;
	int m_maskDrawnOverlay;
} g_DemoOverlay;

DemoOverlay::DemoOverlay() :
	m_fLastTickTime( 0.f ), m_fLastTickOverlay( 0.f ), m_bTick( false ), m_maskDrawnOverlay( OVR_NONE )
{
}

DemoOverlay::~DemoOverlay()
{
}

void DemoOverlay::Tick()
{
	if ( !m_bTick )
	{
		m_bTick = true;

		float const fRealTime = Sys_FloatTime();
		if ( m_fLastTickTime != fRealTime )
		{
			m_fLastTickTime = fRealTime;

			float const fDelta = m_fLastTickTime - m_fLastTickOverlay;
			float const fSettingDelta = cl_showdemooverlay.GetFloat();

			if ( fSettingDelta <= 0.f ||
				fDelta >= fSettingDelta )
			{
				m_fLastTickOverlay = m_fLastTickTime;
				DrawOverlay( fSettingDelta );
			}
		}

		m_bTick = false;
	}
}

void DemoOverlay::DrawOverlay( float fSetting )
{
	int maskDrawnOverlay = OVR_NONE;

	if ( fSetting < 0.f )
	{
		// Keep drawing
		maskDrawnOverlay =
			( demorecorder->IsRecording() ? OVR_REC : 0 ) |
			( demoplayer->IsPlayingBack() ? OVR_PLAY : 0 );
	}
	else if ( fSetting == 0.f )
	{
		// None
		maskDrawnOverlay = OVR_NONE;
	}
	else
	{
		// Flash
		maskDrawnOverlay = ( !m_maskDrawnOverlay ) ? (
			( demorecorder->IsRecording() ? OVR_REC : 0 ) |
			( demoplayer->IsPlayingBack() ? OVR_PLAY : 0 )
			) : OVR_NONE;
	}

	int const idx = 1;

	if ( OVR_NONE == maskDrawnOverlay &&
		 OVR_NONE != m_maskDrawnOverlay )
	{
		con_nprint_s xprn;
		memset( &xprn, 0, sizeof( xprn ) );
		xprn.index = idx;
		xprn.time_to_live = -1;
		Con_NXPrintf( &xprn, "" );
	}
	
	if ( OVR_PLAY & maskDrawnOverlay )
	{
		con_nprint_s xprn;
		memset( &xprn, 0, sizeof( xprn ) );
		xprn.index = idx;
		xprn.color[0] = 0.f;
		xprn.color[1] = 1.f;
		xprn.color[2] = 0.f;
		xprn.fixed_width_font = true;
		xprn.time_to_live = ( fSetting > 0.f ) ? fSetting : 1.f;
		Con_NXPrintf( &xprn, "  PLAY   " );
	}
	
	if ( OVR_REC & maskDrawnOverlay )
	{
		con_nprint_s xprn;
		memset( &xprn, 0, sizeof( xprn ) );
		xprn.index = idx;
		xprn.color[0] = 1.f;
		xprn.color[1] = 0.f;
		xprn.color[2] = 0.f;
		xprn.fixed_width_font = true;
		xprn.time_to_live = ( fSetting > 0.f ) ? fSetting : 1.f;
		Con_NXPrintf( &xprn, "   REC   " );
	}

	m_maskDrawnOverlay = maskDrawnOverlay;
}
			

//-----------------------------------------------------------------------------
// Purpose: Mark whether we are waiting for the first uncompressed update packet
// Input  : waiting - 
//-----------------------------------------------------------------------------
void CDemoRecorder::SetSignonState(int state)
{
	if ( demoplayer->IsPlayingBack() )
		return;

	if ( state == SIGNONSTATE_NEW )
	{
		if ( m_DemoFile.IsOpen() )
		{
			// we are already recording a demo file
			CloseDemoFile();

			// prepare for recording next demo
			m_nDemoNumber++; 
		}

		StartupDemoHeader();
	}
	else if ( state == SIGNONSTATE_SPAWN )
	{
		// close demo file header when this packet is finished
		m_bCloseDemoFile = true;
	}
	else if ( state == SIGNONSTATE_FULL )
	{
		if ( m_bRecording )
		{
			StartupDemoFile();
		}
	}
}

int CDemoRecorder::GetRecordingTick( void )
{
	if ( cl.m_nMaxClients > 1 )
	{
		return TIME_TO_TICKS( net_time ) - m_nStartTick;
	}
	else
	{
		return cl.GetClientTickCount() - m_nStartTick;
	}
}

void CDemoRecorder::ResyncDemoClock()
{
	if ( cl.m_nMaxClients > 1 )
	{
		m_nStartTick = TIME_TO_TICKS( net_time );
	}
	else
	{
		m_nStartTick = cl.GetClientTickCount();
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
// Input  : info - 
//-----------------------------------------------------------------------------
void CDemoRecorder::GetClientCmdInfo( democmdinfo_t& info )
{
	info.flags		= FDEMO_NORMAL;

	if( m_bResetInterpolation )
	{
		info.flags |= FDEMO_NOINTERP;
		m_bResetInterpolation = false;
	}

	g_pClientSidePrediction->GetViewOrigin( info.viewOrigin );
#ifndef DEDICATED
	info.viewAngles = cl.viewangles;
#endif
	g_pClientSidePrediction->GetLocalViewAngles( info.localViewAngles );

	// Nothing by default
	info.viewOrigin2.Init();
	info.viewAngles2.Init();
	info.localViewAngles2.Init();
}

void CDemoRecorder::WriteBSPDecals()
{
	decallist_t	*decalList = (decallist_t*)malloc( sizeof(decallist_t) * Draw_DecalMax() );
	
	int decalcount = DecalListCreate( decalList );

	char		data[NET_MAX_PAYLOAD];
	bf_write	msg;

	msg.StartWriting( data, NET_MAX_PAYLOAD );
	msg.SetDebugName( "DemoFileWriteBSPDecals" );

	for ( int i = 0; i < decalcount; i++ )
	{
		decallist_t *entry = &decalList[ i ];

		SVC_BSPDecal decal;

		bool found = false;

		IClientEntity *clientEntity = entitylist->GetClientEntity( entry->entityIndex );

		if ( !clientEntity )
			continue;

		
		const model_t * pModel = clientEntity->GetModel();

		decal.m_Pos = entry->position;
		decal.m_nEntityIndex = entry->entityIndex;
		decal.m_nDecalTextureIndex = Draw_DecalIndexFromName( entry->name, &found );
		decal.m_nModelIndex = 0;

		if ( pModel )
		{
			decal.m_nModelIndex = cl.LookupModelIndex( modelloader->GetName( pModel ) );
		}

		decal.WriteToBuffer( msg );
	}

	WriteMessages( msg );
	
	free( decalList );
}

void CDemoRecorder::RecordServerClasses( ServerClass *pClasses )
{
	MEM_ALLOC_CREDIT();

	char *pBigBuffer;
	CUtlBuffer bigBuff;

	int buffSize = 256*1024;
	if ( !IsX360() )
	{
		pBigBuffer = (char*)stackalloc( buffSize );
	}
	else
	{
		// keep temp large allocations off of stack
		bigBuff.EnsureCapacity( buffSize );
		pBigBuffer = (char*)bigBuff.Base();
	}

	bf_write buf( pBigBuffer, buffSize );

	// Send SendTable info.
	DataTable_WriteSendTablesBuffer( pClasses, &buf );

	// Send class descriptions.
	DataTable_WriteClassInfosBuffer( pClasses, &buf );

	// Now write the buffer into the demo file
	m_DemoFile.WriteNetworkDataTables( &buf, GetRecordingTick() );
}

static bool WriteDemoStringTableEntry( CNetworkStringTable *table, int index, int lastEntry, bf_write &buffer )
{
	const char *name = table->GetString( index );
	int length = 0;
	const void *data = table->GetStringUserData( index, &length );
	if ( !name || Q_strlen( name ) >= 1024 || length < 0 ||
		length > CNetworkStringTableItem::MAX_USERDATA_SIZE || ( length > 0 && !data ) )
		return false;

	if ( table->IsUserDataFixedSize() )
	{
		if ( length > 0 && ( table->GetUserDataSize() <= 0 || length < table->GetUserDataSize() ||
			table->GetUserDataSizeBits() < 0 || table->GetUserDataSizeBits() > length * 8 ) )
			return false;
	}
	else if ( length >= CNetworkStringTableItem::MAX_USERDATA_SIZE )
	{
		return false;
	}

	const bool sequential = index == lastEntry + 1;
	buffer.WriteOneBit( sequential ? 1 : 0 );
	if ( !sequential )
		buffer.WriteUBitLong( index, table->GetEntryBits() );
	buffer.WriteOneBit( 1 );
	buffer.WriteOneBit( 0 );
	buffer.WriteString( name );
	buffer.WriteOneBit( length > 0 ? 1 : 0 );
	if ( length > 0 )
	{
		if ( table->IsUserDataFixedSize() )
		{
			buffer.WriteBits( data, table->GetUserDataSizeBits() );
		}
		else
		{
			buffer.WriteUBitLong( length, CNetworkStringTableItem::MAX_USERDATA_BITS );
			buffer.WriteBits( data, length * 8 );
		}
	}
	return !buffer.IsOverflowed();
}

void CDemoRecorder::RecordStringTables()
{
	MEM_ALLOC_CREDIT();

	const int maxUpdateBits = 65535;
	CUtlVector<unsigned char> data;
	CUtlVector<unsigned char> packetData;
	data.SetCount( 2 * ( ( maxUpdateBits + 7 ) / 8 ) );
	packetData.SetCount( ( maxUpdateBits + 7 ) / 8 + 8 );

	for ( int i = 0; i < networkStringTableContainerClient->GetNumTables(); ++i )
	{
		CNetworkStringTable *table = static_cast<CNetworkStringTable *>( networkStringTableContainerClient->GetTable( i ) );
		if ( !table || table->GetTableId() < 0 || table->GetTableId() >= MAX_TABLES )
		{
			Warning( "Failed to record string tables: invalid table index.\n" );
			StopRecording();
			return;
		}

		int entry = 0;
		while ( entry < table->GetNumStrings() )
		{
			SVC_UpdateStringTable msg;
			msg.m_nTableID = table->GetTableId();
			msg.m_nChangedEntries = 0;
			msg.m_DataOut.StartWriting( data.Base(), data.Count() );
			msg.m_DataOut.SetAssertOnOverflow( false );
			int lastEntry = -1;
			while ( entry < table->GetNumStrings() )
			{
				const int startBit = msg.m_DataOut.GetNumBitsWritten();
				if ( !WriteDemoStringTableEntry( table, entry, lastEntry, msg.m_DataOut ) )
				{
					Warning( "Failed to record string table '%s': invalid entry %d.\n", table->GetTableName(), entry );
					StopRecording();
					return;
				}
				if ( msg.m_DataOut.GetNumBitsWritten() > maxUpdateBits )
				{
					msg.m_DataOut.SeekToBit( startBit );
					break;
				}
				lastEntry = entry++;
				++msg.m_nChangedEntries;
			}

			bf_write packet( packetData.Base(), packetData.Count() );
			packet.SetAssertOnOverflow( false );
			if ( msg.m_nChangedEntries == 0 || !msg.WriteToBuffer( packet ) )
			{
				Warning( "Failed to record string table '%s': update exceeds protocol limits.\n", table->GetTableName() );
				StopRecording();
				return;
			}
			WriteMessages( packet );
		}
	}
}

void CDemoRecorder::RecordUserInput( int cmdnumber )
{
	char buffer[256];
	bf_write msg( "CDemo::WriteUserCmd", buffer, sizeof(buffer) );

	g_ClientDLL->EncodeUserCmdToBuffer( msg, cmdnumber );

	m_DemoFile.WriteUserCmd( cmdnumber, buffer, msg.GetNumBytesWritten(), GetRecordingTick() );
}

void CDemoRecorder::ResetDemoInterpolation( void )
{
	m_bResetInterpolation = true;
}


//-----------------------------------------------------------------------------
// Purpose: saves all cvars falgged with FVAR_DEMO to demo file
//-----------------------------------------------------------------------------
void CDemoRecorder::WriteDemoCvars()
{
	const ConCommandBase *var;
	
	for ( var= g_pCVar->GetCommands() ; var ; var=var->GetNext() )
	{
		if ( var->IsCommand() )
			continue;

		const ConVar *pCvar = ( const ConVar * )var;

		if ( !pCvar->IsFlagSet( FCVAR_DEMO ) )
			continue;

		char cvarcmd[MAX_OSPATH];

		Q_snprintf( cvarcmd, sizeof(cvarcmd),"%s \"%s\"",
			pCvar->GetName(), Host_CleanupConVarStringValue( pCvar->GetString() ) );

		m_DemoFile.WriteConsoleCommand( cvarcmd, GetRecordingTick() );
	}
}



//-----------------------------------------------------------------------------
// Purpose: 
// Input  : *cmdname - 
//-----------------------------------------------------------------------------
void CDemoRecorder::RecordCommand( const char *cmdstring )
{
	if ( !IsRecording() )
		return;

	if ( !cmdstring || !cmdstring[0] )
		return;

	if ( !demo_recordcommands.GetInt() )
		return;

	m_DemoFile.WriteConsoleCommand( cmdstring, GetRecordingTick() );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CDemoRecorder::StartupDemoHeader( void )
{
	CloseDemoFile();	// make sure it's closed

	// Note: this is replacing tmpfile()
	if ( !m_DemoFile.Open( DEMO_HEADER_FILE, false ) )
	{
		ConDMsg ("ERROR: couldn't open temporary header file.\n");
		return;
	}

	m_bIsDemoHeader = true;

	Assert( m_MessageData.GetBasePointer() == NULL );

	// setup writing data buffer
	m_MessageData.StartWriting( new unsigned char[NET_MAX_PAYLOAD], NET_MAX_PAYLOAD );
	m_MessageData.SetDebugName( "DemoHeaderWriteBuffer" );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CDemoRecorder::StartupDemoFile( void )
{
	if ( !m_bRecording )
		return;

	// Already recording!!!
	if ( m_DemoFile.IsOpen() )
		return;

	char demoFileName[MAX_OSPATH];

	if ( m_nDemoNumber <= 1 )
	{
		V_sprintf_safe( demoFileName, "%s.dem", m_szDemoBaseName );
	}
	else
	{
		V_sprintf_safe( demoFileName, "%s_%i.dem", m_szDemoBaseName, m_nDemoNumber );
	}

	// strip any trailing whitespace
	Q_StripPrecedingAndTrailingWhitespace( demoFileName );

	// make sure the .dem extension is still present
	char ext[10];
	Q_ExtractFileExtension( demoFileName, ext, sizeof( ext ) );
	if ( Q_strcasecmp( ext, "dem" ) )
	{
		ConMsg( "StartupDemoFile: invalid filename.\n" );
		return;
	}

	if ( !m_DemoFile.Open( demoFileName, false ) )
		return;

	// open demo header file containing sigondata
	FileHandle_t hDemoHeader = g_pFileSystem->Open( DEMO_HEADER_FILE, "rb"	);
	if ( hDemoHeader == FILESYSTEM_INVALID_HANDLE )
	{
		ConMsg ("StartupDemoFile: couldn't open demo file header.\n");
		return;
	}

	Assert( m_MessageData.GetBasePointer() == NULL );

	// setup writing data buffer
	m_MessageData.StartWriting( new unsigned char[NET_MAX_PAYLOAD], NET_MAX_PAYLOAD );
	m_MessageData.SetDebugName( "DemoFileWriteBuffer" );

	// fill demo header info
	demoheader_t *dh = &m_DemoFile.m_DemoHeader;
	Q_memset(dh, 0, sizeof(demoheader_t));

	dh->demoprotocol = DEMO_PROTOCOL;
	dh->networkprotocol = PROTOCOL_VERSION;
	Q_strncpy(dh->demofilestamp, DEMO_HEADER_ID, sizeof(dh->demofilestamp) );

	Q_FileBase( modelloader->GetName( host_state.worldmodel ), dh->mapname, sizeof( dh->mapname ) );

	char szGameDir[MAX_OSPATH];
	Q_strncpy(szGameDir, com_gamedir, sizeof( szGameDir ) );
	Q_FileBase ( szGameDir, dh->gamedirectory, sizeof( dh->gamedirectory ) );

	Q_strncpy( dh->servername, cl.m_szRetryAddress, sizeof( dh->servername ) );
	Q_strncpy( dh->clientname, cl_name.GetString(), sizeof( dh->clientname ) );

	
	// get size	signon data size
	dh->signonlength = g_pFileSystem->Size(hDemoHeader);
	
	// write demo file header info
	m_DemoFile.WriteDemoHeader();
	
	// copy signon data from header file to demo file
	m_DemoFile.WriteFileBytes( hDemoHeader, dh->signonlength );

	// close but keep header file, we might need it for a second record
	g_pFileSystem->Close( hDemoHeader );
	
	m_nFrameCount = 0;
	m_bIsDemoHeader = false;
		
	ResyncDemoClock(); // reset demo clock
		
	// tell client to sync demo clock too 
	m_DemoFile.WriteCmdHeader( dem_synctick, 0 );
	
	RecordStringTables();
	if ( !m_bRecording )
		return;

	// Demo playback should read this as an incoming message.
	WriteDemoCvars(); // save all cvars marked with FCVAR_DEMO

	WriteBSPDecals();

	g_ClientDLL->HudReset();

	//  tell server that we started recording a demo
	cl.SendStringCmd( "demorestart" );

	ConMsg ("Recording to %s...\n", demoFileName);

	g_ClientDLL->OnDemoRecordStart( m_szDemoBaseName );
}

CDemoRecorder::~CDemoRecorder()
{
	CloseDemoFile();	
}

CDemoFile *CDemoRecorder::GetDemoFile()
{
	return &m_DemoFile;
}

void CDemoRecorder::ResumeRecording()
{

}

void CDemoRecorder::PauseRecording()
{

}


void CDemoRecorder::CloseDemoFile()
{
	if ( m_DemoFile.IsOpen())
	{
		if ( !m_bIsDemoHeader )
		{
			// Demo playback should read this as an incoming message.
			m_DemoFile.WriteCmdHeader( dem_stop, GetRecordingTick() );

			// update demo header infos
			m_DemoFile.m_DemoHeader.playback_ticks	= GetRecordingTick();
			m_DemoFile.m_DemoHeader.playback_time	= host_state.interval_per_tick * GetRecordingTick();
			m_DemoFile.m_DemoHeader.playback_frames = m_nFrameCount;

			// go back to header and write demoHeader with correct time and #frame again
			m_DemoFile.WriteDemoHeader();

			ConMsg ("Completed demo, recording time %.1f, game frames %i.\n", 
				m_DemoFile.m_DemoHeader.playback_time, m_DemoFile.m_DemoHeader.playback_frames );
		}

		if ( demo_debug.GetInt() )
		{
			ConMsg ("Closed demo file, %i bytes.\n", m_DemoFile.GetSize() );
		}

		m_DemoFile.Close();

		if( g_ClientDLL ) g_ClientDLL->OnDemoRecordStop();
	}

	m_bCloseDemoFile = false;
	m_bIsDemoHeader = false;

	// clear writing data buffer
	if ( m_MessageData.GetBasePointer() )
	{
		delete [] m_MessageData.GetBasePointer();
		m_MessageData.StartWriting( NULL, 0 );
	}
}

void CDemoRecorder::RecordMessages(bf_read &data, int bits)
{
	if ( m_MessageData.GetBasePointer() && (bits>0) )
	{
		m_MessageData.WriteBitsFromBuffer( &data, bits );

		Assert( !m_MessageData.IsOverflowed() );
	}
}

void CDemoRecorder::RecordPacket()
{
	WriteMessages( m_MessageData );

	m_MessageData.Reset(); // clear message buffer
	
	if ( m_bCloseDemoFile )
	{
		CloseDemoFile();
	}
}

void CDemoRecorder::WriteMessages( bf_write &message )
{
	int len = message.GetNumBytesWritten();

	if (len <= 0)
		return;

	// fill last bits in last byte with NOP if necessary
	int nRemainingBits = message.GetNumBitsWritten() % 8;
	if ( nRemainingBits > 0 &&  nRemainingBits <= (8-NETMSG_TYPE_BITS) )
	{
		message.WriteUBitLong( net_NOP, NETMSG_TYPE_BITS );
	}

	Assert( len < NET_MAX_MESSAGE );

	// if signondata read as fast as possible, no rewind
	// and wait for packet time
	unsigned char cmd = m_bIsDemoHeader ? dem_signon : dem_packet;

	if ( cmd == dem_packet )
	{
		m_nFrameCount++;
	}

	// write command & time
	m_DemoFile.WriteCmdHeader( cmd, GetRecordingTick() ); 
	
	democmdinfo_t info;
	// Snag current info
	GetClientCmdInfo( info );
		
	// Store it
	m_DemoFile.WriteCmdInfo( info );
		
	// write network channel sequencing infos
	int nOutSequenceNr, nInSequenceNr, nOutSequenceNrAck;
	cl.m_NetChannel->GetSequenceData( nOutSequenceNr, nInSequenceNr, nOutSequenceNrAck );
	m_DemoFile.WriteSequenceInfo( nInSequenceNr, nOutSequenceNrAck );
	
	// Output the messge buffer.
	m_DemoFile.WriteRawData( (char*) message.GetBasePointer(), len );

	if ( demo_debug.GetInt() >= 1 )
	{
		Msg( "Writing demo message %i bytes at file pos %i\n", len, m_DemoFile.GetCurPos( false ) );
	}
}

//-----------------------------------------------------------------------------
// Purpose: stop recording a demo
//-----------------------------------------------------------------------------
void CDemoRecorder::StopRecording( void )
{
	if ( !IsRecording() )
	{
		return;
	}

	if ( m_MessageData.GetBasePointer() )
	{
		delete[] m_MessageData.GetBasePointer();
		m_MessageData.StartWriting( NULL, 0);
	}

	CloseDemoFile();
	
	m_bRecording = false;
	m_nDemoNumber = 0;

	g_DemoOverlay.Tick();
}

//-----------------------------------------------------------------------------
// Purpose: 
// Input  : *name - 
//			track - 
//-----------------------------------------------------------------------------
void CDemoRecorder::StartRecording( const char *name, bool bContinuously )
{
	Q_strncpy( m_szDemoBaseName, name, sizeof(m_szDemoBaseName));
	
	m_bRecording		 = true;
	m_nDemoNumber		 = 1;
	m_bResetInterpolation = false;


	g_DemoOverlay.Tick();

	// request a full game update from server 
	cl.ForceFullUpdate();
}

//-----------------------------------------------------------------------------
// Purpose: 
// Output : Returns true on success, false on failure.
//-----------------------------------------------------------------------------
bool CDemoRecorder::IsRecording( void )
{
	g_DemoOverlay.Tick();

	return m_bRecording;
}

//-----------------------------------------------------------------------------
// Purpose: Called when a demo file runs out, or the user starts a game
// Output : void CDemo::StopPlayback
//-----------------------------------------------------------------------------
void CDemoPlayer::StopPlayback( void )
{
	if ( !IsPlayingBack() )
		return;

	demoaction->StopPlaying();

	m_DemoFile.Close();
	m_bPlayingBack = false;
	m_bLoading = false;
	m_bPlaybackPaused = false;
	m_flAutoResumeTime = 0.0f;
	m_nEndTick = 0;

	if ( m_bTimeDemo )
	{
		g_EngineStats.EndRun();

		if ( !s_bBenchframe )
		{
			WriteTimeDemoResults();
		}
		else
		{
			mat_norendering.SetValue( 0 );
		}

		m_bTimeDemo = false;
	}
	else
	{
		int framecount = host_framecount - m_nTimeDemoStartFrame;
		float demotime = Sys_FloatTime() - m_flTimeDemoStartTime;

		if ( demotime > 0.0f )
		{
			DevMsg( "Demo playback finished ( %.1f seconds, %i render frames, %.2f fps).\n", demotime, framecount, framecount/demotime);
		}

	}
	
	m_flPlaybackRateModifier = 1.0f;

	delete[] m_DemoPacket.data;
	m_DemoPacket.data = NULL;

	scr_demo_override_fov = 0.0f;

	if ( timedemo_runcount.GetInt() > 1 )
	{
		timedemo_runcount.SetValue( timedemo_runcount.GetInt() - 1 );

		Cbuf_AddText( va( "timedemo %s", m_DemoFile.m_szFileName ) );
	}
	else if ( demo_quitafterplayback.GetBool() )
	{
		Cbuf_AddText( "quit\n" );
	}

	g_ClientDLL->OnDemoPlaybackStop();
}

CDemoFile *CDemoPlayer::GetDemoFile( void )
{
	return &m_DemoFile;
}

#define SKIP_TO_TICK_FLAG uint32( uint32( 0x88 ) << 24 )

bool CDemoPlayer::IsSkipping( void )
{
	return m_bPlayingBack && ( m_nSkipToTick != -1 );
}

bool CDemoPlayer::IsLoading( void )
{
	return m_bLoading;
}

int CDemoPlayer::GetTotalTicks(void)
{
	return m_DemoFile.m_DemoHeader.playback_ticks;	
}

void CDemoPlayer::SkipToTick( int tick, bool bRelative, bool bPause )
{
	if ( bRelative )
	{
		tick = GetPlaybackTick() + tick;
	}

	if ( tick < 0 )
		return;

	if ( tick < GetPlaybackTick() )
	{
		// we have to reload the whole demo file
		// we need to create a temp copy of the filename
		char fileName[MAX_OSPATH];
		Q_strncpy( fileName, m_DemoFile.m_szFileName, sizeof(fileName) );

		// reload current demo file
		ETWMarkPrintf( "DemoPlayer: Reloading demo file '%s'", fileName );
		StartPlayback( fileName, m_bTimeDemo );

		// Make sure the proper skipping occurs after reload
		if ( tick > 0 )
			tick |= SKIP_TO_TICK_FLAG;
	}

	m_nSkipToTick = tick;
	ETWMark1I( "DemoPlayer: SkipToTick", tick );

	if ( bPause )
		PausePlayback( -1 );
}

void CDemoPlayer::SetEndTick( int tick )
{
	if ( tick < 0 )
		return;

	m_nEndTick = tick;
}

//-----------------------------------------------------------------------------
// Purpose: Read in next demo message and send to local client over network channel, if it's time.
// Output : bool 
//-----------------------------------------------------------------------------
bool CDemoPlayer::ParseAheadForInterval( int curtick, int intervalticks )
{
	int			tick = 0;
	int			dummy;
	byte		cmd = dem_stop;

	democmdinfo_t	nextinfo;

	long		starting_position = m_DemoFile.GetCurPos( true );

	// remove all entrys older than 32 ticks
	while ( m_DestCmdInfo.Count() > 0 )
	{
		DemoCommandQueue& entry = m_DestCmdInfo[ 0 ];

		if ( entry.tick >= (curtick - 32)  )
			break;

		if ( entry.filepos >= starting_position )
			break;

		 m_DestCmdInfo.Remove( 0 );
	}

	if ( m_bTimeDemo ) 
		return false;

	while ( true )
	{
		// skip forward to the next dem_packet or dem_signon
		bool swallowmessages = true;
		do
		{
			m_DemoFile.ReadCmdHeader( cmd, tick );

			// COMMAND HANDLERS
			switch ( cmd )
			{
			case dem_synctick:
			case dem_stop:
				{
					m_DemoFile.SeekTo( starting_position, true );
					return false;
				}
				break;
			case dem_consolecmd:
				{
					m_DemoFile.ReadConsoleCommand();
				}
				break;
			case dem_datatables:
				{
					m_DemoFile.ReadNetworkDataTables( NULL );
				}
				break;
			case dem_usercmd:
				{
					m_DemoFile.ReadUserCmd( NULL, dummy );
				}
				break;
			case dem_stringtables:
				{
					m_DemoFile.ReadStringTables( NULL );
				}
				break;
			default:
				{
					swallowmessages = false;
				}
				break;
			}
		}
		while ( swallowmessages );

		int curpos = m_DemoFile.GetCurPos( true );

		// we read now a dem_packet
		m_DemoFile.ReadCmdInfo( nextinfo );
		m_DemoFile.ReadSequenceInfo( dummy, dummy ); 
		m_DemoFile.ReadRawData( NULL, 0 );

		DemoCommandQueue entry;
		entry.info = nextinfo;
		entry.tick = tick;
		entry.filepos = curpos;

		int i = 0;
		int c =  m_DestCmdInfo.Count();
		for ( ; i < c; ++i )
		{
			if (  m_DestCmdInfo[ i ].filepos == entry.filepos )
				break; // cmdinfo is already in list
		}

		if ( i >= c )
		{
			// add cmdinfo to list
			if ( c > 0 )
			{
				if (  m_DestCmdInfo[ c - 1 ].tick > tick )
				{
					 m_DestCmdInfo.RemoveAll();
				}
			}

			m_DestCmdInfo.AddToTail( entry );
		}

		if ( ( tick - curtick ) > intervalticks )
			break;
	}

	m_DemoFile.SeekTo( starting_position, true );

	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Read in next demo message and send to local client over network channel, if it's time.
// Output : netpacket_t* -- NULL if there is no packet available at this time.
//-----------------------------------------------------------------------------
netpacket_t *CDemoPlayer::ReadPacket( void )
{
	int			tick = 0;
	byte		cmd = dem_signon;
	long		curpos = 0;

	if ( ! m_DemoFile.IsOpen() )
	{
		m_bPlayingBack = false;
		Host_EndGame( true, "Tried to read a demo message with no demo file\n" );
		return NULL;
	}

	// If game is still shutting down, then don't read any demo messages from file quite yet
	if ( HostState_IsGameShuttingDown() )
	{
		return NULL;
	}

	Assert( IsPlayingBack() );

	if ( IsSkipping() )
	{
		// Every nMaxConsecutiveSkipPackets frames return NULL so that we don't build up an
		// endless supply of unprocessed packets. This avoids causing overflows and excessive
		// "highwater marks" in various Dota subsystems.
		++m_nSkipPacketsPlayed;
		if ( m_nSkipPacketsPlayed >= nMaxConsecutiveSkipPackets )
		{
			m_nSkipPacketsPlayed = 0;
			return NULL;
		}
	}
	else
	{
		m_nSkipPacketsPlayed = 0;
	}

	// External editor has paused playback
	if ( CheckPausedPlayback() )
		return NULL;

	bool bStopReading = false;
	
	while ( !bStopReading )
	{
		curpos = m_DemoFile.GetCurPos( true );

		m_DemoFile.ReadCmdHeader( cmd, tick );

		// always read control commands 
		if ( !IsControlCommand( cmd ) )
		{
			int playbacktick = GetPlaybackTick();

#if defined( RAD_TELEMETRY_ENABLED )
			g_Telemetry.playbacktick = playbacktick;
#endif

			// If the end tick is set, check to see if we should bail
			if ( m_nEndTick > 0 && playbacktick >= m_nEndTick )
			{
				m_nEndTick = 0;
				return NULL;
			}

			if ( !m_bTimeDemo )
			{
				// Time demo ignores clocks and tries to synchronize frames to what was recorded
				//  I.e., while frame is the same, read messages, otherwise, skip out.
				// If we're still signing on, then just parse messages until fully connected no matter what
				if ( cl.IsActive() &&
					(tick > playbacktick) && !IsSkipping() )
				{
					// is not time yet
					bStopReading = true;
				}
			}
			else
			{
				if ( m_nTimeDemoCurrentFrame == host_framecount )
				{
					// If we are playing back a timedemo, and we've already passed on a 
					//  frame update for this host_frame tag, then we'll just skip this mess
					bStopReading = true;
				}
			}

			if ( bStopReading )
			{
				demoaction->Update( false, playbacktick, TICKS_TO_TIME( playbacktick )  );
				m_DemoFile.SeekTo( curpos, true ); // go back to start of current demo command
				return NULL;   // Not time yet, dont return packet data.
			}
		}

		// COMMAND HANDLERS
		switch ( cmd )
		{
		case dem_synctick:
			{
				if ( demo_debug.GetBool() )
				{
					Msg( "%d dem_synctick\n", tick );
				}

				ResyncDemoClock();

				// Once demo clock got resync-ed we can go ahead and
				// perform skipping logic normally
				if ( ( m_nSkipToTick != -1 ) &&
					 ( ( m_nSkipToTick & SKIP_TO_TICK_FLAG ) == SKIP_TO_TICK_FLAG ) )
				{
					m_nSkipToTick &= ~SKIP_TO_TICK_FLAG;
				}
			}
			break;
		case dem_stop:
			{
				if ( demo_debug.GetBool() )
				{
					Msg( "%d dem_stop\n", tick );
				}

				OnStopCommand();

				return NULL;
			}
			break;
		case dem_consolecmd:
			{
				const char * command = m_DemoFile.ReadConsoleCommand();

				if ( demo_debug.GetBool() )
				{
					Msg( "%d dem_consolecmd [%s]\n", tick, command );
				}

				Cbuf_AddText( command );
				Cbuf_Execute();
			}
			break;
		case dem_datatables:
			{
				if ( demo_debug.GetBool() )
				{
					Msg( "%d dem_datatables\n", tick );
				}

				void *data = malloc( 256*1024 ); // X360TBD: How much memory is really needed here?
				bf_read buf( "dem_datatables", data, 256*1024 );
				m_DemoFile.ReadNetworkDataTables( &buf );
				buf.Seek( 0 );								// re-read data

				// support for older engine demos
				if ( !DataTable_LoadDataTablesFromBuffer( &buf, m_DemoFile.m_DemoHeader.demoprotocol ) )
				{
					Host_Error( "Error parsing network data tables during demo playback." );
				}
				free( data );
			}
			break;
		case dem_stringtables:
			{
				void *data = NULL;
				int dataLen = 512 * 1024;
				while ( dataLen <= DEMO_FILE_MAX_STRINGTABLE_SIZE )
				{
					data = realloc( data, dataLen );
					bf_read buf( "dem_stringtables", data, dataLen );
					// did we successfully read
					if ( m_DemoFile.ReadStringTables( &buf ) > 0 )
					{
						buf.Seek( 0 );
						if ( !networkStringTableContainerClient->ReadStringTables( buf ) )
						{
							Host_Error( "Error parsing string tables during demo playback." );
						}
						break;
					}

					// Didn't fit.  Try doubling the size of the buffer
					dataLen *= 2;
				}

				if ( dataLen > DEMO_FILE_MAX_STRINGTABLE_SIZE )
				{
					Warning( "ReadPacket failed to read string tables. Trying to read string tables that's bigger than max string table size\n" );
				}

				free( data );
			}
			break;
		case dem_usercmd:
			{

				if ( demo_debug.GetBool() )
				{
					Msg( "%d dem_usercmd\n", tick );
				}

				char buffer[256];
				int  length = sizeof(buffer);
				int outgoing_sequence = m_DemoFile.ReadUserCmd( buffer, length );

				// put it into a bitbuffer 
				bf_read msg( "CDemo::ReadUserCmd", buffer, length );

				g_ClientDLL->DecodeUserCmdFromBuffer( msg, outgoing_sequence );

				// Note, we need to have the current outgoing sequence correct so we can do prediction
				//  correctly during playback
				cl.lastoutgoingcommand = outgoing_sequence;
				
			}
			break;
		default:
			{
				bStopReading = true;

				if ( IsSkipping() )
				{
					// adjust playback host_tickcount when skipping
					m_nStartTick = host_tickcount - tick;
				}
			}
			break;
		}
	}

	if ( cmd == dem_packet )
	{
		// remember last frame we read a dem_packet update
		m_nTimeDemoCurrentFrame = host_framecount;
		m_nTimeDemoPacketTick = tick;
	}
	
	int inseq, outseqack, outseq = 0;

	democmdinfo_t info;
	m_DemoFile.ReadCmdInfo( info );
	StoreDemoCommandInfo( tick, info );

	m_DemoFile.ReadSequenceInfo( inseq, outseqack );
	cl.m_NetChannel->SetSequenceData( outseq, inseq, outseqack );

	int length = m_DemoFile.ReadRawData( (char*)m_DemoPacket.data,  NET_MAX_PAYLOAD );

	if ( demo_debug.GetBool() )
	{
		Msg( "%d network packet [%d]\n", tick, length );
	}

	if ( length > 0 )
	{
		// succsessfully read new demopacket
		m_DemoPacket.received = realtime;
		m_DemoPacket.size = length;
		m_DemoPacket.message.StartReading( m_DemoPacket.data,  m_DemoPacket.size );
	
		if ( demo_debug.GetInt() >= 1 )
		{
			Msg( "Demo message, tick %i, %i bytes\n", GetPlaybackTick(), length );
		}
	}

	// Try and jump ahead one frame
	m_bInterpolateView = ParseAheadForInterval( tick, 8 );

	// ConMsg( "Reading message for %i : %f skip %i\n", m_nFrameCount, fElapsedTime, forceskip ? 1 : 0 );

	// Skip a few ticks before doing any timing
	if ( (m_nTimeDemoStartFrame < 0) && GetPlaybackTick() > 100 )
	{
		m_nTimeDemoStartFrame = host_framecount;
		m_flTimeDemoStartTime = Sys_FloatTime();
		m_flTotalFPSVariability = 0.0f;
		m_flTimeDemoLastFrameTime = m_flTimeDemoStartTime;
		m_TimeDemoFrameTimes.RemoveAll();

		if ( m_bTimeDemo )
		{
			g_EngineStats.BeginRun();
		}
	}

	if ( m_nSnapshotTick > 0 && m_nSnapshotTick <= GetPlaybackTick() )
	{
		const char *filename = "benchframe";

		if ( m_SnapshotFilename[0] )
			filename = m_SnapshotFilename;

		CL_TakeScreenshot( filename ); // take a screenshot
		m_nSnapshotTick = 0;

		if ( s_bBenchframe )
		{
			Cbuf_AddText( "stopdemo\n" );
		}
	}

	return &m_DemoPacket;
}

void CDemoPlayer::StoreDemoCommandInfo( int tick, const democmdinfo_t& info )
{
	if ( !m_bHasLastCmdInfoTick || m_nLastCmdInfoTick != tick )
	{
		m_nLastCmdInfoTick = tick;
		m_bHasLastCmdInfoTick = true;
		m_bLastCmdInfoTickHasFlags = false;
		m_LastCmdInfo = info;
	}

	m_bLastCmdInfoTickHasFlags |= info.flags != FDEMO_NORMAL;
	if ( m_bLastCmdInfoTickHasFlags )
	{
		m_LastCmdInfo = info;
	}
}

void CDemoPlayer::InterpolateDemoCommand( int targettick, DemoCommandQueue& prev, DemoCommandQueue& next )
{
	CUtlVector< DemoCommandQueue >& list = m_DestCmdInfo;
	int c = list.Count();

	prev.info.Reset();
	next.info.Reset();

	if ( c < 2 )
	{
		// we need at least two entries to interpolate
		return; 
	}

	int i = 0;
	int savedI = -1;

	DemoCommandQueue *entry1 = &list[ i ];
	DemoCommandQueue *entry2 = &list[ i+1 ];

	while ( true )
	{
		if ( (entry1->tick <= targettick) && (entry2->tick > targettick) )
		{
			// Means we hit a FDEMO_NOINTERP along the way to now
			if ( savedI != -1 )
			{
				prev = list[ savedI ];
				next = list[ savedI + 1 ];
			}
			else
			{
				int first = i;
				for ( int j = i; j >= 0 && list[ j ].tick == entry1->tick; --j )
				{
					if ( list[ j ].info.flags != FDEMO_NORMAL )
					{
						first = i;
						break;
					}
					first = j;
				}
				prev = list[ first ];
				next = *entry2;
			}
			return;
		}

		// If any command between the previous target and now has the FDEMO_NOINTERP, we need to stop at the command just before that (entry), so we save off the I
		// We can't just return since we need to see if we actually get to a spanning pair (though we always should).  Also, we only latch this final interp spot on
		///  the first FDEMO_NOINTERP we see
		if ( savedI == -1 &&
			 entry2->tick > m_nPreviousTick &&
			 entry2->tick <= targettick &&
			 entry2->info.flags & FDEMO_NOINTERP )
		{
			savedI = i;
		}

		if ( i+2 == c )
			break;

		i++;
		entry1 = &list[ i ];
		entry2 = &list[ i+1 ];
	}	

	Assert( 0 );
}

static ConVar demo_legacy_rollback( "demo_legacy_rollback", "1", 0, "Use legacy view interpolation rollback amount in demo playback." );

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CDemoPlayer::InterpolateViewpoint( void )
{
	if ( !IsPlayingBack() )
		return;

	democmdinfo_t outinfo;
	outinfo.Reset();

	bool bHasValidData =
		 m_LastCmdInfo.viewOrigin != vec3_origin ||
		 m_LastCmdInfo.viewAngles != vec3_angle ||
		 m_LastCmdInfo.localViewAngles != vec3_angle ||
		 m_LastCmdInfo.flags != 0;

	int nTargetTick = GetPlaybackTick();

	// Player view needs to be one tick interval in the past like the client DLL entities
	if ( cl.m_nMaxClients == 1 )
	{
		if ( demo_legacy_rollback.GetBool() )
		{
			nTargetTick -= TIME_TO_TICKS( cl.GetClientInterpAmount() ) + 1;
		}
		else
		{
			nTargetTick -= 1;
		}
	}

	float vel = 0.0f;
	float angVel = 0.0f; 
	if ( m_bInterpolateView && demo_interpolateview.GetBool() && bHasValidData )
	{
		DemoCommandQueue prev, next;
		float frac = 0.0f;

		prev.info = m_LastCmdInfo;
		prev.tick = -1;
		next.info = m_LastCmdInfo;
		next.tick = -1;

		// Determine current time slice
		
		InterpolateDemoCommand( nTargetTick, prev, next );

		float dt = TICKS_TO_TIME(next.tick-prev.tick);

		frac = (TICKS_TO_TIME(nTargetTick-prev.tick)+cl.m_tickRemainder)/dt;

		frac = clamp( frac, 0.0f, 1.0f );

		// Now interpolate
		Vector delta;

		Vector startorigin = prev.info.GetViewOrigin();
		Vector destorigin = next.info.GetViewOrigin();

		// check for teleporting - since there can be multiple cmd packets between a game frame,
		// we need to check from the last actually ran command to see if there was a teleport
		VectorSubtract( destorigin, m_LastCmdInfo.GetViewOrigin(), delta );
		float distmoved = delta.Length();
		
		if ( dt > 0.0f )
		{
			vel = distmoved / dt;
		}

		if ( dt > 0.0f )
		{
			QAngle startang = prev.info.GetLocalViewAngles();
			QAngle destang = next.info.GetLocalViewAngles();
	
			for ( int i = 0; i < 3; ++i )
			{
				float dAng = AngleNormalizePositive( destang[ i ] ) - AngleNormalizePositive( startang[ i ] );
				dAng = AngleNormalize( dAng );
				float aVel = fabs( dAng ) / dt;
				if ( aVel > angVel )
				{
					angVel = aVel;
				}
			}
		}

		// FIXME: This should be velocity based maybe?
		if ( (vel > demo_interplimit.GetFloat()) || 
			 (angVel > demo_avellimit.GetFloat() ) ||
			m_bResetInterpolation )
		{
			m_bResetInterpolation = false;

			// it's a teleport, just let it happen naturally next frame
			// setting frac to 1.0 (like it was previously) would just mean that we
			// are teleporting a frame ahead of when we should
			outinfo.viewOrigin = m_LastCmdInfo.GetViewOrigin();
			outinfo.viewAngles = m_LastCmdInfo.GetViewAngles();
			outinfo.localViewAngles = m_LastCmdInfo.GetLocalViewAngles();
		}
		else
		{
			outinfo.viewOrigin = startorigin + frac * ( destorigin - startorigin );

			Quaternion src, dest;
			Quaternion result;

			AngleQuaternion( prev.info.GetViewAngles(), src );
			AngleQuaternion( next.info.GetViewAngles(), dest );
			QuaternionSlerp( src, dest, frac, result );

			QuaternionAngles( result, outinfo.viewAngles );

			AngleQuaternion( prev.info.GetLocalViewAngles(), src );
			AngleQuaternion( next.info.GetLocalViewAngles(), dest );
			QuaternionSlerp( src, dest, frac, result );

			QuaternionAngles( result, outinfo.localViewAngles );
		}
	}
	else if ( bHasValidData )
	{
		// don't interpolate, just copy values
		outinfo.viewOrigin = m_LastCmdInfo.GetViewOrigin();
		outinfo.viewAngles = m_LastCmdInfo.GetViewAngles();
		outinfo.localViewAngles = m_LastCmdInfo.GetLocalViewAngles();
	}

	m_nPreviousTick = nTargetTick;

	// let any demo system override view ( drive, editor, smoother etc)
	bHasValidData |= OverrideView( outinfo );

	if ( !bHasValidData )
		return; // no validate data & no override, exit

	g_pClientSidePrediction->SetViewOrigin( outinfo.viewOrigin );
	g_pClientSidePrediction->SetViewAngles( outinfo.viewAngles );
	g_pClientSidePrediction->SetLocalViewAngles( outinfo.localViewAngles );
#ifndef DEDICATED
	VectorCopy( outinfo.viewAngles, cl.viewangles );
#endif

	
}

//-----------------------------------------------------------------------------
// Purpose: 
// Output : Returns true on success, false on failure.
//-----------------------------------------------------------------------------
bool CDemoPlayer::IsPlayingTimeDemo( void )
{
	return m_bTimeDemo && m_bPlayingBack;
}

//-----------------------------------------------------------------------------
// Purpose: 
// Output : Returns true on success, false on failure.
//-----------------------------------------------------------------------------
bool CDemoPlayer::IsPlayingBack( void )
{
	return m_bPlayingBack;
}

CDemoPlayer::CDemoPlayer()
{
	m_flAutoResumeTime = 0.0f;
	m_flPlaybackRateModifier = 1.0f;
	m_bTimeDemo = false;	
	m_nTimeDemoStartFrame = -1;	
	m_flTimeDemoStartTime = 0.0f;	
	m_flTotalFPSVariability = 0.0f;
	m_flTimeDemoLastFrameTime = -1.0;
	m_TimeDemoFrameTimes.RemoveAll();
	m_nTimeDemoCurrentFrame = -1; 
	m_bPlayingBack = false;
	m_bLoading = false;
	m_bPlaybackPaused = false;
	m_nSkipToTick = -1;
	m_nSkipPacketsPlayed = 0;
	m_nSnapshotTick = 0;
	m_SnapshotFilename[0] = 0;
	m_bResetInterpolation = false;
	m_nPreviousTick = 0;
	m_nLastCmdInfoTick = 0;
	m_bHasLastCmdInfoTick = false;
	m_bLastCmdInfoTickHasFlags = false;
	m_nEndTick = 0;
}

CDemoPlayer::~CDemoPlayer()
{
	StopPlayback();
	if ( g_ClientDLL )
	{
		g_ClientDLL->OnDemoPlaybackStop();
	}
}

//-----------------------------------------------------------------------------
// Purpose: Start's demo playback
// Input  : *name - 
//-----------------------------------------------------------------------------
bool CDemoPlayer::StartPlayback( const char *filename, bool bAsTimeDemo )
{
	m_bLoading = true;

	SCR_BeginLoadingPlaque();

	// Disconnect from server or stop running one
	int oldn = cl.demonum;
	cl.demonum = -1;
	Host_Disconnect(false);
	cl.demonum = oldn;

	if ( !m_DemoFile.Open( filename, true )  )
	{
		cl.demonum = -1;		// stop demo loop
		return false;
	}

	// Read in the m_DemoHeader
	demoheader_t *dh = m_DemoFile.ReadDemoHeader();

	if ( !dh )
	{
		ConMsg( "Failed to read demo header.\n" );
		m_DemoFile.Close();
		cl.demonum = -1;
		return false;
	}
	
	ConMsg ("Playing demo from %s.\n", filename);

	// Now read in the directory structure.
	m_bPlayingBack = true;
	cl.m_nSignonState= SIGNONSTATE_CONNECTED;

	ResyncDemoClock(); 

	// create a fake channel with a NULL address
	cl.m_NetChannel = NET_CreateNetChannel( NS_CLIENT, NULL, "DEMO", &cl, false, dh->networkprotocol );

	if ( !cl.m_NetChannel )
	{
		ConMsg ("CDemo::Play: failed to create demo net channel\n" );
		m_DemoFile.Close();
		cl.demonum = -1;		// stop demo loop
		Host_Disconnect(true);
	}
	
	cl.m_NetChannel->SetTimeout( -1.0f );	// never timeout
	
	Q_memset( &m_DemoPacket, 0, sizeof(m_DemoPacket) );

	// setup demo packet data buffer
	m_DemoPacket.data = new unsigned char[NET_MAX_PAYLOAD];
	m_DemoPacket.from.SetType( NA_LOOPBACK);
		
	cl.chokedcommands = 0;
	cl.lastoutgoingcommand = -1;
 	cl.m_flNextCmdTime = net_time;

	m_bTimeDemo = bAsTimeDemo;
	m_bDetailedTimeDemo = bAsTimeDemo && DetailedTimeDemo( timedemo_profile.GetInt(), timedemo_runcount.GetInt() );
	m_HostTotals = {};
	m_pMaterialTimer = m_bDetailedTimeDemo ? static_cast<TimeDemoMaterial *>( materials->QueryInterface( TIMEDEMO_MATERIAL_VERSION ) ) : nullptr;
	m_MaterialFrame = {};
	m_PresentStats = {};
	m_nRoundSamples = 0;
	m_ClientPeak = {};
	m_GlyphPeak = 0;
	m_GlyphPeakTick = -1;
	m_GlyphDetails = {};
	m_PostPeak = {};
	m_StartPeak = {};
	m_ChangedPeak = {};
	m_PhysicsPeak = {};
	m_WakePeak = {};
	m_ReleasePeak = {};
	m_nSlowFrameCount = 0;
	m_nTimeDemoPacketTick = -1;
	m_nTimeDemoCurrentFrame = -1;
	m_nTimeDemoStartFrame = -1;

	if ( m_bTimeDemo )
	{
		SeedRandomNumberGenerator( true );
	}

	demoaction->StartPlaying( filename );

	// m_bFastForwarding = false;
	m_flAutoResumeTime = 0.0f;
	m_flPlaybackRateModifier = 1.0f;

	scr_demo_override_fov = 0.0f;

	m_bLoading = false;

	return true;
}

//-----------------------------------------------------------------------------
// Capture only the EndFrame for this timedemo frame. Older material systems
// still run EndFrame normally without the optional breakdown.
//-----------------------------------------------------------------------------
void CDemoPlayer::EndMaterialFrame()
{
	if ( !m_pMaterialTimer )
	{
		materials->EndFrame();
		return;
	}

	*m_pMaterialTimer = {};
	m_pMaterialTimer->packetTick = m_nTimeDemoCurrentFrame == host_framecount ? m_nTimeDemoPacketTick : -1;
	m_pMaterialTimer->active = true;
	materials->EndFrame();
	m_pMaterialTimer->active = false;
	m_MaterialFrame = *m_pMaterialTimer;
}

void CDemoPlayer::MarkFrame( float flFPSVariability, double render, double client, double clientDLL, double sound )
{
	m_flTotalFPSVariability += flFPSVariability;

	// Wall clock time of every frame of a timedemo, for the frame time percentiles
	// (an average FPS hides stutter). Frames before the timing starts are not counted.
	if ( m_bTimeDemo && m_nTimeDemoStartFrame >= 0 && m_flTimeDemoLastFrameTime >= 0.0 )
	{
		double flNow = Sys_FloatTime();
		// About 4 hours at 1000 fps; stop recording rather than growing without bound
		if ( m_TimeDemoFrameTimes.Count() < 16 * 1024 * 1024 )
		{
			float seconds = (float)( flNow - m_flTimeDemoLastFrameTime );
			m_TimeDemoFrameTimes.AddToTail( seconds );

			// Timing starts partway through the first frame, so its segment
			// times don't describe the same interval as its wall clock time.
			int frame = host_framecount - m_nTimeDemoStartFrame;
			const int packetTick = m_nTimeDemoCurrentFrame == host_framecount ? m_nTimeDemoPacketTick : -1;
			if ( frame > 0 )
			{
				// Reuse existing host measurements in both modes. No extra clock reads.
				HostTotals_t &h = m_HostTotals;
				++h.count;
				h.wall += seconds;
				h.render += render;
				h.client += client;
				h.clientDLL += clientDLL;
				h.sound += sound;
				if ( m_bDetailedTimeDemo )
				{
					const double *t = g_TimeDemoRender.times.seconds;
					h.start += t[TD_START];
					h.world += t[TD_WORLD] + t[TD_WORLD_LIST];
					h.opaque += t[TD_OPAQUE];
					h.translucent += t[TD_TRANSLUCENT];
					h.uiSimulate += t[TD_VGUI_SIMULATE];
					h.uiPaint += t[TD_VGUI_PAINT];
					h.uiRoot += t[TD_VGUI_UI];
					h.uiClient += t[TD_VGUI_CLIENT];
					h.uiTools += t[TD_VGUI_TOOLS];
					h.end += t[TD_END];
					h.wait += m_MaterialFrame.wait;
				}
			}
			const bool haveClient = m_bDetailedTimeDemo && g_TimeDemoRender.clientFrame == host_framecount;
			if ( frame > 0 && haveClient && client > m_ClientPeak.seconds )
				m_ClientPeak = { frame, packetTick, client, g_TimeDemoRender.clientTimes };

			if ( frame > 0 && haveClient )
			{
				const TimeDemoNetwork &n = g_TimeDemoRender.clientTimes.network;
				if ( n.round > 0 && m_nRoundSamples < ARRAYSIZE( m_RoundSamples ) )
					m_RoundSamples[m_nRoundSamples++] = { frame, packetTick, n.ragdolls, n.parts,
						seconds, n.round, n.props, n.destroy, n.disable, n.dismantle };

				const double release = n.destroy;
				if ( release > m_ReleasePeak.seconds )
					m_ReleasePeak = { frame, packetTick, release, g_TimeDemoRender.clientTimes };

				const double post = g_TimeDemoRender.clientTimes.seconds[TD_POSTDATA];
				if ( post > m_PostPeak.seconds )
					m_PostPeak = { frame, packetTick, post, g_TimeDemoRender.clientTimes };
			}

			const double start = m_bDetailedTimeDemo ? g_TimeDemoRender.times.seconds[TD_START] : 0;
			if ( frame > 0 && start > m_StartPeak.seconds )
				m_StartPeak = { frame, packetTick, start, g_TimeDemoRender.times };

			if ( frame > 0 && m_bDetailedTimeDemo )
			{
				const TimeDemoStart &s = g_TimeDemoRender.times.start;
				HostTotals_t &h = m_HostTotals;
				h.lock += s.lock;
				h.interpolate += s.interpolate;
				h.view += s.view;
				h.animations += s.animations;
				h.changed += s.changed;
				h.think += s.think;
				h.simulate += s.simulate;
				h.physics += s.physics;
				h.bones += s.bones;
				h.effects += s.effects;
				h.particles += s.particles;
				h.visible += s.visible;

				if ( s.changed > m_ChangedPeak.seconds )
					m_ChangedPeak = { frame, packetTick, s.changed, g_TimeDemoRender.times };
				if ( s.physics > m_PhysicsPeak.seconds )
					m_PhysicsPeak = { frame, packetTick, s.physics, g_TimeDemoRender.times };
				if ( s.internal.wakeSearch > m_WakePeak.stats.wakeSearch )
					m_WakePeak = { frame, packetTick, s.internal };
			}

			const double glyphs = m_bDetailedTimeDemo ? g_TimeDemoRender.times.seconds[TD_GLYPHS] : 0;
			if ( frame > 0 && glyphs > m_GlyphPeak )
			{
				m_GlyphPeak = glyphs;
				m_GlyphPeakTick = packetTick;
				m_GlyphDetails = g_TimeDemoRender.times.glyphs;
			}
			if ( frame > 0 && m_MaterialFrame.hasPrevious )
			{
				const TimeDemoQueueJob &job = m_MaterialFrame.previous;
				const TimeDemoResources &r = job.stages.resources;
				if ( r.vertex || r.pixel || r.textures )
				{
					++m_PresentStats.resourceJobs;
					m_PresentStats.vertex += r.vertex;
					m_PresentStats.pixel += r.pixel;
					m_PresentStats.textures += r.textures;
					m_PresentStats.resourceSeconds += r.seconds;
					m_PresentStats.latest = { frame, job.packetTick, r };
				}
			}
			if ( frame > 0 && m_MaterialFrame.hasPrevious && m_MaterialFrame.previous.stages.calls )
			{
				const TimeDemoQueueJob &job = m_MaterialFrame.previous;
				++m_PresentStats.jobs;
				m_HostTotals.execute += job.execute;
				m_HostTotals.api += job.stages.api;
				const bool slow = job.stages.api > 0.004;
				const bool single = job.stages.calls == 1 && job.stages.apiEnd > job.stages.apiStart;
				// Return-to-return on the render thread, not display refresh time.
				// A missed job or a queue with multiple swaps breaks the chain.
				auto &stats = m_PresentStats;
				const bool consecutive = single && stats.lastSingleFrame > 0 &&
					stats.lastSingleFrame == frame - 1 && job.stages.apiStart >= stats.lastSingleEnd;
				if ( consecutive )
				{
					const double interval = job.stages.apiEnd - stats.lastSingleEnd;
					++stats.intervals;
					stats.intervalSum += interval;
					if ( interval > 0.004 )
						++stats.longIntervals;
					if ( interval > stats.peakInterval )
					{
						stats.peakInterval = interval;
						stats.intervalFrame = frame;
						stats.intervalTick = job.packetTick;
						stats.peakGap = job.stages.apiStart - stats.lastSingleEnd;
						stats.peakAPI = job.stages.apiEnd - job.stages.apiStart;
					}
				}
				// Cycles describe only the longest call, API time sums the job.
				if ( job.stages.calls == 1 && job.stages.apiCycles )
				{
					auto &sample = slow ? m_PresentStats.slow : m_PresentStats.normal;
					++sample.count;
					sample.api += job.stages.api;
					sample.cycles += job.stages.apiCycles;
				}
				if ( slow )
				{
					const TimeDemoGlyphs &g = g_TimeDemoRender.times.glyphs;
					const double waitOverlap = m_MaterialFrame.PresentOverlap();
					const double glyphOverlap = m_MaterialFrame.PresentOverlap( g.lockStart, g.lockEnd );
					if ( m_PresentStats.latest.frame == frame )
						++m_PresentStats.slowWithResources;
					m_PresentStats.stallWaitOverlap += waitOverlap;
					m_PresentStats.stallGlyphOverlap += glyphOverlap;
					// The outstanding job can overlap the host frame that joins it.
					if ( m_PresentStats.over4ms < ARRAYSIZE( m_PresentStats.stalls ) )
					{
						auto &stall = m_PresentStats.stalls[m_PresentStats.over4ms];
						stall = {
							frame, job.packetTick, job.stages.api, m_MaterialFrame.wait, seconds,
							waitOverlap, job.dispatch, job.execute,
							g.lockEnd - g.lockStart, glyphOverlap, job.stages.calls, job.stages.apiCycles,
							m_PresentStats.latest, 0, 0 };
						if ( consecutive )
						{
							stall.previousAPI = m_PresentStats.lastSingleAPI;
							stall.gap = job.stages.apiStart - m_PresentStats.lastSingleEnd;
						}
					}
					++m_PresentStats.over4ms;
				}
				if ( single )
				{
					m_PresentStats.lastSingleFrame = frame;
					m_PresentStats.lastSingleEnd = job.stages.apiEnd;
					m_PresentStats.lastSingleAPI = job.stages.api;
				}
				if ( job.stages.api > m_PresentStats.peak || m_PresentStats.jobs == 1 )
				{
					m_PresentStats.peak = job.stages.api;
					m_PresentStats.peakTick = job.packetTick;
					m_PresentStats.peakDevice = job.stages;
				}
			}
			if ( frame > 0 && ( m_nSlowFrameCount < ARRAYSIZE( m_SlowFrames ) ||
				seconds > m_SlowFrames[m_nSlowFrameCount - 1].seconds ) )
			{
				if ( m_nSlowFrameCount < ARRAYSIZE( m_SlowFrames ) )
					++m_nSlowFrameCount;
				int i = m_nSlowFrameCount - 1;
				while ( i > 0 && seconds > m_SlowFrames[i - 1].seconds )
				{
					m_SlowFrames[i] = m_SlowFrames[i - 1];
					--i;
				}
				m_SlowFrames[i] = { frame, GetPlaybackTick(), packetTick, seconds, render, client, clientDLL, sound,
					m_bDetailedTimeDemo ? g_TimeDemoRender.times : TimeDemoTimes{}, haveClient ?
						g_TimeDemoRender.clientTimes : TimeDemoTimes{}, m_MaterialFrame };
			}
		}
		m_flTimeDemoLastFrameTime = flNow;
		m_MaterialFrame = {};
	}
}

//-----------------------------------------------------------------------------
// Frame time statistics of a timedemo. "1% low" is the average FPS of the slowest 1% of
// the frames (the definition used by CapFrameX/PresentMon based tools).
//-----------------------------------------------------------------------------
struct TimeDemoFrameStats_t
{
	int		m_nFrames;
	float	m_flLow1FPS;		// average FPS of the slowest 1% of frames
	float	m_flLow01FPS;		// average FPS of the slowest 0.1% of frames
	float	m_flP99MS;			// 99th percentile frame time, ms
	float	m_flMaxMS;			// longest frame, ms
};

static int __cdecl CompareFrameTimesDescending( const float *a, const float *b )
{
	return ( *a < *b ) ? 1 : ( ( *a > *b ) ? -1 : 0 );
}

static bool ComputeTimeDemoFrameStats( const CUtlVector< float > &frameTimes, TimeDemoFrameStats_t &stats )
{
	memset( &stats, 0, sizeof( stats ) );
	int nCount = frameTimes.Count();
	if ( nCount < 2 )
		return false;

	CUtlVector< float > sorted;
	sorted.CopyArray( frameTimes.Base(), nCount );
	sorted.Sort( CompareFrameTimesDescending );

	// Average FPS of the slowest fraction of the frames (at least one frame)
	auto LowFPS = [&]( double flFraction ) -> float
	{
		int n = Max( 1, (int)( nCount * flFraction ) );
		double flTotal = 0.0;
		for ( int i = 0; i < n; i++ )
			flTotal += sorted[i];
		return flTotal > 0.0 ? (float)( n / flTotal ) : 0.0f;
	};

	stats.m_nFrames = nCount;
	stats.m_flLow1FPS = LowFPS( 0.01 );
	stats.m_flLow01FPS = LowFPS( 0.001 );
	stats.m_flP99MS = sorted[ Min( nCount - 1, (int)( nCount * 0.01 ) ) ] * 1000.0f;
	stats.m_flMaxMS = sorted[0] * 1000.0f;
	return true;
}

// Entity stages are exclusive. Keep the inclusive total in the existing report.
static double EntityTotal( const double *c )
{
	return c[TD_ENTITIES] + c[TD_PREDICTION] + c[TD_BASELINE] + c[TD_DECODE] +
		c[TD_POSTDATA] + c[TD_PVS] + c[TD_NET_NOTIFY];
}

#ifndef TIMEDEMO_REVISION
#define TIMEDEMO_REVISION "local " __DATE__ " " __TIME__
#endif

// Only opened after timing stops. Mirror the benchmark output directly so
// console scrollback and unrelated game messages cannot affect the file.
class CTimeDemoReport
{
public:
	CTimeDemoReport() : m_File( g_pFileSystem->Open( "SourceBench.txt", "a" ) )
	{
		if ( !m_File )
			Warning( "Timedemo: cannot append to SourceBench.txt\n" );
	}

	~CTimeDemoReport()
	{
		if ( m_File )
			g_pFileSystem->Close( m_File );
	}

	void operator()( const char *format, ... ) const
	{
		char line[2048];
		va_list args;
		va_start( args, format );
		V_vsnprintf( line, sizeof( line ), format, args );
		va_end( args );
		ConMsg( "%s", line );
		if ( m_File )
			g_pFileSystem->FPrintf( m_File, "%s", line );
	}

private:
	FileHandle_t m_File;
};

static void PrintEntityTimes( const CTimeDemoReport &report, const double *c )
{
	report( "    entity stages (ms): prediction %.3f, baseline %.3f, decode %.3f, post %.3f, pvs %.3f, notify %.3f, other %.3f\n",
		c[TD_PREDICTION]*1000, c[TD_BASELINE]*1000, c[TD_DECODE]*1000, c[TD_POSTDATA]*1000,
		c[TD_PVS]*1000, c[TD_NET_NOTIFY]*1000, c[TD_ENTITIES]*1000 );
}

static void PrintNetworkTimes( const CTimeDemoReport &report, const TimeDemoNetwork &n )
{
	report( "    packet (ms): %d events (unpack %.3f, dispatch %.3f), %d sounds %.3f\n",
		n.events, n.unpack*1000, n.dispatch*1000, n.sounds, n.soundQueue*1000 );
	report( "    decode (ms): %d updates, %d properties, pre %.3f, tables %.3f, merge %.3f\n",
		n.updates, n.properties, n.preUpdate*1000, n.tables*1000, n.merge*1000 );
	if ( n.listeners )
		report( "    events (ms): player_spawn %.3f, round_start %.3f (props %.3f, audio %.3f), %d callbacks, peak %s / %s %.3f\n",
			n.spawn*1000, n.round*1000, n.props*1000, n.audio*1000, n.listeners,
			n.listener.event, n.listener.name, n.listener.seconds*1000 );
	report( "    lifetime (ms): create %d %.3f, release %d %.3f, baseline write %.3f, PVS in %d out %d\n",
		n.creates, n.create*1000, n.deletes, n.destroy*1000, n.store*1000, n.enters, n.leaves );
	if ( n.ragdolls )
		report( "    ragdolls (ms): %d bodies, %d parts, detach %.3f, destroy %.3f\n",
			n.ragdolls, n.parts, n.disable*1000, n.dismantle*1000 );
	if ( n.entity.seconds > 0 )
		report( "    lifetime peak: %s %s %.3f ms\n", n.entity.creating ? "create" : "release",
			n.entity.name, n.entity.seconds*1000 );
}

static void PrintChangedTimes( const CTimeDemoReport &report, const TimeDemoStart &s )
{
	if ( !s.calls )
		return;
	report( "    changed (ms): %d calls (%d created) %.3f, peak %s #%d update %d %.3f\n",
		s.calls, s.created, s.callbacks*1000, s.networkClass, s.index, s.update, s.longest*1000 );
	const TimeDemoChanged &p = s.peak;
	report( "    peak callback (ms): predict %.3f, shadow %.3f, visibility %.3f, animation %.3f, soundscape %.3f, ragdoll %.3f\n",
		p.predict*1000, p.shadow*1000, p.visibility*1000, p.animation*1000, p.soundscape*1000, p.ragdoll*1000 );
	if ( p.lookup || p.newModel || p.modelMisses || p.soundMisses )
		report( "    peak resources (ms): lookup %.3f, OnNewModel %.3f, model misses %d %.3f (peak #%d %.3f), sound misses %d %.3f (peak #%d %.3f)\n",
			p.lookup*1000, p.newModel*1000, p.modelMisses, p.models*1000, p.slowModel.index, p.slowModel.seconds*1000,
			p.soundMisses, p.sounds*1000, p.slowSound.index, p.slowSound.seconds*1000 );
}

static void PrintWakeSearch( const CTimeDemoReport &report, const TimeDemoPhysics &p )
{
	const double remaining = p.wakeSearch - p.wakeTree - p.wakeFilter;
	report( "    IVP init (ms): %d collision searches %.3f, remaining %.3f\n",
		p.wakeSearches, p.wakeSearch*1000, (p.wakeInit - p.wakeSearch)*1000 );
	report( "    IVP search (ms): %d candidates, %d new pairs, tree %.3f, filter+match %.3f, remaining %.3f\n",
		p.wakeCandidates, p.wakeNewPairs, p.wakeTree*1000, p.wakeFilter*1000, remaining*1000 );
	report( "    IVP pairs: %d old, %d matched, %d removed, %d deferred, %d submitted, %d created\n",
		p.wakeOld, p.wakeMatched, p.wakeRemoved, p.wakeDeferred, p.wakeNewPairs, p.wakeCreated );
	report( "    IVP search remaining (ms): remove %.3f, delegate %.3f, other %.3f\n",
		p.wakeRemove*1000, p.wakeDelegate*1000, (remaining - p.wakeRemove - p.wakeDelegate)*1000 );
	if ( p.mindist.count || p.recursive.count || p.watcher.count )
		report( "    IVP roots (count, ms): mindist %d %.3f, recursive %d %.3f, watcher %d %.3f\n",
			p.mindist.count, p.mindist.seconds*1000, p.recursive.count, p.recursive.seconds*1000,
			p.watcher.count, p.watcher.seconds*1000 );
}

static void PrintPhysicsTimes( const CTimeDemoReport &report, const TimeDemoStart &s )
{
	report( "    physics (ms): step %.3f, sync %d objects %.3f, collisions %.3f, impacts %.3f\n",
		s.step*1000, s.activeObjects, s.sync*1000, s.collisions*1000, s.impacts*1000 );
	const TimeDemoPhysics &p = s.internal;
	if ( !p.calls )
		return;
	report( "    VPhysics (ms): calls %d, objects %d, pending %d, lock %.3f, cleanup %.3f, sleep %.3f, prepare %.3f, simulation %.3f, friction %.3f, finish %.3f\n",
		p.calls, p.objects, p.pending, p.lock*1000, p.cleanup*1000, p.sleep*1000, p.prepare*1000, p.simulation*1000, p.friction*1000, p.finish*1000 );
	report( "    IVP (ms): steps %d, cores %d, hulls %d, setup %.3f, solve %.3f, integrate %.3f, hull %.3f, distances %.3f, events %.3f\n",
		p.steps, p.cores, p.hulls, p.setup*1000, p.solve*1000, p.integrate*1000, p.hull*1000, p.distances*1000, p.events*1000 );
	report( "    IVP setup (ms): queued %d, revive %.3f, universe/values %.3f, listeners %d, callbacks %.3f, wheels %.3f\n",
		p.queued, p.revive*1000, p.activeValues*1000, p.listeners, p.callbacks*1000, p.wheels*1000 );
	if ( p.awakened )
		report( "    IVP wake (ms): cores %d, grew contacts %d, init %.3f, contacts %.3f, events %.3f\n",
			p.awakened, p.grewContacts, p.wakeInit*1000, p.wakeContacts*1000, p.wakeEvents*1000 );
	if ( p.wakeSearches )
		PrintWakeSearch( report, p );
}

static void PrintStartTimes( const CTimeDemoReport &report, const TimeDemoStart &s )
{
	report( "    start (ms): lock %.3f, interpolate %.3f, view %.3f, animations %.3f, changed %.3f, simulate %.3f, physics %.3f, bones %.3f, effects %.3f, particles %.3f, visible %.3f\n",
		s.lock*1000, s.interpolate*1000, s.view*1000, s.animations*1000, s.changed*1000, s.simulate*1000,
		s.physics*1000, s.bones*1000, s.effects*1000, s.particles*1000, s.visible*1000 );
	PrintChangedTimes( report, s );
	PrintPhysicsTimes( report, s );
}

static void PrintPostDetails( const CTimeDemoReport &report, const TimeDemoPost &p )
{
	if ( !p.calls )
		return;

	report( "    post (ms): %d calls, MDLCache lock %.3f, callbacks %.3f (model %.3f, animation %.3f), observer changes %d, last mode %d\n",
		p.calls, p.lock*1000, p.callbacks*1000, p.model*1000, p.animation*1000, p.observerChanges,
		p.observerChanges ? p.observerMode : -1 );
	report( "    model stages (ms): lookup %.3f, lazy loads %d (%.3f), OnNewModel %.3f, visibility %.3f\n",
		p.lookup*1000, p.misses, p.lazyLoad*1000, p.newModel*1000, p.visibility*1000 );
	if ( p.misses )
		report( "    slowest lazy model: #%d %.3f ms\n", p.slowModel.index, p.slowModel.seconds*1000 );
	report( "    longest callback: %s #%d update %d, %.3f ms\n", p.networkClass, p.index, p.update, p.longest*1000 );
}

static void PrintGlyphDetails( const CTimeDemoReport &report, const TimeDemoGlyphs &g )
{
	if ( !g.count )
		return;

	report( "    glyphs (ms): %d raster %.3f, %d uploads %.3f (downloads %d, material lock %.3f)\n",
		g.count, g.raster*1000, g.uploads, g.upload*1000, g.downloads, g.lock*1000 );
	report( "    longest raster: %s #%u height %d U+%04X %.3f ms, longest upload: %s #%u first U+%04X count %d %.3f ms\n",
		g.face, g.font, g.height, g.code, g.longest*1000, g.uploadFace, g.uploadFont, g.uploadCode, g.batch, g.longestUpload*1000 );
}

void CDemoPlayer::WriteTimeDemoResults( void )
{
	int		frames;
	float	time;
	frames = (host_framecount - m_nTimeDemoStartFrame) - 1;
	time = Sys_FloatTime() - m_flTimeDemoStartTime;
	if (!time)
	{
		time = 1;
	}
	if ( frames <= 0 )
		return;

	static unsigned run = 0;
	CTimeDemoReport report;
	report( "\n=== Timedemo build %s, process run %u, demo %s ===\n",
		TIMEDEMO_REVISION, ++run, V_UnqualifiedFileName( m_DemoFile.m_szFileName ) );
	report( "    interfaces: %s client %d surface %d, %s connected %d, learned model requests %d\n",
		TIMEDEMO_RENDER_VERSION, g_TimeDemoRender.hasClient, g_TimeDemoRender.hasSurface,
		TIMEDEMO_MATERIAL_VERSION, m_pMaterialTimer != nullptr, cl.GetLearnedPreloadCount() );
	report( "    HUD precache: DefaultSmall #%u, CSweaponsSmall #%u\n",
		g_TimeDemoRender.nameFont, g_TimeDemoRender.iconFont );
	report( "    profiling: %s\n", m_bDetailedTimeDemo ? "detailed" : "light" );
	const HostTotals_t &h = m_HostTotals;
	if ( h.count )
	{
		const double us = 1e6 / h.count;
		report( "    host mean (us): %d frames, wall %.2f, render %.2f, client %.2f, cl_dll %.2f, sound %.2f\n",
			h.count, h.wall*us, h.render*us, h.client*us, h.clientDLL*us, h.sound*us );
		if ( m_bDetailedTimeDemo )
		{
			const double paint = h.uiPaint + h.uiRoot + h.uiClient + h.uiTools;
			report( "    render mean (us): start %.2f, world+list %.2f, opaque %.2f, translucent %.2f, vgui %.2f, end %.2f (wait %.2f)\n",
				h.start*us, h.world*us, h.opaque*us, h.translucent*us, (h.uiSimulate + paint)*us, h.end*us, h.wait*us );
			report( "    vgui mean (us): simulate %.2f, paint %.2f\n", h.uiSimulate*us, paint*us );
			report( "    paint mean (us): UI %.2f, client %.2f, tools %.2f, other %.2f\n",
				h.uiRoot*us, h.uiClient*us, h.uiTools*us, h.uiPaint*us );
		}
		if ( m_bDetailedTimeDemo && g_TimeDemoRender.hasClient )
		{
			report( "    start mean (us): lock %.2f, interpolate %.2f, view %.2f, animations %.2f, changed %.2f, simulate %.2f, physics %.2f, bones %.2f, effects %.2f, particles %.2f, visible %.2f\n",
				h.lock*us, h.interpolate*us, h.view*us, h.animations*us, h.changed*us, h.simulate*us,
				h.physics*us, h.bones*us, h.effects*us, h.particles*us, h.visible*us );
			report( "    simulate mean (us): client thinks %.2f, entities and setup %.2f\n",
				h.think*us, (h.simulate - h.think)*us );
		}
		if ( m_PresentStats.jobs )
			report( "    queue mean (us): execute %.2f (Present API %.2f)\n",
				h.execute*1e6/m_PresentStats.jobs, h.api*1e6/m_PresentStats.jobs );
	}
	float flVariability = (m_flTotalFPSVariability / (float)frames);
	report ("%i frames %5.3f seconds %5.2f fps (%5.2f ms/f) %5.3f fps variability\n", frames, time, frames/time, 1000*time/frames, flVariability );

	TimeDemoFrameStats_t frameStats;
	bool bHaveFrameStats = ComputeTimeDemoFrameStats( m_TimeDemoFrameTimes, frameStats );
	if ( bHaveFrameStats )
	{
		report( "1%% low %5.2f fps, 0.1%% low %5.2f fps, 99th percentile %5.2f ms/f, max %5.2f ms/f\n",
			frameStats.m_flLow1FPS, frameStats.m_flLow01FPS, frameStats.m_flP99MS, frameStats.m_flMaxMS );
	}
	if ( m_nSlowFrameCount )
	{
		if ( m_PresentStats.jobs )
		{
			report( "Device Present: %d queued jobs, %d over 4 ms, peak %.3f ms at dem_tick %d\n",
				m_PresentStats.jobs, m_PresentStats.over4ms, m_PresentStats.peak * 1000, m_PresentStats.peakTick );
			report( "    queued creates: %d jobs, VS %d, PS %d, textures %d, %.3f ms total, %d stalled jobs with creates\n",
				m_PresentStats.resourceJobs, m_PresentStats.vertex, m_PresentStats.pixel, m_PresentStats.textures,
				m_PresentStats.resourceSeconds*1000, m_PresentStats.slowWithResources );
			auto reportCycles = [&]( const char *group, const PresentStats_t::CycleSample &s )
			{
				if ( s.count )
					report( "    single Present %s: %d samples, mean %.3f ms, %.3f million render thread cycles\n",
						group, s.count, s.api * 1000 / s.count, s.cycles / 1e6 / s.count );
			};
			const auto &pace = m_PresentStats;
			if ( pace.intervals )
			{
				report( "    Present returns (ms): %d intervals, mean %.3f, over 4 ms %d, peak %.3f (gap %.3f, API %.3f), host frame %d, job dem_tick %d\n",
					pace.intervals, pace.intervalSum*1000 / pace.intervals, pace.longIntervals,
					pace.peakInterval*1000, pace.peakGap*1000, pace.peakAPI*1000, pace.intervalFrame, pace.intervalTick );
			}
			reportCycles( "<=4 ms", m_PresentStats.normal );
			reportCycles( ">4 ms", m_PresentStats.slow );
			if ( m_PresentStats.over4ms )
				report( "    all stalled jobs: longest Present overlap totals (ms): host wait %.3f, glyph lock %.3f\n",
					m_PresentStats.stallWaitOverlap*1000, m_PresentStats.stallGlyphOverlap*1000 );
			const TimeDemoPresent &device = m_PresentStats.peakDevice;
			report( "    peak device: windowed %d, 9Ex %d, buffers %u, swap effect %u, interval 0x%08x\n",
				device.windowed, device.ex, device.buffers, device.swapEffect, device.interval );
		}
		for ( int i = 0; i < m_PresentStats.over4ms && i < ARRAYSIZE( m_PresentStats.stalls ); ++i )
		{
			const PresentStats_t::Stall &s = m_PresentStats.stalls[i];
			report( "    Present stall: job dem_tick %d API %.3f ms, host frame %d wait %.3f ms, wall %.3f ms\n",
				s.packetTick, s.api*1000, s.frame, s.wait*1000, s.wall*1000 );
			report( "    queue (ms): dispatch %.3f, execute %.3f, calls %d, longest API overlap with host wait %.3f\n",
				s.dispatch*1000, s.execute*1000, s.calls, s.overlap*1000 );
			if ( s.previousAPI > 0 )
				report( "    previous Present (ms): API %.3f, gap to stalled call %.3f\n",
					s.previousAPI*1000, s.gap*1000 );
			if ( s.resources.frame )
			{
				const TimeDemoResources &r = s.resources.sample;
				report( "    latest queued creates: %d host frames back, dem_tick %d, VS %d, PS %d, textures %d, %.3f ms, peak %s %.3f ms\n",
					s.frame - s.resources.frame, s.resources.packetTick, r.vertex, r.pixel, r.textures,
					r.seconds*1000, r.name, r.peak*1000 );
			}
			if ( s.apiCycles )
				report( "    longest Present: render thread %.3f million cycles\n", s.apiCycles / 1e6 );
			if ( s.glyphLock > 0 )
				report( "    longest glyph lock (ms): %.3f, overlap with longest Present %.3f\n",
					s.glyphLock*1000, s.glyphOverlap*1000 );
		}
		for ( int i = 0; i < m_nRoundSamples; ++i )
		{
			const RoundSample_t &s = m_RoundSamples[i];
			report( "Round frame %d dem_tick %d (ms): wall %.3f, round_start %.3f, props %.3f, release %.3f, %d bodies, %d parts, detach %.3f, destroy %.3f\n",
				s.frame, s.packetTick, s.wall*1000, s.round*1000, s.props*1000, s.release*1000,
				s.bodies, s.parts, s.detach*1000, s.destroy*1000 );
		}
		if ( m_ClientPeak.frame )
		{
			const double *c = m_ClientPeak.passes.seconds;
			report( "Client peak frame %d dem_tick %d: %.3f ms (read %.3f, entities %.3f, messages %.3f, packet_end %.3f, panels %.3f, spectator %.3f, glyphs %.3f, other %.3f)\n",
				m_ClientPeak.frame, m_ClientPeak.packetTick, m_ClientPeak.seconds*1000,
				c[TD_READ]*1000, EntityTotal( c )*1000, c[TD_MESSAGES]*1000, c[TD_PACKET_END]*1000,
				c[TD_PANELS]*1000, c[TD_SPECTATOR]*1000, c[TD_GLYPHS]*1000, c[TD_OTHER]*1000 );
			PrintEntityTimes( report, c );
			PrintNetworkTimes( report, m_ClientPeak.passes.network );
		}
		if ( m_PostPeak.frame )
		{
			report( "PostDataUpdate peak frame %d dem_tick %d: %.3f ms\n",
				m_PostPeak.frame, m_PostPeak.packetTick, m_PostPeak.seconds*1000 );
			PrintPostDetails( report, m_PostPeak.passes.post );
		}
		if ( m_StartPeak.frame && g_TimeDemoRender.hasClient )
		{
			report( "Render start peak frame %d dem_tick %d: %.3f ms\n",
				m_StartPeak.frame, m_StartPeak.packetTick, m_StartPeak.seconds*1000 );
			PrintStartTimes( report, m_StartPeak.passes.start );
		}
		if ( m_ChangedPeak.frame && m_ChangedPeak.frame != m_StartPeak.frame )
		{
			report( "Data change peak frame %d dem_tick %d: %.3f ms\n",
				m_ChangedPeak.frame, m_ChangedPeak.packetTick, m_ChangedPeak.seconds*1000 );
			PrintChangedTimes( report, m_ChangedPeak.passes.start );
		}
		if ( m_PhysicsPeak.frame && m_PhysicsPeak.frame != m_StartPeak.frame )
		{
			report( "Physics peak frame %d dem_tick %d: %.3f ms\n",
				m_PhysicsPeak.frame, m_PhysicsPeak.packetTick, m_PhysicsPeak.seconds*1000 );
			PrintPhysicsTimes( report, m_PhysicsPeak.passes.start );
		}
		if ( m_WakePeak.frame )
		{
			report( "IVP search peak frame %d dem_tick %d: %.3f ms\n",
				m_WakePeak.frame, m_WakePeak.packetTick, m_WakePeak.stats.wakeSearch*1000 );
			if ( m_WakePeak.frame != m_PhysicsPeak.frame && m_WakePeak.frame != m_StartPeak.frame )
				PrintWakeSearch( report, m_WakePeak.stats );
		}
		if ( m_ReleasePeak.frame && m_ReleasePeak.frame != m_ClientPeak.frame )
		{
			report( "Release peak frame %d dem_tick %d: %.3f ms\n",
				m_ReleasePeak.frame, m_ReleasePeak.packetTick, m_ReleasePeak.seconds*1000 );
			PrintNetworkTimes( report, m_ReleasePeak.passes.network );
		}
		if ( m_GlyphPeak > 0 )
		{
			report( "Render glyph misses peak %.3f ms at dem_tick %d\n", m_GlyphPeak*1000, m_GlyphPeakTick );
			PrintGlyphDetails( report, m_GlyphDetails );
		}
		report( "Slowest complete frames (ms)\n" );
		if ( m_bDetailedTimeDemo && !g_TimeDemoRender.hasClient )
			report( "Client render breakdown unavailable (included in other)\n" );
		for ( int i = 0; i < m_nSlowFrameCount; ++i )
		{
			const SlowFrame_t &f = m_SlowFrames[i];
			report( "  frame %d tick %d: %.3f ms (render %.3f, client %.3f, cl_dll %.3f, sound %.3f)\n",
				f.frame, f.tick, f.seconds * 1000.0, f.render * 1000.0, f.client * 1000.0,
				f.clientDLL * 1000.0, f.sound * 1000.0 );
			if ( !m_bDetailedTimeDemo )
				continue;
			const double *c = f.clientPasses.seconds;
			report( "    client stages: read %.3f, entities %.3f, messages %.3f, packet_end %.3f, panels %.3f, spectator %.3f, other %.3f\n",
				c[TD_READ]*1000, EntityTotal( c )*1000, c[TD_MESSAGES]*1000, c[TD_PACKET_END]*1000,
				c[TD_PANELS]*1000, c[TD_SPECTATOR]*1000, c[TD_OTHER]*1000 );
			PrintEntityTimes( report, c );
			PrintNetworkTimes( report, f.clientPasses.network );
			PrintPostDetails( report, f.clientPasses.post );
			if ( g_TimeDemoRender.hasClient )
				PrintStartTimes( report, f.passes.start );
			PrintGlyphDetails( report, f.passes.glyphs );
			const double *t = f.passes.seconds;
			if ( g_TimeDemoRender.hasSurface )
				report( "    glyph misses (ms): client %.3f, render %.3f\n", c[TD_GLYPHS]*1000, t[TD_GLYPHS]*1000 );
			const double paint = t[TD_VGUI_PAINT] + t[TD_VGUI_UI] + t[TD_VGUI_CLIENT] + t[TD_VGUI_TOOLS];
			report( "    render UI (ms): simulate %.3f, paint %.3f, panels %.3f, spectator %.3f\n",
				t[TD_VGUI_SIMULATE]*1000, paint*1000, t[TD_PANELS]*1000, t[TD_SPECTATOR]*1000 );
			report( "    dem_tick %d: start %.3f, world_list %.3f, world %.3f, entity_list %.3f, opaque %.3f, translucent %.3f\n",
				f.packetTick, t[TD_START]*1000, t[TD_WORLD_LIST]*1000, t[TD_WORLD]*1000, t[TD_ENTITY_LIST]*1000,
				t[TD_OPAQUE]*1000, t[TD_TRANSLUCENT]*1000 );
			report( "    shadows %.3f, lightmaps %.3f, effects %.3f, vgui %.3f, swap %.3f, end %.3f, other %.3f\n",
				t[TD_SHADOWS]*1000, t[TD_LIGHTMAPS]*1000, t[TD_EFFECTS]*1000, (t[TD_VGUI_SIMULATE] + paint)*1000,
				t[TD_SWAP]*1000, t[TD_END]*1000, t[TD_OTHER]*1000 );
			const TimeDemoMaterial &m = f.material;
			if ( m.measured )
			{
				report( "    end mode %d: prepare %.3f, wait %.3f, complete %.3f, begin_queue %.3f, submit %.3f, tail %.3f\n",
					m.mode, m.prepare*1000, m.wait*1000, m.complete*1000, m.beginQueue*1000, m.submit*1000, m.tail*1000 );
				if ( m.hasPrevious )
				{
					const TimeDemoQueueJob &job = m.previous;
					report( "    previous job dem_tick %d: dispatch %.3f, execute %.3f (present %.3f)\n",
						job.packetTick, job.dispatch*1000, job.execute*1000, job.present*1000 );
					const TimeDemoPresent &p = job.stages;
					if ( p.swaps )
					{
						report( "    present stages: swaps %d, calls %d, lock %.3f, flush %.3f, end_scene %.3f, prepare %.3f, api %.3f, cleanup %.3f, begin_scene %.3f\n",
							p.swaps, p.calls, p.lock*1000, p.flush*1000, p.endScene*1000, p.prepare*1000,
							p.api*1000, p.cleanup*1000, p.beginScene*1000 );
					}
				}
			}
		}
	}
	report( "=== End timedemo run %u ===\n", run );
	// Append in binary mode so newlines inside quoted fields survive on Windows.
#ifdef _WIN32
	const char *lineEnd = "\r\n";
#else
	const char *lineEnd = "\n";
#endif
	FileHandle_t fileHandle = g_pFileSystem->Open( "SourceBench.csv", "ab" );
	if ( !fileHandle )
	{
		Warning( "Timedemo: cannot append to SourceBench.csv\n" );
		return;
	}
	int width, height;
	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->GetWindowSize( width, height );

	const MaterialSystem_Config_t &config = materials->GetCurrentConfigForVideoCard();

	if ( !g_pFileSystem->Size( fileHandle ) )
	{
		g_pFileSystem->FPrintf( fileHandle, "demofile," );
		g_pFileSystem->FPrintf( fileHandle, "fps," );
		g_pFileSystem->FPrintf( fileHandle, "framerate variability," );
		g_pFileSystem->FPrintf( fileHandle, "totaltime," );
		g_pFileSystem->FPrintf( fileHandle, "numframes," );
		g_pFileSystem->FPrintf( fileHandle, "width," );
		g_pFileSystem->FPrintf( fileHandle, "height," );
		g_pFileSystem->FPrintf( fileHandle, "windowed," );
		g_pFileSystem->FPrintf( fileHandle, "vsync," );
		g_pFileSystem->FPrintf( fileHandle, "MSAA," );
		g_pFileSystem->FPrintf( fileHandle, "Aniso," );
		g_pFileSystem->FPrintf( fileHandle, "dxlevel," );
		g_pFileSystem->FPrintf( fileHandle, "cmdline," );
		g_pFileSystem->FPrintf( fileHandle, "driver name," );
		g_pFileSystem->FPrintf( fileHandle, "vendor id," );
		g_pFileSystem->FPrintf( fileHandle, "device id," );

//		g_pFileSystem->FPrintf( fileHandle, "sound," );
		g_pFileSystem->FPrintf( fileHandle, "Reduce fillrate," );
		g_pFileSystem->FPrintf( fileHandle, "reflect entities," );
		g_pFileSystem->FPrintf( fileHandle, "motion blur," );
		g_pFileSystem->FPrintf( fileHandle, "flashlight shadows," );
		g_pFileSystem->FPrintf( fileHandle, "mat_reduceparticles," );
		g_pFileSystem->FPrintf( fileHandle, "r_dopixelvisibility," );
		g_pFileSystem->FPrintf( fileHandle, "nulldevice," );
		g_pFileSystem->FPrintf( fileHandle, "timedemo_comment," );
		g_pFileSystem->FPrintf( fileHandle, "1%% low fps," );
		g_pFileSystem->FPrintf( fileHandle, "0.1%% low fps," );
		g_pFileSystem->FPrintf( fileHandle, "p99 frametime ms," );
		g_pFileSystem->FPrintf( fileHandle, "max frametime ms," );
		g_pFileSystem->FPrintf( fileHandle, "%s", lineEnd );
	}

	ConVarRef mat_vsync( "mat_vsync" );
	ConVarRef mat_antialias( "mat_antialias" );
	ConVarRef mat_forceaniso( "mat_forceaniso" );
	ConVarRef r_waterforcereflectentities( "r_waterforcereflectentities" );
	ConVarRef mat_motion_blur_enabled( "mat_motion_blur_enabled" );
	ConVarRef r_flashlightdepthtexture( "r_flashlightdepthtexture" );
	ConVarRef mat_reducefillrate( "mat_reducefillrate" );
	ConVarRef mat_reduceparticles( "mat_reduceparticles" );
	ConVarRef r_dopixelvisibility( "r_dopixelvisibility" );

	// The executable path in GetCmdLine is usually already in quotes.
	// Keep the original text, including any quotes, inside one CSV field.
	CUtlBuffer field;
	auto writeText = [&]( const char *text )
	{
		field.Clear();
		const bool quote = strpbrk( text, ",\"\r\n" ) != nullptr;
		if ( quote )
			field.PutChar( '"' );
		for ( ; *text; ++text )
		{
			if ( *text == '"' )
				field.PutChar( '"' );
			field.PutChar( *text );
		}
		if ( quote )
			field.PutChar( '"' );
		field.PutChar( ',' );
		g_pFileSystem->Write( field.Base(), field.TellPut(), fileHandle );
	};

	MaterialAdapterInfo_t info;
	materials->GetDisplayAdapterInfo( materials->GetCurrentAdapter(), info );
	writeText( m_DemoFile.m_szFileName );
	g_pFileSystem->FPrintf( fileHandle, "%5.1f,", frames/time );
	g_pFileSystem->FPrintf( fileHandle, "%5.1f,", flVariability );
	g_pFileSystem->FPrintf( fileHandle, "%5.1f,", time );
	g_pFileSystem->FPrintf( fileHandle, "%i,", frames );
	g_pFileSystem->FPrintf( fileHandle, "%i,", width );
	g_pFileSystem->FPrintf( fileHandle, "%i,", height );
	g_pFileSystem->FPrintf( fileHandle, "%s,", config.Windowed() ? "windowed" : "fullscreen");
	g_pFileSystem->FPrintf( fileHandle, "%s,", mat_vsync.GetBool() ? "on" : "off" );
	g_pFileSystem->FPrintf( fileHandle, "%d,", mat_antialias.GetInt() );
	g_pFileSystem->FPrintf( fileHandle, "%d,", mat_forceaniso.GetInt() );
	writeText( COM_DXLevelToString( g_pMaterialSystemHardwareConfig->GetDXSupportLevel() ) );
	writeText( CommandLine()->GetCmdLine() );
	writeText( info.m_pDriverName );
	g_pFileSystem->FPrintf( fileHandle, "0x%x,", info.m_VendorID );
	g_pFileSystem->FPrintf( fileHandle, "0x%x,", info.m_DeviceID );

//	g_pFileSystem->FPrintf( fileHandle, "%s,", CommandLine()->CheckParm( "-nosound" ) ? "off" : "on" );
	g_pFileSystem->FPrintf( fileHandle, "%s,", mat_reducefillrate.GetBool() ? "on" : "off" );
	g_pFileSystem->FPrintf( fileHandle, "%s,", r_waterforcereflectentities.GetBool() ? "on" : "off" );
	g_pFileSystem->FPrintf( fileHandle, "%s,", mat_motion_blur_enabled.GetBool() ? "on" : "off" );
	g_pFileSystem->FPrintf( fileHandle, "%s,", r_flashlightdepthtexture.GetBool() ? "on" : "off" );
	g_pFileSystem->FPrintf( fileHandle, "%s,", mat_reduceparticles.GetBool() ? "on" : "off" );
	g_pFileSystem->FPrintf( fileHandle, "%s,", r_dopixelvisibility.GetBool() ? "on" : "off" );
	g_pFileSystem->FPrintf( fileHandle, "%s,", CommandLine()->CheckParm( "-nulldevice" ) ? "yes" : "no" );

	const int comment = CommandLine()->FindParm( "-timedemo_comment" );
	writeText( comment && comment + 1 < CommandLine()->ParmCount() ? CommandLine()->GetParm( comment + 1 ) : "" );
	g_pFileSystem->FPrintf( fileHandle, "%5.1f,", frameStats.m_flLow1FPS );
	g_pFileSystem->FPrintf( fileHandle, "%5.1f,", frameStats.m_flLow01FPS );
	g_pFileSystem->FPrintf( fileHandle, "%5.2f,", frameStats.m_flP99MS );
	g_pFileSystem->FPrintf( fileHandle, "%5.2f,", frameStats.m_flMaxMS );
	g_pFileSystem->FPrintf( fileHandle, "%s", lineEnd );
	g_pFileSystem->Close( fileHandle );
}


void CDemoPlayer::PausePlayback( float seconds  )
{
	m_bPlaybackPaused = true;
	
	if ( seconds > 0.0f )
	{
		// Use true clock since everything else is frozen
		m_flAutoResumeTime = Sys_FloatTime() + seconds;
	}
	else
	{
		m_flAutoResumeTime = 0.0f;
	}
}

void CDemoPlayer::ResumePlayback()
{
	m_bPlaybackPaused = false;
	m_flAutoResumeTime = 0.0f;
}

bool CDemoPlayer::CheckPausedPlayback()
{
	if ( demo_pauseatservertick.GetInt() > 0 )
	{
		if ( cl.GetServerTickCount() >= demo_pauseatservertick.GetInt() )
		{
			PausePlayback( -1 );
			ETWMark1I( "DemoPlayer: Reached pause tick", cl.GetServerTickCount() );
			m_nSkipToTick = -1;
			demo_pauseatservertick.SetValue( 0 );
			Msg( "Demo paused at server tick %i\n", cl.GetServerTickCount() );
		}
	}
	
	if ( IsSkipping() )
	{
		if ( ( m_nSkipToTick > GetPlaybackTick() ) ||
			 ( ( m_nSkipToTick & SKIP_TO_TICK_FLAG ) == SKIP_TO_TICK_FLAG ) )
		{
			// we are skipping
			return false;
		}
		else
		{
			// we can't skip back (or finished skipping), so disable skipping
			ETWMark1I( "DemoPlayer: SkipToTick done", GetPlaybackTick() );
			m_nSkipToTick = -1;
		}
	}

	if ( !IsPlaybackPaused() )
		return false;

	if ( m_bPlaybackPaused )
	{
		if ( (m_flAutoResumeTime > 0.0f) &&
			 (Sys_FloatTime() >= m_flAutoResumeTime) )
		{
			// it's time to unpause replay
			ResumePlayback();
		}
	}

	return m_bPlaybackPaused;
}

bool CDemoPlayer::IsPlaybackPaused()
{
	if ( !IsPlayingBack() )
		return false;

	// never pause while reading signon data
	if ( m_nTimeDemoCurrentFrame < 0 )
		return false;

	// If skipping then do not pretend paused
	if ( IsSkipping() )
		return false;
	
	return m_bPlaybackPaused;
}

int CDemoPlayer::GetPlaybackStartTick( void )
{
	return m_nStartTick;
}

int CDemoPlayer::GetPlaybackTick( void )
{
	return host_tickcount - m_nStartTick;
}

void CDemoPlayer::ResyncDemoClock()
{
	m_bHasLastCmdInfoTick = false;
	m_nStartTick = host_tickcount;
	m_nPreviousTick = m_nStartTick;
}

float CDemoPlayer::GetPlaybackTimeScale()
{
	return m_flPlaybackRateModifier;
}

void CDemoPlayer::SetPlaybackTimeScale(float timescale)
{
	m_flPlaybackRateModifier = timescale;
}

void CDemoPlayer::SetBenchframe( int tick, const char *filename )
{
	m_nSnapshotTick = tick;

	if ( filename )
	{
		Q_strncpy( m_SnapshotFilename, filename, sizeof(m_SnapshotFilename) );
	}
}

static bool ComputeNextIncrementalDemoFilename( char *name, int namesize )
{
	FileHandle_t test;
	
	test = g_pFileSystem->Open( name, "rb" );
	if ( FILESYSTEM_INVALID_HANDLE == test )
	{
		// file doesn't exist, so we can use that 
		return true;
	}
	g_pFileSystem->Close( test );

	char basename[ MAX_OSPATH ];

	Q_StripExtension( name, basename, sizeof( basename ) );

	// Start looking for a valid name
	int i = 0;
	for ( i = 0; i < 1000; i++ )
	{
		char newname[ MAX_OSPATH ];
		Q_snprintf( newname, sizeof( newname ), "%s%03i.dem", basename, i );

		test = g_pFileSystem->Open( newname, "rb" );
		if ( FILESYSTEM_INVALID_HANDLE == test )
		{
			Q_strncpy( name, newname, namesize );
			return true;
		}
		g_pFileSystem->Close( test );
	}

	ConMsg( "Unable to find a valid incremental demo filename for %s, try clearing the directory of %snnn.dem\n", name, basename );
	return false;
}

//-----------------------------------------------------------------------------
// Purpose: List the contents of a demo file.
//-----------------------------------------------------------------------------
void CL_ListDemo_f( const CCommand &args )
{
	if ( cmd_source != src_command )
		return;

	// Find the file
	char name[MAX_OSPATH];

	Q_snprintf (name, sizeof(name), "%s", args[1]);
	
	Q_DefaultExtension( name, ".dem", sizeof( name ) );

	ConMsg ("Demo contents for %s:\n", name);

	CDemoFile demofile;

	if ( !demofile.Open( name, true ) )
	{
		ConMsg ("ERROR: couldn't open.\n");
		return;
	}

	demofile.ReadDemoHeader();

	demoheader_t *header = &demofile.m_DemoHeader;

	if ( !header )
	{
		ConMsg( "Failed reading demo header.\n" );
		demofile.Close();
		return;
	}
	
	if ( Q_strcmp ( header->demofilestamp, DEMO_HEADER_ID ) )
	{
		ConMsg( "%s is not a valid demo file\n", name);
		return;
	}

	ConMsg("Network protocol: %i\n", header->networkprotocol);
	ConMsg("Demo version    : %i\n", header->demoprotocol);
	ConMsg("Server name     : %s\n", header->servername);
	ConMsg("Map name        : %s\n", header->mapname);
	ConMsg("Game            : %s\n", header->gamedirectory);
	ConMsg("Player name     : %s\n", header->clientname);
	ConMsg("Time            : %.1f\n", header->playback_time);
	ConMsg("Ticks           : %i\n", header->playback_ticks);
	ConMsg("Frames          : %i\n", header->playback_frames);
	ConMsg("Signon size     : %i\n", header->signonlength);
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CON_COMMAND( stop, "Finish recording demo." )
{
	if ( cmd_source != src_command )
		return;

	if ( !demorecorder->IsRecording() )
	{
		ConDMsg ("Not recording a demo.\n");
		return;
	}

	demorecorder->StopRecording();
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CON_COMMAND_F( record, "Record a demo.", FCVAR_DONTRECORD )
{
	if ( g_ClientDLL == NULL )
	{
		ConMsg ("Can't record on dedicated server.\n");
		return;
	}	

	if ( args.ArgC() != 2 && args.ArgC() != 3 )
	{
		ConMsg ("record <demoname> [incremental]\n");
		return;
	}

	bool incremental = false;
	if ( args.ArgC() == 3 )
	{
		if ( !Q_stricmp( args[2], "incremental" ) )
		{
			incremental = true;
		}
	}
	
	if ( demorecorder->IsRecording() )
	{
		ConMsg ("Already recording.\n");
		return;
	}

	if ( demoplayer->IsPlayingBack() )
	{
		ConMsg ("Can't record during demo playback.\n");
		return;
	}

	// check path first
	if ( !COM_IsValidPath( args[1] ) )
	{
		ConMsg( "record %s: invalid path.\n", args[1] );
		return;
	}

	char	name[ MAX_OSPATH ];

	if ( !g_ClientDLL->CanRecordDemo( name, sizeof( name ) ) )
	{
		ConMsg( "%s\n", name );	// re-use name as the error string if the client prevents us from starting a demo
		return;
	}

	// remove .dem extension if user added it
	Q_StripExtension( args[1], name, sizeof( name ) );
	
	if ( incremental )
	{
		// If file exists, construct a better name
		if ( !ComputeNextIncrementalDemoFilename( name, sizeof( name ) ) )
		{
			return;
		}
	}
	// Record it
	demorecorder->StartRecording( name, incremental );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CL_PlayDemo_f( const CCommand &args )
{
	if ( cmd_source != src_command )
		return;

	if ( args.ArgC() != 2 )
	{
		ConMsg ("playdemo <demoname> : plays a demo file\n");
		return;
	}

	// Get the demo filename
	char name[ MAX_OSPATH ];
	Q_strncpy( name, args[1], sizeof( name ) );
	Q_DefaultExtension( name, ".dem", sizeof( name ) );

	// set current demo player to replay demo player?
	demoplayer = g_pClientDemoPlayer;

	//
	// open the demo file
	//
	if ( demoplayer->StartPlayback( name, false ) )
	{
		// Remove extension
		char basename[ MAX_OSPATH ];
		V_StripExtension( name, basename, sizeof( basename ) );
		g_ClientDLL->OnDemoPlaybackStart( basename );
	}
	else
	{
		SCR_EndLoadingPlaque();
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CL_TimeDemo_f( const CCommand &args )
{
	if ( cmd_source != src_command )
		return;

	if ( args.ArgC() < 2 || args.ArgC() > 4 )
	{
		ConMsg ("timedemo <demoname> <optional stats.txt> : gets demo speeds, starting from optional frame\n");
		return;
	}

	if( args.ArgC() >= 3 )
	{
		Q_strncpy( g_pStatsFile, args[ 2 ], sizeof( g_pStatsFile ) );
	}
	else
	{
		Q_strncpy( g_pStatsFile, "UNKNOWN", sizeof( g_pStatsFile ) );
	}

	// set current demo player to client demo player
	demoplayer = g_pClientDemoPlayer;
	
	// open the demo file
	char name[ MAX_OSPATH ];
	Q_strncpy (name, args[1], sizeof( name ) );
	Q_DefaultExtension( name, ".dem", sizeof( name ) );

	if ( !demoplayer->StartPlayback( name, true ) )
	{
		SCR_EndLoadingPlaque();
	}
}

void CL_TimeDemoQuit_f( const CCommand &args )
{
	demo_quitafterplayback.SetValue( 1 );
	CL_TimeDemo_f( args );
}

void CL_BenchFrame_f( const CCommand &args )
{
	if ( cmd_source != src_command )
		return;

	if ( args.ArgC() != 4 )
	{
		ConMsg ("benchframe <demoname> <frame> <tgafilename>: takes a snapshot of a particular frame in a demo\n");
		return;
	}

	g_pClientDemoPlayer->SetBenchframe( max( 0, atoi( args[2] ) ), args[3] );

	s_bBenchframe = true;

	mat_norendering.SetValue( 1 );
	
	// set current demo player to client demo player
	demoplayer = g_pClientDemoPlayer;
	
	// open the demo file
	char name[ MAX_OSPATH ];
	Q_strncpy (name, args[1], sizeof( name ) );
	Q_DefaultExtension( name, ".dem", sizeof( name ) );

	if ( !demoplayer->StartPlayback( name, true ) )
	{
		SCR_EndLoadingPlaque();
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CON_COMMAND( vtune, "Controls VTune's sampling." )
{
 	if ( args.ArgC() != 2 )
	{
		ConMsg ("vtune \"pause\" | \"resume\" : Suspend or resume VTune's sampling.\n");
		return;
	}
	
	if( !Q_strcasecmp( args[1], "pause" ) )
	{
		if(!vtune(false))
		{
			ConMsg("Failed to find \"VTPause()\" in \"vtuneapi.dll\".\n");
			return;
		}

		ConMsg("VTune sampling paused.\n");
	}

	else if( !Q_strcasecmp( args[1], "resume" ) )
	{
		if(!vtune(true))
		{
			ConMsg("Failed to find \"VTResume()\" in \"vtuneapi.dll\".\n");
			return;
		}
		
		ConMsg("VTune sampling resumed.\n");
	}

	else
	{
		ConMsg("Unknown vtune option.\n");
	}

}



CON_COMMAND_AUTOCOMPLETEFILE( playdemo, CL_PlayDemo_f, "Play a recorded demo file (.dem ).", NULL, dem );
CON_COMMAND_AUTOCOMPLETEFILE( timedemo, CL_TimeDemo_f, "Play a demo and report performance info.", NULL, dem );
CON_COMMAND_AUTOCOMPLETEFILE( timedemoquit, CL_TimeDemoQuit_f, "Play a demo, report performance info, and then exit", NULL, dem );
CON_COMMAND_AUTOCOMPLETEFILE( listdemo, CL_ListDemo_f, "List demo file contents.", NULL, dem );
CON_COMMAND_AUTOCOMPLETEFILE( benchframe, CL_BenchFrame_f, "Takes a snapshot of a particular frame in a time demo.", NULL, dem );

CON_COMMAND( demo_pause, "Pauses demo playback." )
{
	float seconds = -1.0;

	if ( args.ArgC() == 2 )
	{
		seconds = atof( args[1] );
	}

	demoplayer->PausePlayback( seconds );
}

CON_COMMAND( demo_resume, "Resumes demo playback." )
{
	demoplayer->ResumePlayback();
}

CON_COMMAND( demo_togglepause, "Toggles demo playback." )
{
	if ( !demoplayer->IsPlayingBack() )
		return;
	
	if ( demoplayer->IsPlaybackPaused() )
	{
		demoplayer->ResumePlayback();
	}
	else
	{
		demoplayer->PausePlayback( -1 );
	}
}

CON_COMMAND( demo_gototick, "Skips to a tick in demo." )
{
	bool bRelative = false;
	bool bPause = false;

	if ( args.ArgC() < 2 )
	{
		Msg("Syntax: demo_gototick <tick> [relative] [pause]\n");
		return;
	}
	
	int nTick = atoi( args[1] );
	
	if ( args.ArgC() >= 3 )
	{
		bRelative = Q_atoi( args[2] ) != 0;
	}

	if ( args.ArgC() >= 4 )
	{
		bPause = Q_atoi( args[3] ) != 0;
	}

	demoplayer->SkipToTick( nTick, bRelative, bPause );
}

CON_COMMAND( demo_setendtick, "Sets end demo playback tick. Set to 0 to disable." )
{
	if ( args.ArgC() != 2 )
	{
		Msg( "Syntax: demo_setendtick <tick>\n" );
		return;
	}

	int nTick = atoi( args[1] );

	demoplayer->SetEndTick( nTick );
}

CON_COMMAND( demo_timescale, "Sets demo replay speed." )
{
	float fScale = 1.0f;

	if ( args.ArgC() == 2 )
	{
		fScale = atof( args[1] );
		fScale = clamp( fScale, 0.0f, 100.0f );
	}

	demoplayer->SetPlaybackTimeScale( fScale );
}

bool CDemoPlayer::OverrideView( democmdinfo_t& info )
{
	if ( g_pDemoUI && g_pDemoUI->OverrideView( info, GetPlaybackTick() ) )
		return true;

	if ( g_pDemoUI2 && g_pDemoUI2->OverrideView( info, GetPlaybackTick() ) )
		return true;

	if ( demoaction && demoaction->OverrideView( info, GetPlaybackTick() ) )
		return true;

	return false;
}

void CDemoPlayer::OnStopCommand()
{
	cl.Disconnect( "Demo stopped", true);
}

void CDemoPlayer::ResetDemoInterpolation( void )
{
	m_bResetInterpolation = true;
}

int CDemoPlayer::GetProtocolVersion()
{
	Assert( IsPlayingBack() );
	if ( !IsPlayingBack() )
		return PROTOCOL_VERSION;

	return m_DemoFile.GetProtocolVersion();
}
