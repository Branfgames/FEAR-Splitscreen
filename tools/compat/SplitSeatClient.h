// Client half of player 2: interface used by the rest of the client.
#pragma once

namespace SplitSeats
{
	void OnMessage(ILTMessage_Read* pMsg);
	void Update();
	void OnExitWorld();

	bool IsActive();
	bool WantsView();			// false during scripted rides and scenes: one full-screen view
	bool GetView(LTRigidTransform& tView);		// player 2's eye
	void ShowViewModel(bool bShow);				// their hands and gun, in their view only
	float ViewZoom();
	bool GetCrosshair(float& fSpread);
	bool OnModelKey(HOBJECT hObj, ANIMTRACKERID nTracker, ArgList* pArgs);
	void ShowOwnModel(bool bShow);				// player 2 doesn't see their own model
	void ShowOwnBody(bool bShow);				// ...except their headless body during a kick, in their view

	// For lifts and doors: appends player 2's collision body to the list of pushed objects.
	uint32 AddPushObjects(HOBJECT* pList, uint32 nCount);

	struct Status
	{
		float fHealth, fArmor;		// 0..1 of the maximum
		int nMedkits;
		bool bDowned;
		float fBleed;				// 0..1 of the time left before getting up beside the partner
		float fRevive;				// 0..1 of the hold, while the partner holds Use
		bool bP1Downed;				// the same for player 1, revived by player 2
		float fP1Bleed, fP1Revive;
	};
	bool GetStatus(Status& st);
	bool PartnerNeedsRevive();		// player 1's Use is the revive, not a reload
	void RenderHUD();				// player 2's HUD, into their view while it is the render target
	void HUDScaleChanged();			// the HUD's layout changed to one view, or back
	bool TestShotTarget(LTVector& vAt);	// test runs (+SplitBot 28): the enemy both players face
}
