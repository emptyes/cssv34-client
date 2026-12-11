//========= cssv34-client: extra options page ================================//
//
// Purpose: "Extra" tab in Options (radar and crosshair customization, client additions)
//
//=============================================================================//

#include "OptionsSubExtra.h"
#include "CvarToggleCheckButton.h"
#include "cvarslider.h"
#include "LabeledCommandComboBox.h"
#include "EngineInterface.h"
#include "filesystem.h"
#include "imageutils.h"

#include <KeyValues.h>
#include <vgui/IScheme.h>
#include <vgui/ISurface.h>
#include <vgui/ILocalize.h>
#include <vgui_controls/Label.h>
#include <vgui_controls/ScrollBar.h>
#include <vgui_controls/CheckButton.h>
#include <vgui_controls/TextImage.h>
#include "tier1/convar.h"
#include <stdio.h>

// memdbgon must be the last include file in a .cpp file!!!
#include <tier0/memdbgon.h>

using namespace vgui;

struct ExtraSliderDef_t
{
	const char *caption;
	const char *cvar;
	float flMin;
	float flMax;
	const char *fmt;
};

static const ExtraSliderDef_t s_Sliders[] =
{
	{ EXTRA_STR_SCALE, "cl_radar_scale",      0.25f, 4.0f,   "%.2f" },
	{ EXTRA_STR_SIZE,  "cl_radar_size",       0.5f,  2.5f,   "%.2f" },
	{ EXTRA_STR_ICON,  "cl_radar_icon_scale", 0.3f,  3.0f,   "%.2f" },
	{ EXTRA_STR_ALPHA, "cl_radaralpha",       0.0f,  255.0f, "%.0f" },
	{ EXTRA_STR_RADAR_X, "cl_radar_offset_x", 0.0f,  100.0f, "%.0f" },
	{ EXTRA_STR_RADAR_Y, "cl_radar_offset_y", 0.0f,  100.0f, "%.0f" },
	// crosshair (client.dll cvars, see weapon_csbase.cpp)
	{ EXTRA_STR_XH_SIZE,  "cl_crosshairsize",      0.0f,  15.0f, "%.1f" },
	{ EXTRA_STR_XH_THICK, "cl_crosshairthickness", 0.1f,  3.0f,  "%.1f" },
	{ EXTRA_STR_XH_GAP,   "cl_crosshairgap",      -5.0f,  10.0f, "%.1f" },
	{ EXTRA_STR_XH_DOTSIZE, "cl_crosshair_dotsize", 0.0f, 5.0f,  "%.1f" },
	{ EXTRA_STR_XH_OUTLINE_THICK, "cl_crosshair_outlinethickness", 1.0f, 3.0f, "%.0f" },
	{ EXTRA_STR_XH_ALPHA, "cl_crosshairalpha",     0.0f,  255.0f, "%.0f" },
	{ EXTRA_STR_XH_R,     "cl_crosshaircolor_r",   0.0f,  255.0f, "%.0f" },
	{ EXTRA_STR_XH_G,     "cl_crosshaircolor_g",   0.0f,  255.0f, "%.0f" },
	{ EXTRA_STR_XH_B,     "cl_crosshaircolor_b",   0.0f,  255.0f, "%.0f" },
};

// cl_crosshaircolor presets, same values as CWeaponCSBase::DrawCrosshair()
static const char *s_XhairColorNames[] = { EXTRA_STR_XH_C0, EXTRA_STR_XH_C1, EXTRA_STR_XH_C2, EXTRA_STR_XH_C3, EXTRA_STR_XH_C4, EXTRA_STR_XH_C5 };
static const unsigned char s_XhairColorRGB[][3] = { { 50, 250, 50 }, { 250, 50, 50 }, { 50, 50, 250 }, { 250, 250, 50 }, { 50, 250, 250 } };
static const int XHAIR_COLOR_CUSTOM = 5;

// cl_dynamiccrosshair values 0..3
static const char *s_XhairModeNames[] = { EXTRA_STR_XH_M0, EXTRA_STR_XH_M1, EXTRA_STR_XH_M2, EXTRA_STR_XH_M3 };

struct ExtraCheckDef_t
{
	const char *caption;
	const char *cvar;
};

static const ExtraCheckDef_t s_XhairChecks[] =
{
	{ EXTRA_STR_XH_OUTLINE, "cl_crosshair_drawoutline" },
	{ EXTRA_STR_XH_T,       "cl_crosshair_t" },
	{ EXTRA_STR_XH_DOT,     "cl_crosshairdot" },
};

// HUD element switches, see s_HudUserSwitches in client hud_redraw.cpp
static const ExtraCheckDef_t s_HudChecks[] =
{
	{ EXTRA_STR_HUD_HEALTH, "cl_hud_health" },
	{ EXTRA_STR_HUD_ARMOR, "cl_hud_armor" },
	{ EXTRA_STR_HUD_AMMO, "cl_hud_ammo" },
	{ EXTRA_STR_HUD_MONEY, "cl_hud_money" },
	{ EXTRA_STR_HUD_TIMER, "cl_hud_timer" },
	{ EXTRA_STR_HUD_DEATHNOTICE, "cl_hud_deathnotice" },
	{ EXTRA_STR_HUD_ICONS, "cl_hud_icons" },
	{ EXTRA_STR_HUD_PICKUPS, "cl_hud_pickups" },
	{ EXTRA_STR_HUD_DAMAGE, "cl_hud_damageindicator" },
};

//-----------------------------------------------------------------------------
// Layout helpers. Everything is measured from the real fonts at layout time,
// so the page works for any resolution / scheme font size / dialog size.
//-----------------------------------------------------------------------------
static int ExtraFontTall( HFont font, int fallback = 14 )
{
	if ( font == INVALID_FONT )
		return fallback;
	int t = surface()->GetFontTall( font );
	return t > 0 ? t : fallback;
}

static int ExtraTextWide( HFont font, const wchar_t *text )
{
	if ( font == INVALID_FONT || !text || !text[0] )
		return 0;
	int w = 0, t = 0;
	surface()->GetTextSize( font, text, w, t );
	return w;
}

