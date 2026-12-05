// Subtitle size for couch play (Options > Display > Subtitle size, console SplitSubtitleSize).
// Stock subtitles use the layout's TextSize in pixels at every resolution, unlike other HUD text,
// which scales with the screen: small at 1080p and smaller still next to a half-screen view.
//   0 Normal       the stock size
//   1 Large        scaled like the 640x480 layout, from the real screen height (default)
//   2 Extra large  1.4 times Large
// Included by HUDSubtitles.cpp (patch_hud.py).
#pragma once

inline uint32 SplitSubtitleHeight(uint32 nBase)
{
	const int nSize = GetConsoleInt("SplitSubtitleSize", 1);
	if (nSize <= 0 || !nBase)
		return nBase;
	// The real screen, not the view the HUD is being laid out for.
	const bool bWas = g_SplitHUD.bInScope;
	g_SplitHUD.bInScope = false;
	const float fScreenH = (float)g_pInterfaceResMgr->GetScreenHeight();
	g_SplitHUD.bInScope = bWas;
	float f = fScreenH / 480.0f;
	if (nSize >= 2)
		f *= 1.4f;
	const uint32 nWant = (uint32)((float)nBase * f + 0.5f);
	return nWant > nBase ? nWant : nBase;
}

// The box stays at the stock position and rises only as far as it must to stay inside the view the
// HUD is laid out for (player 1's half while split): the text sits at the top of the box, so rising
// by the whole extra height lifted a single line far above the stock spot, into the objective text.
inline uint32 SplitSubtitleRise(uint32 nFontHeight, uint32 nLines, uint32 nTop)
{
	const uint32 nBox = 2 + nLines * nFontHeight;
	const uint32 nLimit = (uint32)((float)g_pInterfaceResMgr->GetScreenHeight() * 0.98f);
	const uint32 nRise = nTop + nBox > nLimit ? nTop + nBox - nLimit : 0;
	return nRise < nTop ? nRise : nTop;
}
