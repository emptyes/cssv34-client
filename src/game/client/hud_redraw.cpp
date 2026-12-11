//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $NoKeywords: $
//
//===========================================================================//
//
// hud_redraw.cpp
//
#include "cbase.h"
#include "hudelement.h"
#include "iclientmode.h"
#include "itextmessage.h"
#include "vgui_basepanel.h"
#include "hud_crosshair.h"
#include <vgui/ISurface.h>

#if defined( REPLAY_ENABLED )
#include "replay/ienginereplay.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

using namespace vgui;

//For progress bar orientations
const int CHud::HUDPB_HORIZONTAL = 0;
const int CHud::HUDPB_VERTICAL = 1;
const int CHud::HUDPB_HORIZONTAL_INV = 2;

// Called when a ConVar changes value
static void FovChanged_Callback( IConVar *pConVar, const char *pOldString, float flOldValue )
{
	ConVarRef var( pConVar );
	if ( engine->IsInGame() )
	{
		engine->ServerCmd( VarArgs( "fov %f\n", var.GetFloat() ) );
	}
}

static ConVar fov_watcher( "_fov", "0", 0, "Automates fov command to server.", FovChanged_Callback );

//-----------------------------------------------------------------------------
// User switches for single HUD elements (Options > Extra > HUD)
//-----------------------------------------------------------------------------
static ConVar cl_hud_health( "cl_hud_health", "1", FCVAR_ARCHIVE, "Show health on the HUD" );
static ConVar cl_hud_armor( "cl_hud_armor", "1", FCVAR_ARCHIVE, "Show armor on the HUD" );
static ConVar cl_hud_ammo( "cl_hud_ammo", "1", FCVAR_ARCHIVE, "Show ammo on the HUD" );
static ConVar cl_hud_money( "cl_hud_money", "1", FCVAR_ARCHIVE, "Show money on the HUD" );
static ConVar cl_hud_timer( "cl_hud_timer", "1", FCVAR_ARCHIVE, "Show the round timer on the HUD" );
static ConVar cl_hud_deathnotice( "cl_hud_deathnotice", "1", FCVAR_ARCHIVE, "Show the kill feed" );
static ConVar cl_hud_icons( "cl_hud_icons", "1", FCVAR_ARCHIVE, "Show buy zone, bomb, defuse kit and bomb target icons" );
static ConVar cl_hud_pickups( "cl_hud_pickups", "1", FCVAR_ARCHIVE, "Show picked up weapons and ammo" );
static ConVar cl_hud_damageindicator( "cl_hud_damageindicator", "1", FCVAR_ARCHIVE, "Show where damage comes from" );

struct HudUserSwitch_t
{
	const char *pszElement;
	ConVar *pVar;
};

static const HudUserSwitch_t s_HudUserSwitches[] =
{
	{ "CHudHealth", &cl_hud_health },
	{ "CHudArmor", &cl_hud_armor },
	{ "CHudAmmo", &cl_hud_ammo },
	{ "CHudAccount", &cl_hud_money },
	{ "HudAccount", &cl_hud_money },
	{ "CHudRoundTimer", &cl_hud_timer },
	{ "CHudDeathNotice", &cl_hud_deathnotice },
	{ "CHudShoppingCart", &cl_hud_icons },
	{ "CHudScenarioIcon", &cl_hud_icons },
	{ "CHudDefuser", &cl_hud_icons },
	{ "CHudC4", &cl_hud_icons },
	{ "CHudHistoryResource", &cl_hud_pickups },
	{ "CHudDamageIndicator", &cl_hud_damageindicator },
};

// Switch of each element in CHud::m_HudList, matched by name once per list change
static ConVar *GetHudUserSwitch( CHudElement *pElement )
{
	const char *pszName = pElement->GetName();
	if ( !pszName )
		return NULL;
	for ( int i = 0; i < ARRAYSIZE( s_HudUserSwitches ); i++ )
	{
		if ( !V_stricmp( pszName, s_HudUserSwitches[i].pszElement ) )
			return s_HudUserSwitches[i].pVar;
	}
	return NULL;
}