// Greedy word wrap: inserts '\n' so that every line fits into maxWide pixels.
// Returns the number of lines.
static int ExtraWrapText( HFont font, const wchar_t *src, int maxWide, wchar_t *out, int outChars )
{
	out[0] = 0;
	if ( !src || !src[0] )
		return 1;

	if ( font == INVALID_FONT || maxWide <= 0 )
	{
		Q_wcsncpy( out, src, outChars * (int)sizeof( wchar_t ) );
		return 1;
	}

	int outLen = 0;
	int lineStart = 0;
	int lines = 1;
	const wchar_t *p = src;

	wchar_t measure[512];

	while ( *p )
	{
		while ( *p == L' ' )
			p++;
		if ( !*p )
			break;

		const wchar_t *wordStart = p;
		while ( *p && *p != L' ' )
			p++;
		int wordLen = (int)( p - wordStart );

		bool lineEmpty = ( outLen == lineStart );
		int needed = wordLen + ( lineEmpty ? 0 : 1 );
		if ( outLen + needed + 2 >= outChars )
			break;

		if ( !lineEmpty )
		{
			// measure "current line + space + word"
			int curLen = outLen - lineStart;
			bool bFits = false;
			if ( curLen + 1 + wordLen < (int)ARRAYSIZE( measure ) )
			{
				memcpy( measure, out + lineStart, curLen * sizeof( wchar_t ) );
				measure[curLen] = L' ';
				memcpy( measure + curLen + 1, wordStart, wordLen * sizeof( wchar_t ) );
				measure[curLen + 1 + wordLen] = 0;
				bFits = ExtraTextWide( font, measure ) <= maxWide;
			}

			if ( bFits )
			{
				out[outLen++] = L' ';
			}
			else
			{
				out[outLen++] = L'\n';
				lineStart = outLen;
				lines++;
			}
		}

		memcpy( out + outLen, wordStart, wordLen * sizeof( wchar_t ) );
		outLen += wordLen;
		out[outLen] = 0;
	}

	out[outLen] = 0;
	return lines;
}

// Sets wrapped text on a label (only if it changed, to avoid layout loops).
// Returns the height in pixels needed to show all lines.
static int ExtraApplyWrapped( Label *pLabel, const wchar_t *src, int maxWide )
{
	HFont font = pLabel->GetFont();
	wchar_t wrapped[512];
	int lines = ExtraWrapText( font, src, maxWide, wrapped, ARRAYSIZE( wrapped ) );

	wchar_t current[512];
	pLabel->GetText( current, sizeof( current ) );
	if ( wcscmp( current, wrapped ) )
		pLabel->SetText( wrapped );

	return lines * ExtraFontTall( font );
}

//-----------------------------------------------------------------------------
// Crosshair preview. Draws the crosshair with the same math as
// CWeaponCSBase::DrawCrosshair(), at the real on-screen size, from the values
// currently set on the page (before Apply). The spread part of the gap depends
// on the weapon and movement, so a typical value for a rifle at rest is used.
//-----------------------------------------------------------------------------
class CExtraCrosshairPreview : public Panel
{
	DECLARE_CLASS_SIMPLE( CExtraCrosshairPreview, Panel );
public:
	CExtraCrosshairPreview( COptionsSubExtra *pPage, const char *name ) : Panel( pPage, name ), m_pPage( pPage )
	{
		SetPaintBackgroundEnabled( false );
		SetMouseInputEnabled( false );
		m_pShot = NULL;
		m_nShotWide = m_nShotTall = 0;
		m_szShotName[0] = 0;
		m_nTexture = -1;
		m_nCropKey = -1;
		m_nTexWide = m_nTexTall = 0;
	}

	~CExtraCrosshairPreview()
	{
		free( m_pShot );
		if ( m_nTexture != -1 && surface() )
			surface()->DestroyTextureID( m_nTexture );
	}

	void ForgetShot()
	{
		free( m_pShot );
		m_pShot = NULL;
		m_nShotWide = m_nShotTall = 0;
		m_nCropKey = -1;
	}

	// loads resource/crosshair_bg/<name>.jpg when the selection changes; "" is no picture
	void SelectBackground( const char *pszName )
	{
		if ( !Q_strcmp( pszName, m_szShotName ) )
			return;
		Q_strncpy( m_szShotName, pszName, sizeof( m_szShotName ) );
		ForgetShot();
		if ( !pszName[0] )
			return;

		char szRel[MAX_PATH], szFull[MAX_PATH];
		Q_snprintf( szRel, sizeof( szRel ), CROSSHAIR_BG_DIR "/%s.jpg", pszName );
		if ( !g_pFullFileSystem->RelativePathToFullPath( szRel, "GAME", szFull, sizeof( szFull ) ) )
			return;
		int w = 0, h = 0;
		ConversionErrorType err = CE_SUCCESS;
		unsigned char *pRGBA = ImgUtl_ReadImageAsRGBA( szFull, w, h, err );
		if ( !pRGBA || err != CE_SUCCESS || w <= 0 || h <= 0 )
		{
			free( pRGBA );
			return;
		}
		m_pShot = pRGBA;
		m_nShotWide = w;
		m_nShotTall = h;
	}

