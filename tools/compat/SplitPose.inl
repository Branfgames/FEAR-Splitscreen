// How the players look to each other: aim up and down, and lean. Included by SplitSeatClient.inl.
//
// Stock single player never animates another player's pitch or lean on the client: CharacterFX's
// interpolator is only fed by a multiplayer server. Both players are local, so use their own views.
#include "CharacterFX.h"
#include "SFXMgr.h"
#include "LeanMgr.h"
#include "LadderMgr.h"
#include "LeanNodeController.h"

namespace SplitPose
{
	static CLeanNodeController* s_pBody;	// player 2's invisible body, which carries their camera
	// It bends with the aim too, as player 1's does, or the camera isn't where the head is drawn.
	static CClientNodeTrackerContext* s_pBodyAim;
	static float s_fMax, s_fOutTime, s_fBackTime, s_fCameraWeight;
	static float s_fAngle;
	static bool s_bBlocked;

	static void Create(HOBJECT hBody, ModelsDB::HMODEL hModel)
	{
		s_fAngle = s_fMax = 0.0f;
		s_bBlocked = false;
		if (ModelsDB::HSKELETON hSkeleton = g_pModelsDB->GetModelSkeleton(hModel))
		{
			s_pBodyAim = debug_new(CClientNodeTrackerContext);
			s_pBodyAim->Init(hBody, hSkeleton);
		}
		ModelsDB::HLEAN hLean = g_pModelsDB->GetModelLeanRecord(hModel);
		if (!hLean)
			return;
		s_fMax = DEG2RAD(g_pModelsDB->GetLeanAngle(hLean));
		s_fOutTime = LTMAX(g_pModelsDB->GetLeanOutTime(hLean) / 1000.0f, 0.01f);
		s_fBackTime = LTMAX(g_pModelsDB->GetLeanCenterTime(hLean) / 1000.0f, 0.01f);
		s_fCameraWeight = g_pModelsDB->GetLeanCameraWeight(hLean);
		s_pBody = debug_new(CLeanNodeController);
		s_pBody->Init(hBody, hLean);
	}

	// While the body still exists: the tracker unregisters its own callbacks.
	static void BeforeRemove()
	{
		if (!s_pBodyAim)
			return;
		s_pBodyAim->Term();
		debug_delete(s_pBodyAim);
		s_pBodyAim = NULL;
	}

	static void AimBody(HOBJECT hBody, const LTVector& vEye, float fPitch, float fYaw, bool bRiding)
	{
		if (!s_pBodyAim)
			return;
		if (bRiding)
			s_pBodyAim->DisableTrackerGroup(kTrackerGroup_AimAt, true);
		else
			s_pBodyAim->EnableTrackerGroup(kTrackerGroup_AimAt);
		s_pBodyAim->SetTrackedTarget(kTrackerGroup_AimAt, vEye + LTRotation(fPitch, fYaw, 0.0f).Forward() * 10000.0f);
		s_pBodyAim->UpdateNodeTrackers();
		g_pModelLT->DirtyAllNodeTransforms(hBody);
	}

	// Only after the body is removed: losing it is what unregisters the node callbacks.
	static void Destroy()
	{
		if (s_pBody)
			debug_delete(s_pBody);
		s_pBody = NULL;
		s_fAngle = 0.0f;
		s_bBlocked = false;
	}

	static LTVector EyeAt(HOBJECT hBody, float fAngle)
	{
		s_pBody->SetLeanAngle(fAngle);
		g_pModelLT->DirtyAllNodeTransforms(hBody);
		LTVector vEye;
		g_pLTClient->GetObjectPos(hBody, &vEye);
		HMODELSOCKET hSocket = INVALID_MODEL_SOCKET;
		g_pModelLT->GetSocket(hBody, "Camera", hSocket);
		LTTransform t;
		if (hSocket != INVALID_MODEL_SOCKET && g_pModelLT->GetSocketTransform(hBody, hSocket, t, true) == LT_OK)
			vEye = t.m_vPos;
		return vEye;
	}

	static bool IsBlocked(HOBJECT hBody, HOBJECT hServer, float fAngle, const LTVector& vRight)
	{
		const float kHeadRoom = 14.0f;		// keeps the near plane out of the wall
		const LTVector vEye = EyeAt(hBody, fAngle);
		LTVector vFrom;
		g_pLTClient->GetObjectPos(hBody, &vFrom);
		vFrom.y = vEye.y;

		HOBJECT hIgnore[] = { hBody, hServer, g_pMoveMgr->GetObject(), g_pMoveMgr->GetServerObject(), NULL };
		IntersectQuery query;
		IntersectInfo info;
		query.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
		query.m_FilterFn = ObjListFilterFn;
		query.m_pUserData = hIgnore;
		query.m_From = vFrom;
		query.m_To = vEye + vRight * (fAngle > 0.0f ? -kHeadRoom : kHeadRoom);
		return g_pLTClient->IntersectSegment(query, &info);
	}

