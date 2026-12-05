// Player 2 on ladders (milestone 5). Included inside namespace SplitSeats by SplitSeatClient.inl.
//
// The same steps as player 1's LadderMgr::Update, played on player 2's body (its Player_Main tree has
// the ladder animations): get on, a left or right step up per push, hold, slide down, get off at the
// top or bottom. Player 2 moves by each animation's movement encoding, as CMoveMgr moves player 1 on
// a ladder; an animation without encoded movement falls back to a fixed speed. X mounts a ladder in
// LadderActivateDist from the side it faces (LadderMgr::CanReachLadder), from below or near the top,
// and only one player 2 looks towards. A or X lets go. No gun while climbing, as player 1.
// LadderMgr.cpp's settings are declared at the top of SplitSeatClient.inl (global scope).

namespace SplitLadder
{
	const float kClimbSpeed = 120.0f;		// fallbacks, units per second (guesses)
	const float kSlideSpeed = 350.0f;

	enum Phase { kGetOn, kStep, kHold, kSlide, kGetOff };

	static LTObjRef s_hLadder;				// the ladder's server object; its FX looked up each frame
	static float s_fRung, s_fTopExt;
	static bool s_bInit;
	static const char* s_pszLastOff = "";		// tests: how the last climb ended

	static Phase s_ePhase;
	static EnumAnimProp s_eAction = kAP_None;
	static double s_fActionStart;
	static float s_fActionLen;
	static bool s_bRight, s_bOffTop;
	static float s_fEncoded;					// encoded movement in this action (fallback check)
	static uint32 s_nEncodedFrames, s_nFrames;	// tests: how often the animations moved player 2

	static double Now()
	{
		return RealTimeTimer::Instance().GetTimerAccumulatedS();
	}

	static void Init()
	{
		if (s_bInit)
			return;
		s_bInit = true;
		ClientDB& db = ClientDB::Instance();
		s_fRung = db.GetFloat(db.GetClientSharedRecord(), "Ladder.0.RungHeight");
		s_fTopExt = db.GetFloat(db.GetClientSharedRecord(), "Ladder.0.TopExtension");
		if (s_fRung <= 0.0f)
			s_fRung = 16.0f;
	}

	static CLadderFX* Current()
	{
		return s_hLadder ? g_pGameClientShell->GetSFXMgr()->GetLadderFX(s_hLadder) : NULL;
	}

	bool IsClimbing()
	{
		return Current() != NULL;
	}

	// The action prop player 2's body plays while climbing (Animate), kAP_None otherwise.
	EnumAnimProp Action()
	{
		return IsClimbing() ? s_eAction : kAP_None;
	}

	// LadderMgr::CanReachLadder from player 2's position.
	static bool CanReach(CLadderFX* pLadder, LTVector vPos)
	{
		const bool bAbove = pLadder->GetTop().y < vPos.y + s_fTopExt;
		vPos.y = pLadder->GetBottom().y;
		if (pLadder->GetBottom().Dist(vPos) > g_vtLadderActivateDist.GetFloat())
			return false;
		LTVector vOffset = vPos - pLadder->GetBottom();
		vOffset.Normalize();
		const float fAngle = vOffset.Dot(pLadder->GetRotation().Forward());
		const float fLimit = DEG2RAD(90.0f - g_vtLadderApproachAngle.GetFloat());
		return bAbove ? fAngle < -fLimit : fAngle > fLimit;
	}