	// Draws the middle of the shot at the size it has in the game: the part of the
	// screen that is around the crosshair. Returns false without a shot.
	bool DrawShot( int wide, int tall, int screenTall )
	{
		SelectBackground( m_pPage->GetCrosshairBackground() );
		if ( !m_pShot || screenTall <= 0 )
			return false;

		// pixels of the shot per pixel of this screen (the shot can be of another resolution)
		float flScale = (float)m_nShotTall / screenTall;
		int cropW = MIN( m_nShotWide, MAX( 1, RoundFloatToInt( wide * flScale ) ) );
		int cropH = MIN( m_nShotTall, MAX( 1, RoundFloatToInt( tall * flScale ) ) );
		// the texture holds at most TEX_WIDE x TEX_TALL pixels of the crop
		int dstW = MIN( cropW, (int)TEX_WIDE );
		int dstH = MIN( cropH, (int)TEX_TALL );

		int nKey = ( cropW << 16 ) ^ cropH;
		if ( m_nTexture == -1 )
			m_nTexture = surface()->CreateNewTextureID( true );
		if ( nKey != m_nCropKey )
		{
			// always the same (power of two) size: vgui keeps the size of the first upload
			static unsigned char s_Buf[TEX_WIDE * TEX_TALL * 4];
			memset( s_Buf, 0, sizeof( s_Buf ) );
			int x0 = ( m_nShotWide - cropW ) / 2;
			int y0 = ( m_nShotTall - cropH ) / 2;
			for ( int y = 0; y < dstH; y++ )
			{
				int sy = y0 + (int)( (int64)y * cropH / dstH );
				for ( int x = 0; x < dstW; x++ )
				{
					int sx = x0 + (int)( (int64)x * cropW / dstW );
					const unsigned char *src = m_pShot + ( (size_t)sy * m_nShotWide + sx ) * 4;
					unsigned char *dst = s_Buf + ( (size_t)y * TEX_WIDE + x ) * 4;
					dst[0] = src[0];
					dst[1] = src[1];
					dst[2] = src[2];
					dst[3] = 255;
				}
			}
			surface()->DrawSetTextureRGBA( m_nTexture, s_Buf, TEX_WIDE, TEX_TALL, false, true );
			m_nCropKey = nKey;
			m_nTexWide = dstW;
			m_nTexTall = dstH;
		}

		surface()->DrawSetColor( 255, 255, 255, 255 );
		surface()->DrawSetTexture( m_nTexture );
		surface()->DrawTexturedSubRect( 0, 0, wide, tall, 0.0f, 0.0f, (float)m_nTexWide / TEX_WIDE, (float)m_nTexTall / TEX_TALL );
		return true;
	}

	virtual void Paint()
	{
		int wide, tall;
		GetSize( wide, tall );
		int screenWide0, screenTall0;
		surface()->GetScreenSize( screenWide0, screenTall0 );

		if ( !DrawShot( wide, tall, screenTall0 ) )
		{
			// two backgrounds, so both a light and a dark crosshair can be judged
			surface()->DrawSetColor( 32, 34, 36, 255 );
			surface()->DrawFilledRect( 0, 0, wide / 2, tall );
			surface()->DrawSetColor( 150, 160, 150, 255 );
			surface()->DrawFilledRect( wide / 2, 0, wide, tall );
		}
		surface()->DrawSetColor( 90, 90, 90, 255 );
		surface()->DrawOutlinedRect( 0, 0, wide, tall );

		COptionsSubExtra *p = m_pPage;
		int screenWide, screenTall;
		surface()->GetScreenSize( screenWide, screenTall );
		const float yres = screenTall / 480.0f;

		int colorIndex = p->m_pXhairColor->GetActiveCommandIndex();
		int r, g, b;
		if ( colorIndex >= 0 && colorIndex < XHAIR_COLOR_CUSTOM )
		{
			r = s_XhairColorRGB[colorIndex][0];
			g = s_XhairColorRGB[colorIndex][1];
			b = s_XhairColorRGB[colorIndex][2];
		}
		else
		{
			r = clamp( RoundFloatToInt( p->m_pSlider[COptionsSubExtra::SLIDER_XH_R]->GetSliderValue() ), 0, 255 );
			g = clamp( RoundFloatToInt( p->m_pSlider[COptionsSubExtra::SLIDER_XH_G]->GetSliderValue() ), 0, 255 );
			b = clamp( RoundFloatToInt( p->m_pSlider[COptionsSubExtra::SLIDER_XH_B]->GetSliderValue() ), 0, 255 );
		}

		int alpha = 200;
		ConVarRef cl_crosshairusealpha( "cl_crosshairusealpha", true );
		if ( !cl_crosshairusealpha.IsValid() || cl_crosshairusealpha.GetBool() )
			alpha = clamp( RoundFloatToInt( p->m_pSlider[COptionsSubExtra::SLIDER_XH_ALPHA]->GetSliderValue() ), 0, 255 );

		int iBarSize = RoundFloatToInt( yres * p->m_pSlider[COptionsSubExtra::SLIDER_XH_SIZE]->GetSliderValue() );
		int iBarThickness = MAX( 1, RoundFloatToInt( yres * p->m_pSlider[COptionsSubExtra::SLIDER_XH_THICK]->GetSliderValue() ) );

		// spread part of the distance: rifle standing still
		int mode = p->m_pXhairMode->GetActiveCommandIndex();
		int iDistance;
		if ( mode == 2 || mode == 3 )
			iDistance = RoundFloatToInt( 4.0f * screenTall / 1200.0f );	// m_iCrosshairMinDistance of rifles
		else
			iDistance = RoundFloatToInt( yres * 0.5f );
		iDistance = MAX( 0, iDistance + RoundFloatToInt( yres * p->m_pSlider[COptionsSubExtra::SLIDER_XH_GAP]->GetSliderValue() ) );

		const int cx = wide / 2;
		const int cy = tall / 2;

		struct Rect_t { int x0, y0, x1, y1; };
		Rect_t rects[5];
		int n = 0;

		int iInnerLeft = cx - iDistance - iBarThickness / 2;
		int iInnerRight = iInnerLeft + 2 * iDistance + iBarThickness;
		int y0 = cy - iBarThickness / 2;
		rects[n++] = { iInnerLeft - iBarSize, y0, iInnerLeft, y0 + iBarThickness };
		rects[n++] = { iInnerRight, y0, iInnerRight + iBarSize, y0 + iBarThickness };

		int iInnerTop = cy - iDistance - iBarThickness / 2;
		int iInnerBottom = iInnerTop + 2 * iDistance + iBarThickness;
		int x0 = cx - iBarThickness / 2;
		if ( !p->m_pXhairCheck[COptionsSubExtra::CHECK_XH_T]->IsSelected() )
			rects[n++] = { x0, iInnerTop - iBarSize, x0 + iBarThickness, iInnerTop };
		rects[n++] = { x0, iInnerBottom, x0 + iBarThickness, iInnerBottom + iBarSize };

		if ( p->m_pXhairCheck[COptionsSubExtra::CHECK_XH_DOT]->IsSelected() )
		{
			int iDotSize = iBarThickness;
			float flDot = p->m_pSlider[COptionsSubExtra::SLIDER_XH_DOTSIZE]->GetSliderValue();
			if ( flDot > 0.0f )
				iDotSize = MAX( 1, RoundFloatToInt( yres * flDot ) );
			int dx0 = cx - iDotSize / 2;
			int dy0 = cy - iDotSize / 2;
			rects[n++] = { dx0, dy0, dx0 + iDotSize, dy0 + iDotSize };
		}

		if ( p->m_pXhairCheck[COptionsSubExtra::CHECK_XH_OUTLINE]->IsSelected() )
		{
			int o = MAX( 1, RoundFloatToInt( p->m_pSlider[COptionsSubExtra::SLIDER_XH_OUTLINE]->GetSliderValue() ) );
			surface()->DrawSetColor( 0, 0, 0, alpha );
			for ( int i = 0; i < n; i++ )
				surface()->DrawFilledRect( rects[i].x0 - o, rects[i].y0 - o, rects[i].x1 + o, rects[i].y1 + o );
		}

		surface()->DrawSetColor( r, g, b, alpha );
		for ( int i = 0; i < n; i++ )
		{
			// empty lines (size 0) are skipped like a zero-sized rect in the game
			if ( rects[i].x1 > rects[i].x0 && rects[i].y1 > rects[i].y0 )
				surface()->DrawFilledRect( rects[i].x0, rects[i].y0, rects[i].x1, rects[i].y1 );
		}
	}

private:
	enum { TEX_WIDE = 1024, TEX_TALL = 256 };
	COptionsSubExtra *m_pPage;
	unsigned char *m_pShot;		// RGBA
	int m_nShotWide, m_nShotTall;
	char m_szShotName[64];
	int m_nTexture;
	int m_nCropKey;
	int m_nTexWide, m_nTexTall;
};

