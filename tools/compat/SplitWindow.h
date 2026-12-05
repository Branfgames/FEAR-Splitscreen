// Windowed mode is a borderless window that exactly covers the main screen. It is still a window,
// so Alt+Tab works and the display mode never changes. +SplitBorderless 0 gives the old window.
// Include in exactly one client .cpp. Needs SplitPlatform.h (DPI awareness, so sizes are real pixels).
#pragma once
#include <windows.h>

extern HWND g_hMainWnd;

namespace SplitWindow
{
	static VarTrack s_vtBorderless, s_vtTestRes;
	static bool s_bInit;

	static bool IsOn()
	{
		if (!s_bInit)
		{
			s_bInit = true;
			s_vtBorderless.Init(g_pLTClient, "SplitBorderless", NULL, 1.0f);
			s_vtTestRes.Init(g_pLTClient, "SplitTestRes", NULL, 0.0f);
		}
		if (s_vtBorderless.GetFloat() == 0.0f)
			return false;
		HCONSOLEVAR hVar = g_pLTClient->GetConsoleVariable("Windowed");
		return hVar && g_pLTClient->GetConsoleVariableFloat(hVar) == 1.0f;
	}

	// Before the first SetRenderMode. A saved resolution is kept if it fits the screen and has its
	// shape. Otherwise use the screen's own (a new profile says 640x480, which would be stretched).
	static void StartMode(RMode& mode)
	{
		if (!IsOn())
			return;
		const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
		const int w = (int)mode.m_Width, h = (int)mode.m_Height;
		const int nSkew = w * sh - h * sw;
		const bool bShape = (nSkew < 0 ? -nSkew : nSkew) * 50 <= w * sh;
		if (w > sw || h > sh || w < 1024 || !bShape)
		{
			mode.m_Width = sw;
			mode.m_Height = sh;
		}
		SplitPlatform::Log("window start mode %dx%d -> %ux%u\n", w, h, (unsigned)mode.m_Width, (unsigned)mode.m_Height);
	}

	// Test runs, +SplitTestRes 1: change resolution and back, as Options > Display does.
	static void TestResolution()
	{
		static DWORD s_nStart = 0;
		static int s_nStep = 0;
		if (!SplitPlatform::s_szLog[0] || s_vtTestRes.GetFloat() == 0.0f)
			return;
		if (!s_nStart)
			s_nStart = GetTickCount();
		const DWORD t = GetTickCount() - s_nStart;
		if ((s_nStep == 0 && t > 22000) || (s_nStep == 1 && t > 36000))
		{
			RMode mode;
			if (g_pLTClient->GetRenderMode(&mode) == LT_OK)
			{
				mode.m_Width = s_nStep ? 1920 : 1280;
				mode.m_Height = s_nStep ? 1080 : 720;
				mode.m_pNext = NULL;
				const bool bOK = g_pLTClient->SetRenderMode(&mode) == LT_OK;
				SplitPlatform::Log("test resolution %ux%u ok=%d\n", (unsigned)mode.m_Width, (unsigned)mode.m_Height, (int)bOK);
			}
			++s_nStep;
		}
	}

	// Every frame: the engine puts borders and its own size back whenever it sets a render mode.
	static void Update()
	{
		if (!IsOn() || !g_hMainWnd)
			return;
		TestResolution();
		if (IsIconic(g_hMainWnd) || !IsWindowVisible(g_hMainWnd))
			return;
		const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
		RECT r;
		GetWindowRect(g_hMainWnd, &r);
		const LONG nStyle = GetWindowLongW(g_hMainWnd, GWL_STYLE);
		if (r.left == 0 && r.top == 0 && r.right == sw && r.bottom == sh && !(nStyle & (WS_CAPTION | WS_THICKFRAME)))
			return;
		SetWindowLongW(g_hMainWnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
		SetWindowPos(g_hMainWnd, HWND_NOTOPMOST, 0, 0, sw, sh, SWP_FRAMECHANGED | SWP_NOACTIVATE);
		SplitPlatform::Log("window fitted %dx%d (was %ldx%ld)\n", sw, sh, r.right - r.left, r.bottom - r.top);
	}

	// At a lower resolution the picture is scaled to the screen, so the mouse has to be as well.
	static void ToGame(int& x, int& y)
	{
		if (!g_hMainWnd || !IsOn())
			return;
		RECT r;
		RMode mode;
		if (!GetClientRect(g_hMainWnd, &r) || r.right <= 0 || r.bottom <= 0 || g_pLTClient->GetRenderMode(&mode) != LT_OK)
			return;
		x = MulDiv(x, (int)mode.m_Width, r.right);
		y = MulDiv(y, (int)mode.m_Height, r.bottom);
	}
}