	// In reach, and looked at (player 1 activates a ladder by looking at it): within about 65 degrees.
	static CLadderFX* Find(const LTVector& vPos, float fYaw)
	{
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_LADDER_ID);
		CLadderFX* pBest = NULL;
		float fBest = 1e9f;
		const LTVector vLook = LTRotation(0.0f, fYaw, 0.0f).Forward();
		for (int i = 0; pList && i < pList->GetSize(); ++i)
		{
			CLadderFX* pLadder = (CLadderFX*)(*pList)[i];
			if (!pLadder || !pLadder->GetServerObj() || !CanReach(pLadder, vPos))
				continue;
			// Ladders stacked in one shaft: only the one player 2 stands at (its foot to its top).
			const float fFeet = vPos.y - s_Seat.vDims.y;
			// (Some hang a little above the floor: up to a player's height below the bottom rung.)
			if (fFeet < pLadder->GetBottom().y - 2.0f * s_Seat.vDims.y - 64.0f || fFeet > pLadder->GetTop().y + 32.0f)
				continue;
			LTVector vFlat = vPos;
			vFlat.y = pLadder->GetBottom().y;
			LTVector vTo = pLadder->GetBottom() - vFlat;
			const float fDist = vTo.Mag();
			if (fDist > 1.0f && vTo.Dot(vLook) / fDist < 0.42f)
				continue;
			if (fDist < fBest)
			{
				fBest = fDist;
				pBest = pLadder;
			}
		}
		return pBest;
	}

	// Facing the ladder: its rotation turned half way round (LadderMgr::ActivateLadder).
	static LTRotation FacingRot(CLadderFX* pLadder)
	{
		LTRotation r = pLadder->GetRotation();
		r.Rotate(r.Up(), MATH_PI);
		return r;
	}

	static float FacingYaw(CLadderFX* pLadder)
	{
		return Eul_FromQuat(FacingRot(pLadder), EulOrdYXZr).x;
	}

	static void StartAction(Phase ePhase, EnumAnimProp eAction)
	{
		s_ePhase = ePhase;
		s_eAction = eAction;
		s_fActionStart = Now();
		s_fActionLen = -1.0f;		// read from the body once the animation has started
		s_fEncoded = 0.0f;
	}

	// The current step's animation has played once.
	static bool ActionDone()
	{
		Seat& s = s_Seat;
		const double fElapsed = Now() - s_fActionStart;
		if (s_fActionLen < 0.0f && fElapsed > 0.05)
		{
			const float fLen = s.apCtx[kLower] ? s.apCtx[kLower]->GetCurAnimationLength() : 0.0f;
			s_fActionLen = fLen > 0.1f ? LTMIN(fLen, 3.0f) : 0.6f;
		}
		return s_fActionLen > 0.0f && fElapsed >= s_fActionLen;
	}

	static void Release(const char* pszWhy)
	{
		Seat& s = s_Seat;
		s_hLadder = NULL;
		s_eAction = kAP_None;
		s_pszLastOff = pszWhy;
		g_pModelLT->ResetMovementEncodingTransform(s.hBody);
		g_pPhysicsLT->SetVelocity(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		Log("seat2 ladder off (%s) at %.0f,%.0f,%.0f, animation moved %u of %u frames\n", pszWhy, vPos.x, vPos.y,
			vPos.z, s_nEncodedFrames, s_nFrames);
	}

	// X near a ladder. True when player 2 is now on it.
	bool TryMount()
	{
		Seat& s = s_Seat;
		Init();
		if (IsClimbing() || s.bJumped || (!s.bOnGround && !s.bCrouched))
			return false;
		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		CLadderFX* pLadder = Find(vPos, s.fYaw);
		if (!pLadder)
			return false;
		const LTVector vFwd = pLadder->GetRotation().Forward();		// out of the ladder, to the climbing side
		LTVector vEntry = pLadder->GetBottom() + vFwd * g_vtLadderBottomDist.GetFloat();
		const bool bAbove = pLadder->GetTop().y < vPos.y + s_fTopExt;
		if (bAbove)
		{
			// Start just under the top on the climbing side, facing the ladder. (Player 1's GetOnLadderTop
			// moves them there from the floor above; its movement would take player 2 past it.) The first
			// rung with room for player 2: just under the top can be inside the floor round a hatch.
			vEntry.y = pLadder->GetTop().y - s_fTopExt - s.vDims.y - s_fRung;
			for (int k = 0; k < 8; ++k)
			{
				const LTVector vTry(vEntry.x, pLadder->GetTop().y - s_fTopExt - s.vDims.y - s_fRung * (1 + k), vEntry.z);
				if (vTry.y - s.vDims.y < pLadder->GetBottom().y)
					break;
				HOBJECT hIgnore[] = { s.hBody, s.hServer, g_pMoveMgr->GetObject(), g_pMoveMgr->GetServerObject(), NULL };
				IntersectQuery query;
				IntersectInfo info;
				query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
				query.m_FilterFn = ObjListFilterFn;
				query.m_pUserData = hIgnore;
				query.m_From = vTry + LTVector(0.0f, s.vDims.y + 4.0f, 0.0f);
				query.m_To = vTry - LTVector(0.0f, s.vDims.y + 4.0f, 0.0f);
				if (!g_pLTClient->IntersectSegment(query, &info))
				{
					vEntry.y = vTry.y;
					break;
				}
			}
		}
		else
		{
			float fFoot = LTMAX((vPos.y - s.vDims.y) - pLadder->GetBottom().y, 0.0f);
			fFoot = floorf(fFoot / s_fRung) * s_fRung;
			vEntry.y = pLadder->GetBottom().y + fFoot + s.vDims.y;
		}
		s.bCrouched = false;
		g_pPhysicsLT->SetObjectDims(s.hBody, &s.vDims, 0);
		g_pLTClient->SetObjectTransform(s.hBody, LTRigidTransform(vEntry, FacingRot(pLadder)));
		g_pPhysicsLT->SetVelocity(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
		g_pPhysicsLT->SetAcceleration(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
		s.fYaw = FacingYaw(pLadder);
		s_hLadder = pLadder->GetServerObj();
		s.bOnGround = false;
		s_bRight = true;
		s_nEncodedFrames = s_nFrames = 0;
		if (bAbove)
			StartAction(kHold, kAP_ACT_LadderHoldRight);
		else
			StartAction(kGetOn, kAP_ACT_GetOnLadder);
		if (s.apCtx[kLower])
			g_pModelLT->SetMovementEncodingTracker(s.hBody, s.apCtx[kLower]->GetTrackerID());
		g_pModelLT->ResetMovementEncodingTransform(s.hBody);
		Log("seat2 ladder on from %s at %.0f,%.0f,%.0f (ladder %.0f..%.0f)\n", bAbove ? "above" : "below",
			vEntry.x, vEntry.y, vEntry.z, pLadder->GetBottom().y, pLadder->GetTop().y);
		return true;
	}

	static bool AtTop(CLadderFX* pLadder, const LTVector& vPos)
	{
		return vPos.y + s_Seat.vDims.y >= pLadder->GetTop().y - s_fTopExt;
	}

	static bool AtBottom(CLadderFX* pLadder, const LTVector& vPos)
	{
		return vPos.y - s_Seat.vDims.y < pLadder->GetBottom().y + s_fRung;
	}

	// Moves player 2 by this frame's movement encoding (in the ladder's frame, not the look's).
	// Returns how far the animation moved them.
	static float ApplyEncoding(CLadderFX* pLadder)
	{
		Seat& s = s_Seat;
		LTRigidTransform tEnc;
		if (g_pModelLT->GetMovementEncodingTransform(s.hBody, tEnc) != LT_OK)
			return 0.0f;
		g_pModelLT->ResetMovementEncodingTransform(s.hBody);
		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		const LTRigidTransform tObject(vPos, FacingRot(pLadder));
		const LTVector vTo = (tObject * tEnc).m_vPos;
		const float fMoved = vTo.Dist(vPos);
		if (fMoved > 0.01f && fMoved < 200.0f)
			g_pPhysicsLT->MoveObject(s.hBody, vTo, 0);
		return fMoved < 200.0f ? fMoved : 0.0f;
	}

	// Floor within a step under player 2.
	static bool FloorUnder(const LTVector& vPos)
	{
		Seat& s = s_Seat;
		HOBJECT hIgnore[] = { s.hBody, s.hServer, g_pMoveMgr->GetObject(), g_pMoveMgr->GetServerObject(), NULL };
		IntersectQuery query;
		IntersectInfo info;
		query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
		query.m_FilterFn = ObjListFilterFn;
		query.m_pUserData = hIgnore;
		query.m_From = vPos;
		query.m_To = vPos - LTVector(0.0f, s.vDims.y + 24.0f, 0.0f);
		return g_pLTClient->IntersectSegment(query, &info) && info.m_Plane.m_Normal.y >= 0.707f;
	}

	// Over the top onto the floor beyond the ladder, where the get-off animation didn't already
	// leave player 2 standing on it (an edge, or short of it).
	static void StepOverTop(CLadderFX* pLadder)
	{
		Seat& s = s_Seat;
		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		const LTVector vFwd = pLadder->GetRotation().Forward();
		if (vPos.y - s.vDims.y >= pLadder->GetTop().y - s_fTopExt - 8.0f && FloorUnder(vPos))
		{
			LTVector vFlat = vPos - pLadder->GetBottom();
			vFlat.y = 0.0f;
			if (vFlat.Dot(vFwd) < -s.vDims.x)
				return;		// already up there, clear of the ladder, on a floor
		}
		// Further on, a step at a time, until there's a floor under player 2.
		for (int k = 0; k < 4; ++k)
		{
			LTVector vOver = pLadder->GetBottom() - vFwd * (s.vDims.x + 24.0f + 24.0f * k);
			vOver.y = pLadder->GetTop().y - s_fTopExt + s.vDims.y + 4.0f;
			if (FloorUnder(vOver) || k == 3)
			{
				g_pLTClient->SetObjectPos(s.hBody, vOver);
				return;
			}
		}
	}

	// A ladder in the same shaft, joining this one's top (bUp) or bottom.
	static CLadderFX* Continuation(CLadderFX* pLadder, bool bUp)
	{
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_LADDER_ID);
		for (int i = 0; pList && i < pList->GetSize(); ++i)
		{
			CLadderFX* p = (CLadderFX*)(*pList)[i];
			if (!p || p == pLadder || !p->GetServerObj())
				continue;
			LTVector vA = p->GetBottom(), vB = pLadder->GetBottom();
			vA.y = vB.y = 0.0f;
			if (vA.Dist(vB) > 48.0f)
				continue;
			const float fGap = bUp ? p->GetBottom().y - pLadder->GetTop().y : pLadder->GetBottom().y - p->GetTop().y;
			if (fabsf(fGap) <= s_fTopExt + s_fRung)
				return p;
		}
		return NULL;
	}

	// At the end of this ladder with another joining it in the same shaft: carry on onto that one.
	static bool Next(CLadderFX* pLadder, bool bUp)
	{
		CLadderFX* pNext = Continuation(pLadder, bUp);
		if (!pNext)
			return false;
		s_hLadder = pNext->GetServerObj();
		Log("seat2 ladder carries on %s onto the next ladder (%.0f..%.0f)\n", bUp ? "up" : "down",
			pNext->GetBottom().y, pNext->GetTop().y);
		return true;
	}

	// Every frame on the ladder, in place of Move().
	void Climb(const SplitPad::State& pad, float dt, bool bAllowed)
	{
		Seat& s = s_Seat;
		CLadderFX* pLadder = Current();
		if (!pLadder)
			return;
		if (!bAllowed || s.bDowned)
		{
			Release(s.bDowned ? "down" : "no control");
			return;
		}
		if ((pad.nPressed & (SplitPad::kA | SplitPad::kX)) && s_ePhase != kGetOff)
		{
			Release("let go");
			return;
		}
		g_pPhysicsLT->SetVelocity(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
		g_pPhysicsLT->SetAcceleration(s.hBody, LTVector(0.0f, 0.0f, 0.0f));
		s.bOnGround = false;
		s.bJumped = false;

		// Look round a little, as LadderMgr clamps player 1's camera to the ladder. The body faces it.
		const float fFace = FacingYaw(pLadder);
		float fOff = s.fYaw - fFace;
		while (fOff > MATH_PI) fOff -= MATH_TWOPI;
		while (fOff < -MATH_PI) fOff += MATH_TWOPI;
		const float fYawLimit = DEG2RAD(70.0f);
		s.fYaw = fFace + LTCLAMP(fOff, -fYawLimit, fYawLimit);
		g_pLTClient->SetObjectRotation(s.hBody, FacingRot(pLadder));

		// The animation moves player 2, as it moves player 1.
		const float fMoved = ApplyEncoding(pLadder);
		s_fEncoded += fMoved;
		++s_nFrames;
		if (fMoved > 0.05f)
			++s_nEncodedFrames;

		LTVector vPos;
		g_pLTClient->GetObjectPos(s.hBody, &vPos);
		// No encoded movement in this step's animation: the fixed speed.
		if (s_fEncoded < 0.5f && Now() - s_fActionStart > 0.15)
		{
			if (s_ePhase == kStep)
			{
				g_pPhysicsLT->MoveObject(s.hBody, vPos + LTVector(0.0f, kClimbSpeed * dt, 0.0f), 0);
				g_pLTClient->GetObjectPos(s.hBody, &vPos);
			}
			else if (s_ePhase == kSlide)
			{
				const LTVector vTo = vPos - LTVector(0.0f, kSlideSpeed * dt, 0.0f);
				g_pPhysicsLT->MoveObject(s.hBody, vTo, 0);
				g_pLTClient->GetObjectPos(s.hBody, &vPos);
				if (vPos.y > vTo.y + 1.0f)
				{
					Release("floor");		// something under the ladder's bottom: off here
					return;
				}
			}
		}

		const float y = pad.fMoveY;
		switch (s_ePhase)
		{
		case kGetOn:
			if (!ActionDone())
				return;
			break;
		case kStep:
			if (!ActionDone())
				return;
			if (AtTop(pLadder, vPos) && Next(pLadder, true))
				break;
			if (AtTop(pLadder, vPos))
			{
				s_bOffTop = true;
				StartAction(kGetOff, s_bRight ? kAP_ACT_GetOffLadderTopRight : kAP_ACT_GetOffLadderTopLeft);
				return;
			}
			break;
		case kSlide:
			if (AtBottom(pLadder, vPos) && Next(pLadder, false))
				return;		// on down the next one
			if (AtBottom(pLadder, vPos))
			{
				s_bOffTop = false;
				StartAction(kGetOff, kAP_ACT_GetOffLadder);
				return;
			}
			if (y < -0.3f)
				return;		// keep sliding
			break;
		case kGetOff:
			if (!ActionDone())
				return;
			if (s_bOffTop)
				StepOverTop(pLadder);
			else
			{
				// A step back from the ladder, where GetOffLadder leaves player 1: the ladder's own line
				// can be the edge of a drop (Wades).
				const LTVector vFwd = pLadder->GetRotation().Forward();
				LTVector vStep = pLadder->GetBottom() + vFwd * (g_vtLadderBottomDist.GetFloat() + 24.0f);
				vStep.y = vPos.y;
				LTVector vWas = vPos;
				g_pPhysicsLT->MoveObject(s.hBody, vStep, 0);
				g_pLTClient->GetObjectPos(s.hBody, &vPos);
				// The bottom rung can sit below the floor (Wades): feet in a thin floor fall through it.
				// Up clear of it; gravity settles player 2 back onto it.
				vPos.y += 24.0f;
				g_pLTClient->SetObjectPos(s.hBody, vPos);
				Log("seat2 ladder step back %.0f,%.0f,%.0f -> want %.0f,%.0f,%.0f got %.0f,%.0f,%.0f floor=%d\n", vWas.x, vWas.y,
					vWas.z, vStep.x, vStep.y, vStep.z, vPos.x, vPos.y, vPos.z, FloorUnder(vPos) ? 1 : 0);
			}
			if (!s_bOffTop && !FloorUnder(vPos))
			{
				// Off the bottom over a gap (a ladder hanging over a hatch): back onto the floor on the
				// climbing side, a step at a time.
				const LTVector vFwd = pLadder->GetRotation().Forward();
				for (int k = 1; k <= 4; ++k)
				{
					const LTVector vBack = vPos + vFwd * (24.0f * k);
					if (FloorUnder(vBack))
					{
						g_pPhysicsLT->MoveObject(s.hBody, vBack, 0);
						break;
					}
				}
			}
			Release(s_bOffTop ? "top" : "bottom");
			return;
		case kHold:
			break;
		}

		// Ready for the next step: as LadderMgr::Update, from the stick.
		if (y > 0.3f)
		{
			if (AtTop(pLadder, vPos) && Next(pLadder, true))
				pLadder = Current();
			if (AtTop(pLadder, vPos))
			{
				s_bOffTop = true;
				StartAction(kGetOff, s_bRight ? kAP_ACT_GetOffLadderTopRight : kAP_ACT_GetOffLadderTopLeft);
			}
			else
			{
				StartAction(kStep, s_bRight ? kAP_ACT_LadderUpRight : kAP_ACT_LadderUpLeft);
				s_bRight = !s_bRight;
			}
		}
		else if (y < -0.3f)
		{
			if (AtBottom(pLadder, vPos) && Next(pLadder, false))
				pLadder = Current();
			if (AtBottom(pLadder, vPos))
			{
				s_bOffTop = false;
				StartAction(kGetOff, kAP_ACT_GetOffLadder);
			}
			else
				StartAction(kSlide, kAP_ACT_SlideDownLadder);
		}
		else
		{
			const EnumAnimProp eHold = s_bRight ? kAP_ACT_LadderHoldRight : kAP_ACT_LadderHoldLeft;
			if (s_ePhase != kHold || s_eAction != eHold)
				StartAction(kHold, eHold);
		}
	}

	void Reset()
	{
		s_hLadder = NULL;
		s_eAction = kAP_None;
	}

	// Test runs: every ladder of the level, for SplitBot 22.
	static void LogAll()
	{
		Init();
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_LADDER_ID);
		for (int i = 0; pList && i < pList->GetSize(); ++i)
		{
			CLadderFX* p = (CLadderFX*)(*pList)[i];
			if (p)
				Log("ladder %d bottom=%.0f,%.0f,%.0f top=%.0f height=%.0f\n", i, p->GetBottom().x, p->GetBottom().y,
					p->GetBottom().z, p->GetTop().y, p->GetTop().y - p->GetBottom().y);
		}
		Log("ladders: %d (rung %.1f, top extension %.1f, reach %.0f, bottom dist %.0f)\n", pList ? pList->GetSize() : 0,
			s_fRung, s_fTopExt, g_vtLadderActivateDist.GetFloat(), g_vtLadderBottomDist.GetFloat());
	}
}