COptionsSubExtra::COptionsSubExtra( vgui::Panel *parent ) : PropertyPage( parent, NULL )
{
	m_hTickFont = INVALID_FONT;

	m_pRadarHeader = new Label( this, "RadarHeader", EXTRA_STR_RADAR );
	m_pRadarLocked = new CCvarToggleCheckButton( this, "RadarLocked", EXTRA_STR_LOCKED, "cl_radar_locked" );

	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_RADAR, m_wszRadarHeader, sizeof( m_wszRadarHeader ) );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_LOCKED, m_wszRadarLocked, sizeof( m_wszRadarLocked ) );

	for ( int i = 0; i < NUM_SLIDERS; i++ )
	{
		char name[32];
		Q_snprintf( name, sizeof( name ), "ExtraCaption%d", i );
		m_pSliderCaption[i] = new Label( this, name, s_Sliders[i].caption );
		Q_snprintf( name, sizeof( name ), "ExtraSlider%d", i );
		m_pSlider[i] = new CCvarSlider( this, name, s_Sliders[i].caption, s_Sliders[i].flMin, s_Sliders[i].flMax, s_Sliders[i].cvar, true );
		Q_snprintf( name, sizeof( name ), "ExtraValue%d", i );
		m_pSliderValue[i] = new Label( this, name, "" );
		m_pSliderValue[i]->SetContentAlignment( Label::a_west );

		g_pVGuiLocalize->ConvertANSIToUnicode( s_Sliders[i].caption, m_wszSliderCaption[i], sizeof( m_wszSliderCaption[i] ) );
	}

	m_pXhairHeader = new Label( this, "XhairHeader", EXTRA_STR_XHAIR );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_XHAIR, m_wszXhairHeader, sizeof( m_wszXhairHeader ) );
	COMPILE_TIME_ASSERT( ARRAYSIZE( s_XhairChecks ) == NUM_XHAIR_CHECKS );
	COMPILE_TIME_ASSERT( ARRAYSIZE( s_Sliders ) == NUM_SLIDERS );
	for ( int i = 0; i < NUM_XHAIR_CHECKS; i++ )
	{
		char name[32];
		Q_snprintf( name, sizeof( name ), "XhairCheck%d", i );
		m_pXhairCheck[i] = new CCvarToggleCheckButton( this, name, s_XhairChecks[i].caption, s_XhairChecks[i].cvar );
		g_pVGuiLocalize->ConvertANSIToUnicode( s_XhairChecks[i].caption, m_wszXhairCheck[i], sizeof( m_wszXhairCheck[i] ) );
	}

	m_pXhairPreview = new CExtraCrosshairPreview( this, "XhairPreview" );
	m_pXhairPreviewCaption = new Label( this, "XhairPreviewCaption", EXTRA_STR_XH_PREVIEW );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_XH_PREVIEW, m_wszXhairPreview, sizeof( m_wszXhairPreview ) );
	m_pXhairBgCaption = new Label( this, "XhairBgCaption", EXTRA_STR_XH_BG );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_XH_BG, m_wszXhairBg, sizeof( m_wszXhairBg ) );
	m_pXhairBg = new CLabeledCommandComboBox( this, "XhairBg" );
	InitBackgroundCombo();

	m_pXhairColorCaption = new Label( this, "XhairColorCaption", EXTRA_STR_XH_COLOR );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_XH_COLOR, m_wszXhairColor, sizeof( m_wszXhairColor ) );
	m_pXhairColor = new CLabeledCommandComboBox( this, "XhairColor" );
	InitCombo( m_pXhairColor, "cl_crosshaircolor", s_XhairColorNames, ARRAYSIZE( s_XhairColorNames ) );

	m_pXhairModeCaption = new Label( this, "XhairModeCaption", EXTRA_STR_XH_MODE );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_XH_MODE, m_wszXhairMode, sizeof( m_wszXhairMode ) );
	m_pXhairMode = new CLabeledCommandComboBox( this, "XhairMode" );
	InitCombo( m_pXhairMode, "cl_dynamiccrosshair", s_XhairModeNames, ARRAYSIZE( s_XhairModeNames ) );

	m_pHudHeader = new Label( this, "HudHeader", EXTRA_STR_HUD );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_HUD, m_wszHudHeader, sizeof( m_wszHudHeader ) );
	COMPILE_TIME_ASSERT( ARRAYSIZE( s_HudChecks ) == NUM_HUD_CHECKS );
	for ( int i = 0; i < NUM_HUD_CHECKS; i++ )
	{
		char name[32];
		Q_snprintf( name, sizeof( name ), "HudCheck%d", i );
		m_pHudCheck[i] = new CCvarToggleCheckButton( this, name, s_HudChecks[i].caption, s_HudChecks[i].cvar );
		g_pVGuiLocalize->ConvertANSIToUnicode( s_HudChecks[i].caption, m_wszHudCheck[i], sizeof( m_wszHudCheck[i] ) );
	}

	// MOTD: cl_disablehtmlmotd lives in client.dll, the check box shows its inverse
	m_pMotdHeader = new Label( this, "MotdHeader", EXTRA_STR_MOTD );
	m_pMotdHTML = new CheckButton( this, "MotdHTML", EXTRA_STR_MOTD_HTML );
	m_bMotdHTMLStart = false;
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_MOTD, m_wszMotdHeader, sizeof( m_wszMotdHeader ) );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_MOTD_HTML, m_wszMotdHTML, sizeof( m_wszMotdHTML ) );

	m_pScoreboardHeader = new Label( this, "ScoreboardHeader", EXTRA_STR_SB );
	m_pShowClientMod = new CCvarToggleCheckButton( this, "ShowClientMod", EXTRA_STR_CM, "cl_scoreboard_show_clientmod" );

	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_SB, m_wszScoreboardHeader, sizeof( m_wszScoreboardHeader ) );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_CM, m_wszShowClientMod, sizeof( m_wszShowClientMod ) );

	// Performance: client-only multithreading (doesn't affect the server / netcode)
	m_pPerfHeader = new Label( this, "PerfHeader", EXTRA_STR_PERF );
	m_pSmokeV34 = new CCvarToggleCheckButton( this, "SmokeV34", EXTRA_STR_SMOKE, "cl_smoke_v34" );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_SMOKE, m_wszSmokeV34, sizeof( m_wszSmokeV34 ) );
	m_pThreaded = new CheckButton( this, "Threaded", EXTRA_STR_THREADED );
	m_bThreadedStart = false;
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_PERF, m_wszPerfHeader, sizeof( m_wszPerfHeader ) );
	g_pVGuiLocalize->ConvertANSIToUnicode( EXTRA_STR_THREADED, m_wszThreaded, sizeof( m_wszThreaded ) );

	// Vertical scrollbar, shown only if the content doesn't fit into the page
	m_pScrollBar = new ScrollBar( this, "ExtraScrollBar", true );
	m_pScrollBar->SetVisible( false );
	m_pScrollBar->AddActionSignalTarget( this );
	m_iContentTall = 0;

	UpdateValueLabels();
	UpdateCrosshairControls();
}

