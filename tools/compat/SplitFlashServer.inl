// Player 2's flashlight, server half. Included by SplitSeatServer.inl.
//
// The light itself is client-side, as player 1's is (Flashlight, SplitFlash.inl). The server only
// keeps what CCharacter::CreateFlashLight/DestroyFlashLight keep for AI: the "flashlight beam
// visible" stimulus, moved along player 2's view by CCharacter::UpdateFlashLight. Unlike the stock
// calls, no third-person flashlight effect is sent: player 2's first-person light is already in
// both views (lights belong to the world, not to a view).

void CPlayerObj::SplitSetFlashlight(bool bOn)
{
	if (bOn && !IsAlive())
		return;
	if (bOn && m_eFlashlightStimID == kStimID_Unset)
	{
		StimulusRecordCreateStruct scs(kStim_FlashlightBeamVisible, GetAlignment(), LTVector(0.f, 0.f, 0.f), m_hObject);
		m_eFlashlightStimID = g_pAIStimulusMgr->RegisterStimulus(scs);
		UpdateFlashLight();
		SplitServerLog("seat2 flashlight on\n");
	}
	else if (!bOn && m_eFlashlightStimID != kStimID_Unset)
	{
		g_pAIStimulusMgr->RemoveStimulus(m_eFlashlightStimID);
		m_eFlashlightStimID = kStimID_Unset;
		m_fNextFlashlightBeamPosUpdateTime = 0.f;
		SplitServerLog("seat2 flashlight off\n");
	}
}

// Every seat update: the beam follows player 2's view, and goes out when player 2 goes down.
void CPlayerObj::UpdateSplitFlashlight()
{
	if (m_eFlashlightStimID == kStimID_Unset)
		return;
	if (!IsAlive())
		SplitSetFlashlight(false);
	else
		UpdateFlashLight();
}
