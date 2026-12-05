// The HUD's idea of the screen while it is split: one view's size and scale (patch_hud.py).
// CInterfaceResMgr answers with these inside CHUDMgr (and player 2's HUD) only, so menus and
// everything else keep the real screen.
#pragma once

struct SplitHUDScale
{
	bool bActive;		// the screen is split: HUD layout is for one view
	bool bInScope;		// inside the HUD's update, layout or drawing
	LTVector2 vScale;
	uint32 nWidth, nHeight;
};

extern SplitHUDScale g_SplitHUD;

struct SplitHUDScope
{
	bool bWas;
	SplitHUDScope() : bWas(g_SplitHUD.bInScope) { g_SplitHUD.bInScope = g_SplitHUD.bActive; }
	~SplitHUDScope() { g_SplitHUD.bInScope = bWas; }
};