COptionsSubExtra::~COptionsSubExtra()
{
}

void COptionsSubExtra::InitCombo( CLabeledCommandComboBox *pCombo, const char *pszCvar, const char **ppszNames, int nItems )
{
	pCombo->SetNumberOfEditLines( nItems );
	pCombo->SetEditable( false );
	for ( int i = 0; i < nItems; i++ )
	{
		char cmd[64];
		Q_snprintf( cmd, sizeof( cmd ), "%s %d", pszCvar, i );
		pCombo->AddItem( ppszNames[i], cmd );
	}

	ConVarRef var( pszCvar, true );
	int value = var.IsValid() ? var.GetInt() : 0;
	pCombo->SetInitialItem( clamp( value, 0, nItems - 1 ) );
	pCombo->AddActionSignalTarget( this );
}

void COptionsSubExtra::UpdateCrosshairControls()
{
	// R, G, B only matter for the custom color
	bool bCustom = m_pXhairColor->GetActiveCommandIndex() == XHAIR_COLOR_CUSTOM;
	for ( int i = SLIDER_XH_R; i <= SLIDER_XH_B; i++ )
	{
		m_pSlider[i]->SetEnabled( bCustom );
		m_pSliderCaption[i]->SetEnabled( bCustom );
		m_pSliderValue[i]->SetEnabled( bCustom );
	}

	// outline thickness only with the outline
	bool bOutline = m_pXhairCheck[CHECK_XH_OUTLINE]->IsSelected();
	m_pSlider[SLIDER_XH_OUTLINE]->SetEnabled( bOutline );
	m_pSliderCaption[SLIDER_XH_OUTLINE]->SetEnabled( bOutline );
	m_pSliderValue[SLIDER_XH_OUTLINE]->SetEnabled( bOutline );

	m_pXhairPreview->Repaint();
}

void COptionsSubExtra::ApplySchemeSettings( IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );

	// CCvarSlider (vgui::Slider) draws its min/max captions with this font
	m_hTickFont = pScheme->GetFont( "DefaultVerySmall", IsProportional() );
	InvalidateLayout();
}

int COptionsSubExtra::LayoutCheckButton( CheckButton *pCheck, const wchar_t *text, int x, int y, int wide )
{
	// width of the check box image + its inset + gap before the text
	int boxWide = 20, boxTall = 16;
	IImage *pBox = pCheck->GetImageAtIndex( 0 );
	if ( pBox )
	{
		pBox->GetContentSize( boxWide, boxTall );
		boxWide += 6 /* CheckButton::CHECK_INSET */ + 6;
	}

	int textTall = ExtraApplyWrapped( pCheck, text, wide - boxWide - 6 );

	// A CheckButton is a Label with two images (box + text). For such labels
	// Label::PerformLayout() never resizes the TextImage to its content, so
	// after wrapping it stayed one line tall: the text block was centered as
	// a single line and the 2nd line was clipped at the bottom of the button.
	// Resize the TextImage to the wrapped text explicitly.
	int imageTall = 0;
	TextImage *pTextImage = pCheck->GetTextImage();
	if ( pTextImage )
	{
		int imageWide = 0;
		pTextImage->ResizeImageToContent();
		pTextImage->GetSize( imageWide, imageTall );
	}

	int tall = MAX( MAX( textTall, imageTall ), boxTall ) + 8;
	pCheck->SetBounds( x, y, wide, tall );
	pCheck->InvalidateLayout();
	return tall;
}

