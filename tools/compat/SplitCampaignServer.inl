// Campaign scripting that assumes one player (milestone 5). Included by SplitSeatServer.inl.

// A level script teleported player 1 (CPlayerObj::HandleTeleport): player 2 comes along, beside them.
// Down, player 2 stays where they lie; the bleed-out puts them beside player 1 anyway.
void CPlayerObj::SplitFollowTeleport(const char* pszHow)
{
	if (m_nSplitSeat || IsMultiplayerGameServer() || !GetClient())
		return;
	CPlayerObj* pSeat = FindSplitSeat();
	if (!pSeat || pSeat->m_bSplitDowned || pSeat->GetPlayerState() != ePlayerState_Alive)
		return;
	pSeat->PlaceSplitSeat(*this);
	LTVector vP1, vSeat;
	g_pLTServer->GetObjectPos(m_hObject, &vP1);
	g_pLTServer->GetObjectPos(pSeat->m_hObject, &vSeat);
	SplitServerLog("seat2 follows player 1's teleport (%s) to %.0f,%.0f,%.0f, now %.0f units apart\n", pszHow,
		vP1.x, vP1.y, vP1.z, vP1.Dist(vSeat));
}
