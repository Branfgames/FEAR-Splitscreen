// Slow-mo for both players. Included by SplitSeatServer.inl.
//
// Owner's choice: each player has their own meter, either one starts slow-mo for everyone, and only
// the one who started it spends their meter (the other one's keeps recharging). Stock single player
// spends every player's meter, as there was only ever one player. Slow-mo itself stays the stock
// one: CGameServerShell::EnterSlowMo/ExitSlowMo, the record, the timer and the transitions.

LTObjRef g_hSplitSlowMoOwner;		// who started the slow-mo in progress (read by CPlayerObj::EnterSlowMo)

// Player 1's MID_SLOWMO start (HandlePlayerSlowMoMsg). False refuses it.
bool CPlayerObj::SplitSlowMoMayStart()
{
	if (m_bSplitDowned || g_pGameServerShell->IsInSlowMo())
		return false;
	g_hSplitSlowMoOwner = m_hObject;
	return true;
}

// Player 1's MID_SLOWMO end: only the slow-mo they started.
bool CPlayerObj::SplitSlowMoMayEnd() const
{
	return !g_hSplitSlowMoOwner || g_hSplitSlowMoOwner == m_hObject;
}

// Player 2's RB, as player 1's (CPlayerMgr::OnCommandOn and HandlePlayerSlowMoMsg): start slow-mo on
// player 2's meter, or end the slow-mo player 2 started.
void CPlayerObj::HandleSplitSlowMo(CPlayerObj& player1)
{
	if (!GameModeMgr::Instance().m_grbUseSlowMo || !IsAlive() || g_pGameServerShell->IsPaused())
		return;
	const float fCharge = m_Inventory.GetSlowMoCharge();
	if (g_pGameServerShell->IsInSlowMo())
	{
		if (g_hSplitSlowMoOwner == m_hObject && m_Inventory.IsSlowMoPlayerControlled())
		{
			SplitServerLog("seat2 slowmo off charge=%.2f\n", fCharge);
			g_pGameServerShell->ExitSlowMo(true, fCharge);
		}
		else
			SplitServerLog("seat2 slowmo: not theirs to end\n");
		return;
	}
	const float fMin = GETCATRECORDATTRIB(SlowMo, m_Inventory.GetSlowMoRecord(), MinimumPeriod);
	if (player1.InStoryMode() || fCharge < fMin)
	{
		SplitServerLog("seat2 slowmo refused charge=%.2f min=%.2f\n", fCharge, fMin);
		return;
	}
	g_hSplitSlowMoOwner = m_hObject;
	if (!g_pGameServerShell->EnterSlowMo(m_Inventory.GetSlowMoRecord(), fCharge, player1.GetClient(),
			kTransition | kPlayerControlled | kUsePlayerTimeScale))
	{
		g_hSplitSlowMoOwner = NULL;
		return;
	}
	SplitServerLog("seat2 slowmo on charge=%.2f\n", fCharge);
}

// Going down ends the slow-mo this player started.
void CPlayerObj::SplitEndOwnSlowMo()
{
	if (g_pGameServerShell->IsInSlowMo() && g_hSplitSlowMoOwner == m_hObject && m_Inventory.IsSlowMoPlayerControlled())
	{
		SplitServerLog("%s down: slowmo off\n", IsSplitSeat() ? "seat2" : "player1");
		g_pGameServerShell->ExitSlowMo(true, m_Inventory.GetSlowMoCharge());
	}
}

// The seat is new on each level: it starts with player 1's meter (boosters are shared).
void CPlayerObj::SplitCopySlowMo(CPlayerObj& player1)
{
	m_Inventory.SplitSetSlowMoMax(LTMAX(m_Inventory.GetSlowMoMaxCharge(), player1.m_Inventory.GetSlowMoMaxCharge()));
	m_Inventory.SetSlowMoCharge(LTMIN(player1.m_Inventory.GetSlowMoCharge(), m_Inventory.GetSlowMoMaxCharge()));
}

// Player 2's meter for their HUD.
void CPlayerObj::WriteSplitSlowMo(ILTMessage_Write* pMsg)
{
	pMsg->Writefloat(m_Inventory.GetSlowMoCharge());
	pMsg->Writefloat(m_Inventory.GetSlowMoMaxCharge());
	pMsg->Writefloat(GETCATRECORDATTRIB(SlowMo, m_Inventory.GetSlowMoRecord(), MinimumPeriod));
	pMsg->Writefloat(m_Inventory.GetSlowMoRechargeRate());
	pMsg->Writebool(g_pGameServerShell->IsInSlowMo() && g_hSplitSlowMoOwner == m_hObject);
}

// Test runs: both meters and who owns the slow-mo, every half second.
void CPlayerObj::SplitLogSlowMo(CPlayerObj& player1)
{
	static int s_nLog = -1;
	if (s_nLog < 0)
	{
		char szLog[MAX_PATH];
		s_nLog = SplitTestEnv("FEAR_SPLIT_LOG", szLog, MAX_PATH) ? 1 : 0;
	}
	static double s_fNext = 0.0;
	const double fNow = RealTimeTimer::Instance().GetTimerAccumulatedS();
	if (!s_nLog || fNow < s_fNext)
		return;
	s_fNext = fNow + 0.5;
	const char* pszOwner = !g_hSplitSlowMoOwner ? "none" : g_hSplitSlowMoOwner == m_hObject ? "seat2" :
		g_hSplitSlowMoOwner == player1.m_hObject ? "player1" : "other";
	SplitServerLog("slowmo in=%d owner=%s p1=%.2f/%.2f p2=%.2f/%.2f\n", g_pGameServerShell->IsInSlowMo() ? 1 : 0, pszOwner,
		player1.m_Inventory.GetSlowMoCharge(), player1.m_Inventory.GetSlowMoMaxCharge(),
		m_Inventory.GetSlowMoCharge(), m_Inventory.GetSlowMoMaxCharge());
}