int COptionsSubExtra::LayoutSlider( int i, const SliderLayout_t &l, int x, int y, int yOffset, int wide )
{
	if ( l.bInline )
	{
		int capTall = ExtraApplyWrapped( m_pSliderCaption[i], m_wszSliderCaption[i], l.captionWide - 6 ) + 2;
		int capY = MAX( 0, l.trackCenter - capTall / 2 );
		int sx = x + l.captionWide;
		m_pSliderCaption[i]->SetBounds( x, y + capY - yOffset, l.captionWide, capTall );
		m_pSlider[i]->SetBounds( sx, y - yOffset, l.inlineSliderWide, l.sliderTall );
		m_pSliderValue[i]->SetBounds( sx + l.inlineSliderWide + l.valueGap, y + MAX( 0, l.trackCenter - ( l.fontTall + 2 ) / 2 ) - yOffset, l.valueWide, l.fontTall + 2 );
		return MAX( l.sliderTall, capY + capTall ) + l.rowGap;
	}

	int capTall = ExtraApplyWrapped( m_pSliderCaption[i], m_wszSliderCaption[i], wide ) + 2;
	m_pSliderCaption[i]->SetBounds( x, y - yOffset, wide, capTall );
	int sw = MAX( 40, wide - l.valueGap - l.valueWide );
	m_pSlider[i]->SetBounds( x, y + capTall - yOffset, sw, l.sliderTall );
	m_pSliderValue[i]->SetBounds( x + sw + l.valueGap, y + capTall + MAX( 0, l.trackCenter - ( l.fontTall + 2 ) / 2 ) - yOffset, l.valueWide, l.fontTall + 2 );
	return capTall + l.sliderTall + l.rowGap;
}

int COptionsSubExtra::LayoutCombo( Label *pCaption, const wchar_t *caption, CLabeledCommandComboBox *pCombo, const SliderLayout_t &l, int x, int y, int yOffset, int wide )
{
	const int comboTall = l.fontTall + 10;
	if ( l.bInline )
	{
		int capTall = ExtraApplyWrapped( pCaption, caption, l.captionWide - 6 ) + 2;
		int rowTall = MAX( comboTall, capTall );
		pCaption->SetBounds( x, y + ( rowTall - capTall ) / 2 - yOffset, l.captionWide, capTall );
		pCombo->SetBounds( x + l.captionWide, y + ( rowTall - comboTall ) / 2 - yOffset, wide - l.captionWide, comboTall );
		return rowTall + l.rowGap;
	}

	int capTall = ExtraApplyWrapped( pCaption, caption, wide ) + 2;
	pCaption->SetBounds( x, y - yOffset, wide, capTall );
	pCombo->SetBounds( x, y + capTall - yOffset, wide, comboTall );
	return capTall + comboTall + l.rowGap;
}

int COptionsSubExtra::LayoutContent( int x, int yOffset, int wide )
{
	const int fontTall = ExtraFontTall( m_pRadarHeader->GetFont() );
	const int sectionGap = MAX( 10, fontTall );
	const int rowGap = MAX( 4, fontTall / 3 );

	// Slider: track at y=8, nob 8px, ticks + 4px, then min/max captions
	int trackY = IsProportional() ? scheme()->GetProportionalScaledValue( 8 ) : 8;
	const int sliderTall = MAX( 24, trackY + 8 + 4 + ExtraFontTall( m_hTickFont, 10 ) + 2 );
	const int trackCenter = trackY + 2;

	// Width of the value column: widest possible value text
	HFont valueFont = m_pSliderValue[0]->GetFont();
	int valueWide = 0;
	for ( int i = 0; i < NUM_SLIDERS; i++ )
	{
		char buf[32];
		wchar_t wbuf[32];
		Q_snprintf( buf, sizeof( buf ), s_Sliders[i].fmt, s_Sliders[i].flMax );
		g_pVGuiLocalize->ConvertANSIToUnicode( buf, wbuf, sizeof( wbuf ) );
		valueWide = MAX( valueWide, ExtraTextWide( valueFont, wbuf ) );
		Q_snprintf( buf, sizeof( buf ), s_Sliders[i].fmt, s_Sliders[i].flMin );
		g_pVGuiLocalize->ConvertANSIToUnicode( buf, wbuf, sizeof( wbuf ) );
		valueWide = MAX( valueWide, ExtraTextWide( valueFont, wbuf ) );
	}
	valueWide = MAX( valueWide + 8, 32 );
	const int valueGap = 8;

	// Caption and slider in one row if all captions fit into ~45% of the width,
	// otherwise caption above the slider (wrapped to the full width).
	int captionWide = wide * 45 / 100;
	int inlineSliderWide = wide - captionWide - valueGap - valueWide - 8;
	bool bInline = inlineSliderWide >= 100;
	for ( int i = 0; bInline && i < NUM_SLIDERS; i++ )
	{
		if ( ExtraTextWide( m_pSliderCaption[i]->GetFont(), m_wszSliderCaption[i] ) > captionWide - 6 )
			bInline = false;
	}

	int y = MAX( 8, fontTall / 2 );

	// --- Radar ---
	int h = ExtraApplyWrapped( m_pRadarHeader, m_wszRadarHeader, wide );
	m_pRadarHeader->SetBounds( x, y - yOffset, wide, h + 2 );
	y += h + 2 + rowGap;

	y += LayoutCheckButton( m_pRadarLocked, m_wszRadarLocked, x, y - yOffset, wide ) + rowGap;

	SliderLayout_t sl;
	sl.bInline = bInline;
	sl.captionWide = captionWide;
	sl.inlineSliderWide = inlineSliderWide;
	sl.sliderTall = sliderTall;
	sl.trackCenter = trackCenter;
	sl.valueWide = valueWide;
	sl.valueGap = valueGap;
	sl.fontTall = fontTall;
	sl.rowGap = rowGap;

	for ( int i = 0; i < NUM_RADAR_SLIDERS; i++ )
		y += LayoutSlider( i, sl, x, y, yOffset, wide );

	// --- Crosshair ---
	y += sectionGap - rowGap;
	h = ExtraApplyWrapped( m_pXhairHeader, m_wszXhairHeader, wide );
	m_pXhairHeader->SetBounds( x, y - yOffset, wide, h + 2 );
	y += h + 2 + rowGap;

	{
		// real-size preview: big enough for the largest settings on this screen
		int screenWide, screenTall;
		surface()->GetScreenSize( screenWide, screenTall );
		int previewTall = MAX( 96, MIN( screenTall / 6, 200 ) );
		m_pXhairPreview->SetBounds( x, y - yOffset, wide, previewTall );
		y += previewTall + 2;
		h = ExtraApplyWrapped( m_pXhairPreviewCaption, m_wszXhairPreview, wide );
		m_pXhairPreviewCaption->SetBounds( x, y - yOffset, wide, h + 2 );
		y += h + 2 + rowGap;

	}

	y += LayoutCombo( m_pXhairBgCaption, m_wszXhairBg, m_pXhairBg, sl, x, y, yOffset, wide );
	y += LayoutCombo( m_pXhairColorCaption, m_wszXhairColor, m_pXhairColor, sl, x, y, yOffset, wide );
	y += LayoutCombo( m_pXhairModeCaption, m_wszXhairMode, m_pXhairMode, sl, x, y, yOffset, wide );

	for ( int i = 0; i < NUM_XHAIR_CHECKS; i++ )
		y += LayoutCheckButton( m_pXhairCheck[i], m_wszXhairCheck[i], x, y - yOffset, wide );
	y += rowGap;

	for ( int i = NUM_RADAR_SLIDERS; i < NUM_SLIDERS; i++ )
		y += LayoutSlider( i, sl, x, y, yOffset, wide );

	// --- HUD ---
	y += sectionGap - rowGap;
	h = ExtraApplyWrapped( m_pHudHeader, m_wszHudHeader, wide );
	m_pHudHeader->SetBounds( x, y - yOffset, wide, h + 2 );
	y += h + 2 + rowGap;

	for ( int i = 0; i < NUM_HUD_CHECKS; i++ )
		y += LayoutCheckButton( m_pHudCheck[i], m_wszHudCheck[i], x, y - yOffset, wide );

	// --- MOTD ---
	y += sectionGap;
	h = ExtraApplyWrapped( m_pMotdHeader, m_wszMotdHeader, wide );
	m_pMotdHeader->SetBounds( x, y - yOffset, wide, h + 2 );
	y += h + 2 + rowGap;

	y += LayoutCheckButton( m_pMotdHTML, m_wszMotdHTML, x, y - yOffset, wide );

	// --- Scoreboard ---
	y += sectionGap;
	h = ExtraApplyWrapped( m_pScoreboardHeader, m_wszScoreboardHeader, wide );
	m_pScoreboardHeader->SetBounds( x, y - yOffset, wide, h + 2 );
	y += h + 2 + rowGap;

	y += LayoutCheckButton( m_pShowClientMod, m_wszShowClientMod, x, y - yOffset, wide );

	// --- Performance ---
	y += sectionGap;
	h = ExtraApplyWrapped( m_pPerfHeader, m_wszPerfHeader, wide );
	m_pPerfHeader->SetBounds( x, y - yOffset, wide, h + 2 );
	y += h + 2 + rowGap;

	y += LayoutCheckButton( m_pThreaded, m_wszThreaded, x, y - yOffset, wide );
	y += LayoutCheckButton( m_pSmokeV34, m_wszSmokeV34, x, y - yOffset, wide );

	// bottom padding: keeps the last (wrapped) line fully visible when scrolled down
	y += MAX( 12, fontTall );
	return y;
}