//-----------------------------------------------------------------------------
// Purpose: Think
//-----------------------------------------------------------------------------
void CHud::Think(void)
{
#if defined( REPLAY_ENABLED )
	// Don't draw this
	extern IEngineClientReplay *g_EngineClientReplay;
	const bool bPlayingReplay = g_pEngineClientReplay && g_pEngineClientReplay->IsPlayingReplayDemo();
#endif

	static CUtlVector< CHudElement * > s_SwitchElements;
	static CUtlVector< ConVar * > s_Switches;
	bool bListChanged = s_SwitchElements.Count() != m_HudList.Count();
	for ( int i = 0; !bListChanged && i < m_HudList.Count(); i++ )
		bListChanged = s_SwitchElements[i] != m_HudList[i];
	if ( bListChanged )
	{
		s_SwitchElements.CopyArray( m_HudList.Base(), m_HudList.Count() );
		s_Switches.SetCount( m_HudList.Count() );
		for ( int i = 0; i < m_HudList.Count(); i++ )
			s_Switches[i] = GetHudUserSwitch( m_HudList[i] );
	}

	// Determine the visibility of all hud elements
	for ( int i = 0; i < m_HudList.Size(); i++ )
	{
		// Visible?
		bool visible = m_HudList[i]->ShouldDraw();
		if ( visible && s_Switches[i] && !s_Switches[i]->GetBool() )
			visible = false;

#if defined( REPLAY_ENABLED )
		visible = visible && !bPlayingReplay;
#endif

		m_HudList[i]->SetActive( visible );

		// If it's a vgui panel, hide/show as appropriate
		vgui::Panel *pPanel = dynamic_cast<vgui::Panel*>(m_HudList[i]);
		if ( pPanel && pPanel->IsVisible() != visible )
		{
			pPanel->SetVisible( visible );
		}
		else if ( !pPanel )
		{
			// All HUD elements should now derive from vgui!!!
			Assert( 0 );
		}

		if ( visible )
		{
			m_HudList[i]->ProcessInput();
		}
	}

	// Let the active weapon at the keybits
	C_BaseCombatWeapon *pWeapon = GetActiveWeapon();
	if ( pWeapon )
	{
		pWeapon->HandleInput();
	}

	if ( ( m_flScreenShotTime > 0 ) && ( m_flScreenShotTime < gpGlobals->curtime ) )
	{
		if ( !IsX360() )
		{
			engine->ClientCmd( "screenshot" );
		}

		m_flScreenShotTime = -1;
	}
}

//-----------------------------------------------------------------------------
// Purpose:  The percentage passed in is expected and clamped to 0.0f to 1.0f
// Input  : x - 
//			y - 
//			width - 
//			height - 
//			percentage - 
//			clr - 
//			type - 
//-----------------------------------------------------------------------------
void CHud::DrawProgressBar( int x, int y, int width, int height, float percentage, Color& clr, unsigned char type )
{
	//Clamp our percentage
	percentage = MIN( 1.0f, percentage );
	percentage = MAX( 0.0f, percentage );

	Color lowColor = clr;
	lowColor[ 0 ] /= 2;
	lowColor[ 1 ] /= 2;
	lowColor[ 2 ] /= 2;

	//Draw a vertical progress bar
	if ( type == HUDPB_VERTICAL )
	{
		int	barOfs = height * percentage;

		surface()->DrawSetColor( lowColor );
		surface()->DrawFilledRect( x, y, x + width, y + barOfs );

		surface()->DrawSetColor( clr );
		surface()->DrawFilledRect( x, y + barOfs, x + width, y + height );
	}
	else if ( type == HUDPB_HORIZONTAL )
	{
		int	barOfs = width * percentage;

		surface()->DrawSetColor( lowColor );
		surface()->DrawFilledRect( x, y, x + barOfs, y +  height );

		surface()->DrawSetColor( clr );
		surface()->DrawFilledRect( x + barOfs, y, x + width, y + height );
	}
	else if ( type == HUDPB_HORIZONTAL_INV )
	{
		int	barOfs = width * percentage;

		surface()->DrawSetColor( clr );
		surface()->DrawFilledRect( x, y, x + barOfs, y + height );

		surface()->DrawSetColor( lowColor );
		surface()->DrawFilledRect( x + barOfs, y, x + width, y +  height );
	}
}

//-----------------------------------------------------------------------------
// Purpose:  The percentage passed in is expected and clamped to 0.0f to 1.0f
// Input  : x - 
//			y - 
//			*icon - 
//			percentage - 
//			clr - 
//			type - 
//-----------------------------------------------------------------------------
void CHud::DrawIconProgressBar( int x, int y, CHudTexture *icon, CHudTexture *icon2, float percentage, Color& clr, int type )
{
	if ( icon == NULL )
		return;

	//Clamp our percentage
	percentage = MIN( 1.0f, percentage );
	percentage = MAX( 0.0f, percentage );

	int	height = icon->Height();
	int	width  = icon->Width();

	//Draw a vertical progress bar
	if ( type == HUDPB_VERTICAL )
	{
		int	barOfs = height * percentage;

		icon2->DrawSelfCropped( 
			x, y,  // Pos
			0, 0, width, barOfs, // Cropped subrect
			clr );

		icon->DrawSelfCropped( 
			x, y + barOfs, 
			0, barOfs, width, height - barOfs, // Cropped subrect
			clr );
	}
	else if ( type == HUDPB_HORIZONTAL )
	{
		int	barOfs = width * percentage;

		icon2->DrawSelfCropped( 
			x, y,  // Pos
			0, 0, barOfs, height, // Cropped subrect
			clr );

		icon->DrawSelfCropped( 
			x + barOfs, y, 
			barOfs, 0, width - barOfs, height, // Cropped subrect
			clr );
	}
}