	// nDir: 1 left, -1 right. Like CLeanMgr, a lean starts once the player has nearly stopped.
	static void Update(HOBJECT hBody, HOBJECT hServer, float fYaw, int nDir, float fSpeed, float dt)
	{
		if (!s_pBody || dt <= 0.0f)
			return;
		if (nDir && s_fAngle == 0.0f && fSpeed > 20.0f)
			nDir = 0;

		const float fGoal = nDir * s_fMax;
		const float fStep = s_fMax * dt / (nDir ? s_fOutTime : s_fBackTime);
		float fNew = s_fAngle + LTCLAMP(fGoal - s_fAngle, -fStep, fStep);

		s_bBlocked = false;
		if (fNew != 0.0f)
		{
			const LTVector vRight = LTRotation(0.0f, fYaw, 0.0f).Right();
			if (IsBlocked(hBody, hServer, fNew, vRight))
			{
				// As far as there is room for.
				float fFree = 0.0f, fHit = fNew;
				for (int i = 0; i < 8; ++i)
				{
					const float fTry = (fFree + fHit) * 0.5f;
					if (IsBlocked(hBody, hServer, fTry, vRight))
						fHit = fTry;
					else
						fFree = fTry;
				}
				fNew = fFree;
				s_bBlocked = true;
			}
		}
		s_fAngle = fNew;
		s_pBody->SetLeanAngle(fNew);
	}

	static float CameraRoll()
	{
		return s_fAngle * s_fCameraWeight;
	}

	static void Drive(HOBJECT hModel, const LTVector& vEye, const LTRotation& rView, float fLean, bool bAim)
	{
		CCharacterFX* pFX = hModel ? g_pGameClientShell->GetSFXMgr()->GetCharacterFX(hModel) : NULL;
		if (!pFX)
			return;
		pFX->EnablePlayerAimTracking(bAim);
		if (bAim)
			pFX->GetNodeTrackerContext().SetTrackedTarget(kTrackerGroup_AimAt, vEye + rView.Forward() * 10000.0f);
		pFX->GetLeanNodeController().SetLeanAngle(fLean);
		g_pModelLT->DirtyAllNodeTransforms(hModel);
	}

	static void DriveModels(HOBJECT hSeat, const LTVector& vEye2, float fPitch2, float fYaw2, bool bRiding)
	{
		Drive(hSeat, vEye2, LTRotation(fPitch2, fYaw2, 0.0f), s_fAngle, !bRiding);

		// The conditions under which CPlayerBodyMgr aims player 1's first-person body.
		CPlayerCamera* pCamera = g_pPlayerMgr->GetPlayerCamera();
		const bool bAim1 = CPlayerBodyMgr::Instance().GetCameraDescriptor() != kAD_CAM_Rotation &&
			!LadderMgr::Instance().IsClimbing() && !g_pPlayerMgr->IsOperatingTurret() &&
			g_pPlayerMgr->IsPlayerAlive();
		Drive(g_pLTClient->GetClientObject(), pCamera->GetCameraPos(), pCamera->GetCameraRotation(),
			g_pPlayerMgr->GetLeanMgr()->GetLeanAngle(), bAim1);
	}

	// Test runs: where the rendered model's "Camera" socket is and points, to see the bend in numbers.
	static void Measure(HOBJECT hModel, float& fPitch, float& fHeight, float& fSide)
	{
		fPitch = fHeight = fSide = 0.0f;
		if (!hModel)
			return;
		HMODELSOCKET hSocket = INVALID_MODEL_SOCKET;
		g_pModelLT->GetSocket(hModel, "Camera", hSocket);
		LTTransform t;
		if (hSocket == INVALID_MODEL_SOCKET || g_pModelLT->GetSocketTransform(hModel, hSocket, t, true) != LT_OK)
			return;
		LTVector vPos;
		LTRotation rObj;
		g_pLTClient->GetObjectPos(hModel, &vPos);
		g_pLTClient->GetObjectRotation(hModel, &rObj);
		const LTVector vOff = t.m_vPos - vPos;
		fPitch = -asinf(LTCLAMP(t.m_rRot.Forward().y, -1.0f, 1.0f));
		fHeight = vOff.y;
		fSide = vOff.Dot(rObj.Right());
	}
}