void COptionsSubExtra::PerformLayout()
{
	BaseClass::PerformLayout();

	int wide, tall;
	GetSize( wide, tall );
	if ( wide <= 0 || tall <= 0 )
		return;

	const int margin = MIN( MAX( wide / 24, 8 ), 24 );
	const int scrollWide = IsProportional() ? scheme()->GetProportionalScaledValue( 18 ) : 18;

	// First try without a scrollbar
	int contentWide = wide - margin * 2;
	m_iContentTall = LayoutContent( margin, 0, contentWide );

	if ( m_iContentTall <= tall )
	{
		if ( m_pScrollBar->IsVisible() )
		{
			m_pScrollBar->SetValue( 0 );
			m_pScrollBar->SetVisible( false );
		}
		return;
	}

	// Content doesn't fit: reserve space for the scrollbar and lay out again
	contentWide = wide - margin * 2 - scrollWide;
	m_iContentTall = LayoutContent( margin, 0, contentWide );

	m_pScrollBar->SetVisible( true );
	m_pScrollBar->SetEnabled( true );
	m_pScrollBar->SetBounds( wide - scrollWide - 2, 2, scrollWide, tall - 4 );
	m_pScrollBar->SetRange( 0, m_iContentTall );
	m_pScrollBar->SetRangeWindow( tall );
	m_pScrollBar->SetButtonPressedScrollValue( MAX( 16, ExtraFontTall( m_pRadarHeader->GetFont() ) * 2 ) );
	m_pScrollBar->InvalidateLayout();

	int offset = m_pScrollBar->GetValue();
	if ( offset > 0 )
		LayoutContent( margin, offset, contentWide );
}

void COptionsSubExtra::OnScrollBarMoved( int position )
{
	InvalidateLayout();
	Repaint();
}

void COptionsSubExtra::OnMouseWheeled( int delta )
{
	if ( m_pScrollBar->IsVisible() )
	{
		int step = MAX( 16, ExtraFontTall( m_pRadarHeader->GetFont() ) * 2 );
		m_pScrollBar->SetValue( m_pScrollBar->GetValue() - delta * step );
		return;
	}
	BaseClass::OnMouseWheeled( delta );
}

void COptionsSubExtra::UpdateValueLabels()
{
	for ( int i = 0; i < NUM_SLIDERS; i++ )
	{
		char buf[32];
		Q_snprintf( buf, sizeof( buf ), s_Sliders[i].fmt, m_pSlider[i]->GetSliderValue() );
		m_pSliderValue[i]->SetText( buf );
	}
}

