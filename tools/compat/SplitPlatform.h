// Two things FEAR needs on a current PC, both set up as GameClient.dll loads, in this process only
// (no registry, no system setting, no file changed). Include in exactly one client .cpp.
//
// 1. DPI awareness. With Windows scaling at 150% a "1280x720" window covered more than a 1080p screen.
// 2. DirectInput device list. FEAR opens every HID device as a game controller (keyboard media keys,
//    mouse vendor interfaces, virtual devices). With focus, DirectInput's worker then eats a core
//    and the game drops to 25-60 fps. Stock FEAR does the same. The game is only shown the system
//    keyboard and mouse and real game controllers. (The bug is publicly documented, found by
//    Methanhydrat. This is our own implementation, on the public DirectInput 8 interface.)
#pragma once
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

namespace SplitPlatform
{
	static char s_szLog[MAX_PATH];

	static void Log(const char* fmt, ...)
	{
		if (!s_szLog[0])
			return;
		if (FILE* f = fopen(s_szLog, "a"))
		{
			va_list a;
			va_start(a, fmt);
			vfprintf(f, fmt, a);
			va_end(a);
			fclose(f);
		}
	}

	static void Poke(void** ppSlot, void* pValue)
	{
		DWORD nOld;
		if (VirtualProtect(ppSlot, sizeof(void*), PAGE_READWRITE, &nOld))
		{
			*ppSlot = pValue;
			VirtualProtect(ppSlot, sizeof(void*), nOld, &nOld);
		}
	}

	// The start of DIDEVICEINSTANCE, which is the same for the A and W interfaces.
	struct Device
	{
		DWORD nSize;
		GUID guidInstance, guidProduct;
		DWORD nDevType;
	};

	typedef BOOL (CALLBACK *TDeviceFn)(const Device*, void*);
	typedef HRESULT (STDMETHODCALLTYPE *TEnum)(void*, DWORD, TDeviceFn, void*, DWORD);
	typedef HRESULT (WINAPI *TCreate)(HINSTANCE, DWORD, REFIID, void**, void*);
	const int kEnumDevicesSlot = 4;		// after QueryInterface, AddRef, Release, CreateDevice

	static TCreate s_fnCreate;
	static void** s_ppImport;
	static TEnum s_fnEnum;
	static void** s_ppEnum;
	static int s_nEnumCalls;

	struct Caller
	{
		TDeviceFn fn;
		void* pUser;
	};

	// DI8DEVTYPE: 0x12 mouse, 0x13 keyboard, 0x14-0x18 joystick, gamepad, wheel, flight, first person.
	static BOOL CALLBACK Filter(const Device* pDevice, void* pUser)
	{
		const DWORD nType = pDevice->nDevType & 0xFF;
		const bool bKeep = nType >= 0x12 && nType <= 0x18;
		if (s_nEnumCalls <= 3)
			Log("dinput %s type=%05x\n", bKeep ? "keep" : "skip", (unsigned)pDevice->nDevType);
		const Caller* p = (const Caller*)pUser;
		return bKeep ? p->fn(pDevice, p->pUser) : TRUE;
	}

	static HRESULT STDMETHODCALLTYPE EnumDevices(void* pThis, DWORD nClass, TDeviceFn fn, void* pUser, DWORD nFlags)
	{
		if (!fn)
			return s_fnEnum(pThis, nClass, fn, pUser, nFlags);
		++s_nEnumCalls;
		Caller caller = { fn, pUser };
		return s_fnEnum(pThis, nClass, Filter, &caller, nFlags);
	}

	static HRESULT WINAPI Create(HINSTANCE hInst, DWORD nVersion, REFIID iid, void** ppOut, void* pOuter)
	{
		const HRESULT hr = s_fnCreate(hInst, nVersion, iid, ppOut, pOuter);
		if (SUCCEEDED(hr) && ppOut && *ppOut && !s_ppEnum)
		{
			s_ppEnum = *(void***)*ppOut + kEnumDevicesSlot;
			s_fnEnum = (TEnum)*s_ppEnum;
			Poke(s_ppEnum, (void*)EnumDevices);
			Log("dinput created, device filter on\n");
		}
		return hr;
	}

	// The exe's import slot, found by its value, so no engine offsets are involved.
	static void HookImport()
	{
		HMODULE hInput = GetModuleHandleA("dinput8.dll");
		BYTE* pExe = (BYTE*)GetModuleHandleA(NULL);
		if (!hInput || !pExe)
			return;
		void* pReal = (void*)GetProcAddress(hInput, "DirectInput8Create");
		const IMAGE_NT_HEADERS32* pNt =
			(const IMAGE_NT_HEADERS32*)(pExe + ((IMAGE_DOS_HEADER*)pExe)->e_lfanew);
		const DWORD nImports = pNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
		if (!pReal || !nImports)
			return;
		for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(pExe + nImports); d->Name; ++d)
		{
			if (lstrcmpiA((const char*)(pExe + d->Name), "dinput8.dll") != 0)
				continue;
			for (void** pp = (void**)(pExe + d->FirstThunk); *pp; ++pp)
			{
				if (*pp == pReal)
				{
					s_fnCreate = (TCreate)pReal;
					s_ppImport = pp;
					Poke(pp, (void*)Create);
					return;
				}
			}
		}
	}

	static BOOL CALLBACK CountWindow(HWND hWnd, LPARAM lParam)
	{
		DWORD nPid = 0;
		GetWindowThreadProcessId(hWnd, &nPid);
		if (nPid == GetCurrentProcessId())
			++*(int*)lParam;
		return TRUE;
	}

	// Runs while the DLL loads: only simple calls here. Everything put in comes out when it unloads,
	// for the reason told in SplitDiag.h.
	struct Installer
	{
		Installer()
		{
			if (!SplitTestEnv("FEAR_SPLIT_LOG", s_szLog, MAX_PATH))
				s_szLog[0] = 0;
			int nWindows = 0;
			if (s_szLog[0])
				EnumWindows(CountWindow, (LPARAM)&nWindows);

			typedef BOOL (WINAPI *TAware)(void);
			TAware fnAware = (TAware)GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDPIAware");
			const BOOL bAware = fnAware ? fnAware() : FALSE;
			HookImport();
			Log("platform windows_before=%d dpi_call=%d screen=%dx%d import_hooked=%d\n", nWindows, (int)bAware,
				GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), s_ppImport != NULL);
		}

		~Installer()
		{
			if (s_ppEnum && *s_ppEnum == (void*)EnumDevices)
				Poke(s_ppEnum, (void*)s_fnEnum);
			if (s_ppImport && *s_ppImport == (void*)Create)
				Poke(s_ppImport, (void*)s_fnCreate);
		}
	};
	static Installer s_Installer;
}
