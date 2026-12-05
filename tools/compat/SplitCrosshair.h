// Where each player's crosshair goes. Filled in by SplitView.h, which knows the layout.
#pragma once

struct SplitCrosshair
{
	LTVector2 vPlayer1, vPlayer2;
	float fSpread2;
	bool bShowPlayer2;
};

// False while there is one full-screen view.
bool SplitGetCrosshair(SplitCrosshair& out);

// Health and down/revive bars in each view, drawn with the crosshairs (SplitView.h).
void SplitDrawStatus();