// Backgrounds for the crosshair preview: resource/crosshair_bg/*.jpg (shots of maps shipped
// with the client, or the player's own), plus plain dark and light halves. The choice is
// cl_crosshair_preview_bg (client), the file name without .jpg; "" for the plain one.
void COptionsSubExtra::InitBackgroundCombo()
{
	m_BgNames.RemoveAll();
	m_BgNames.AddToTail( "" );
	FileFindHandle_t hFind;
	for ( const char *pszFile = g_pFullFileSystem->FindFirstEx( CROSSHAIR_BG_DIR "/*.jpg", "GAME", &hFind );
		pszFile; pszFile = g_pFullFileSystem->FindNext( hFind ) )
	{
		char szName[64];
		V_FileBase( pszFile, szName, sizeof( szName ) );
		if ( !szName[0] || strchr( szName, ' ' ) || strchr( szName, '"' ) || strchr( szName, ';' ) )
			continue;
		bool bDup = false;
		for ( int i = 0; i < m_BgNames.Count() && !bDup; i++ )
			bDup = !Q_stricmp( m_BgNames[i], szName );
		if ( !bDup )
			m_BgNames.AddToTail( szName );
	}
	g_pFullFileSystem->FindClose( hFind );

	m_pXhairBg->SetNumberOfEditLines( MIN( m_BgNames.Count(), 10 ) );
	m_pXhairBg->SetEditable( false );
	for ( int i = 0; i < m_BgNames.Count(); i++ )
	{
		char cmd[128];
		Q_snprintf( cmd, sizeof( cmd ), "cl_crosshair_preview_bg \"%s\"", m_BgNames[i].Get() );
		m_pXhairBg->AddItem( i ? m_BgNames[i].Get() : EXTRA_STR_XH_BG_PLAIN, cmd );
	}
}

const char *COptionsSubExtra::GetCrosshairBackground()
{
	int i = m_pXhairBg->GetActiveCommandIndex();
	return ( i > 0 && i < m_BgNames.Count() ) ? m_BgNames[i].Get() : "";
}

void COptionsSubExtra::OnResetData()
{
	m_pRadarLocked->Reset();
	for ( int i = 0; i < NUM_SLIDERS; i++ )
		m_pSlider[i]->Reset();
	for ( int i = 0; i < NUM_XHAIR_CHECKS; i++ )
		m_pXhairCheck[i]->Reset();
	{
		ConVarRef cl_crosshaircolor( "cl_crosshaircolor", true );
		m_pXhairColor->SetInitialItem( clamp( cl_crosshaircolor.IsValid() ? cl_crosshaircolor.GetInt() : 0, 0, m_pXhairColor->GetCommandCount() - 1 ) );
		ConVarRef cl_dynamiccrosshair( "cl_dynamiccrosshair", true );
		m_pXhairMode->SetInitialItem( clamp( cl_dynamiccrosshair.IsValid() ? cl_dynamiccrosshair.GetInt() : 1, 0, m_pXhairMode->GetCommandCount() - 1 ) );
		ConVarRef cl_crosshair_preview_bg( "cl_crosshair_preview_bg", true );
		const char *pszBg = cl_crosshair_preview_bg.IsValid() ? cl_crosshair_preview_bg.GetString() : "";
		int iBg = 0;
		for ( int i = 1; i < m_BgNames.Count(); i++ )
		{
			if ( !Q_stricmp( m_BgNames[i], pszBg ) )
				iBg = i;
		}
		m_pXhairBg->SetInitialItem( iBg );
	}
	for ( int i = 0; i < NUM_HUD_CHECKS; i++ )
		m_pHudCheck[i]->Reset();
	m_pShowClientMod->Reset();
	m_pSmokeV34->Reset();

	ConVarRef cl_threaded_bone_setup( "cl_threaded_bone_setup", true );
	ConVarRef r_threaded_renderables( "r_threaded_renderables", true );
	m_bThreadedStart = cl_threaded_bone_setup.IsValid() && cl_threaded_bone_setup.GetBool() &&
					   r_threaded_renderables.IsValid() && r_threaded_renderables.GetBool();
	m_pThreaded->SetSelected( m_bThreadedStart );

	ConVarRef cl_disablehtmlmotd( "cl_disablehtmlmotd", true );
	m_bMotdHTMLStart = cl_disablehtmlmotd.IsValid() && !cl_disablehtmlmotd.GetBool();
	m_pMotdHTML->SetSelected( m_bMotdHTMLStart );
	UpdateValueLabels();
	UpdateCrosshairControls();
}

void COptionsSubExtra::OnApplyChanges()
{
	m_pRadarLocked->ApplyChanges();
	for ( int i = 0; i < NUM_SLIDERS; i++ )
		m_pSlider[i]->ApplyChanges();
	for ( int i = 0; i < NUM_XHAIR_CHECKS; i++ )
		m_pXhairCheck[i]->ApplyChanges();
	m_pXhairColor->ApplyChanges();
	m_pXhairMode->ApplyChanges();
	m_pXhairBg->ApplyChanges();
	for ( int i = 0; i < NUM_HUD_CHECKS; i++ )
		m_pHudCheck[i]->ApplyChanges();
	m_pShowClientMod->ApplyChanges();
	m_pSmokeV34->ApplyChanges();

	bool bThreaded = m_pThreaded->IsSelected();
	if ( bThreaded != m_bThreadedStart )
	{
		ConVarRef cl_threaded_bone_setup( "cl_threaded_bone_setup", true );
		ConVarRef r_threaded_renderables( "r_threaded_renderables", true );
		if ( cl_threaded_bone_setup.IsValid() )
			cl_threaded_bone_setup.SetValue( bThreaded ? 1 : 0 );
		if ( r_threaded_renderables.IsValid() )
			r_threaded_renderables.SetValue( bThreaded ? 1 : 0 );
		m_bThreadedStart = bThreaded;
	}

	bool bMotdHTML = m_pMotdHTML->IsSelected();
	if ( bMotdHTML != m_bMotdHTMLStart )
	{
		ConVarRef cl_disablehtmlmotd( "cl_disablehtmlmotd", true );
		if ( cl_disablehtmlmotd.IsValid() )
			cl_disablehtmlmotd.SetValue( bMotdHTML ? 0 : 1 );
		m_bMotdHTMLStart = bMotdHTML;
	}
}

void COptionsSubExtra::OnControlModified( Panel *panel )
{
	PostActionSignal( new KeyValues( "ApplyButtonEnable" ) );
	UpdateValueLabels();
	UpdateCrosshairControls();
}
