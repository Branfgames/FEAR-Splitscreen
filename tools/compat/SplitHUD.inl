// Player 2's HUD: their own copies of the stock health, armor, ammo, grenade, slow-mo, flashlight and medkit items, drawn
// into player 2's view (SplitView.h) with the layout for one view. While they update and draw,
// g_pSplitStats makes CPlayerStats answer with player 2's numbers (patch_hud.py).
// Included once, by SplitSeatClient.inl.
#include "HUDHealth.h"
#include "HUDArmor.h"
#include "HUDAmmo.h"
#include "HUDGrenade.h"
#include "HUDGear.h"
#include "HUDSlowMo.h"
#include "HUDFlashlight.h"

const SplitStats* g_pSplitStats = NULL;
SplitHUDScale g_SplitHUD;

// The stock medkit item, with a test log of where its icon and count go.
class SplitHUDGear : public CHUDGear
{
public:
	// CHUDItem::UpdateLayout takes the icon from the layout record, which has none for gear: after each
	// layout (ScaleChanged) only the count showed. The gear's own icon again, now, or every 60th try
	// while it doesn't load.
	void EnsureIcon(bool bNow)
	{
		static int s_nTry;
		if (m_hIconTexture || !m_hGear || (!bNow && (s_nTry++ % 60) != 0))
			return;
		m_hIconTexture.Load(g_pWeaponDB->GetString(m_hGear, WDB_GEAR_sIcon));
		if (m_hIconTexture)
		{
			SetupQuadUVs(m_IconPoly, m_hIconTexture, 0.0f, 0.0f, 1.0f, 1.0f);
			const float fFade = GetFadeLevel();
			DrawPrimSetRGBA(m_IconPoly, fFade < 1.0f ? FadeARGB(m_cIconColor, fFade) : m_cIconColor);
			SetBasePos(m_vBasePos);		// the icon's place and size again
			LogPlace("icon-loaded");
		}
	}
	void LogPlace(const char* pszWhen)
	{
		char szLog[MAX_PATH];
		if (!SplitTestEnv("FEAR_SPLIT_LOG", szLog, MAX_PATH))
			return;
		if (FILE* f = fopen(szLog, "a"))
		{
			fprintf(f, "hud2 medkit %s base=%d,%d icon+%d,%d size=%dx%d text+%d,%d tex=%d draw=%d count=%d\n", pszWhen,
				m_vBasePos.x, m_vBasePos.y, m_vIconOffset.x, m_vIconOffset.y, m_vIconSize.x, m_vIconSize.y,
				m_vTextOffset.x, m_vTextOffset.y, m_hIconTexture ? 1 : 0, m_bDraw ? 1 : 0, (int)m_nCount);
			fclose(f);
		}
	}
};

namespace SplitHUD
{
	enum { kMaxItems = 7 };
	static CHUDItem* s_apItems[kMaxItems];
	static int s_nItems;
	static SplitHUDGear* s_pMedkit;
	static CHUDSlowMo* s_pSlowMo;
	static SplitStats s_Stats;

	struct Use		// player 2's numbers and one view's layout, for the duration
	{
		SplitHUDScope scope;
		Use() { g_pSplitStats = &s_Stats; }
		~Use() { g_pSplitStats = NULL; }
	};

	static void Destroy()
	{
		for (int i = 0; i < s_nItems; ++i)
			debug_delete(s_apItems[i]);
		s_nItems = 0;
		s_pMedkit = NULL;
		s_pSlowMo = NULL;
	}

	static bool Add(CHUDItem* pItem)
	{
		if (pItem->Init() && s_nItems < kMaxItems)
		{
			s_apItems[s_nItems++] = pItem;
			return true;
		}
		debug_delete(pItem);
		return false;
	}

	// Player 2 pressed RB: the bar shows, as player 1's does (CPlayerMgr::OnCommandOn).
	static void SlowMoPressed()
	{
		if (s_pSlowMo)
			s_pSlowMo->ResetFade();
	}

	// After the layout scale changed: positions and font sizes for one view.
	static void ScaleChanged()
	{
		if (!s_nItems)
			return;
		Use use;
		for (int i = 0; i < s_nItems; ++i)
		{
			s_apItems[i]->UpdateLayout();
			s_apItems[i]->ScaleChanged();
		}
		// As the stock gear list places its items (CHUDInventoryList::UpdatePos): the layout position scaled
		// to the view. Unscaled, the count sat mid-view with its icon off where it should be.
		if (s_pMedkit)
		{
			LTVector2n vPos = s_pMedkit->GetBasePos();
			g_pInterfaceResMgr->ScaleScreenPos(vPos);
			s_pMedkit->SetBasePos(vPos);
			s_pMedkit->EnsureIcon(true);
			s_pMedkit->LogPlace("laid-out");
		}
	}

	static void Create()
	{
		if (s_nItems)
			return;
		Use use;
		Add(debug_new(CHUDHealth));
		Add(debug_new(CHUDArmor));
		Add(debug_new(CHUDAmmo));
		Add(debug_new(CHUDGrenade));
		CHUDSlowMo* pSlowMo = debug_new(CHUDSlowMo);
		if (Add(pSlowMo))
			s_pSlowMo = pSlowMo;
		Add(debug_new(CHUDFlashlight));
		s_Stats.hMedkit = g_pWeaponDB->GetGearRecord("MedKit");
		if (s_Stats.hMedkit)
		{
			SplitHUDGear* pGear = debug_new(SplitHUDGear);
			if (pGear->Init() && s_nItems < kMaxItems)
			{
				pGear->SetGearRecord(s_Stats.hMedkit);
				s_apItems[s_nItems++] = pGear;
				s_pMedkit = pGear;
			}
			else
				debug_delete(pGear);
		}
	}

	// Every frame player 2 is in play, after the state has been read.
	static void Update(const SplitStats& stats)
	{
		const bool bNew = !s_nItems;
		Create();
		if (bNew)
			ScaleChanged();		// laid out for the view from the first frame
		const HRECORD hMedkit = s_Stats.hMedkit;
		s_Stats = stats;
		s_Stats.hMedkit = hMedkit;
		Use use;
		static int s_nFrame;
		if (s_pMedkit)
		{
			s_pMedkit->EnsureIcon(false);
			if ((++s_nFrame % 600) == 0)
				s_pMedkit->LogPlace("frame");
		}
		for (int i = 0; i < s_nItems; ++i)
		{
			s_apItems[i]->Update();
			s_apItems[i]->UpdateFade();
			s_apItems[i]->UpdateFlash();
		}
	}

	// Into player 2's view, while its render target is current.
	static void Render()
	{
		if (!s_nItems)
			return;
		Use use;
		g_pLTClient->GetDrawPrim()->BeginDrawPrimBlock();
		for (int i = 0; i < s_nItems; ++i)
			s_apItems[i]->Render();
		g_pLTClient->GetDrawPrim()->EndDrawPrimBlock();
	}
}
