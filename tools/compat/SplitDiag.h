// Test-only diagnostics: logs who asked the engine to shut down, and fatal exceptions.
// Active only when the test runner sets FEAR_SPLIT_LOG. Include in exactly one client .cpp.
#pragma once
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdarg.h>

namespace SplitDiag
{
	typedef void (*TShutdown)();
	typedef void (*TShutdownMsg)(const wchar_t*, ...);
	typedef BOOL (WINAPI *TSymInit)(HANDLE, PCSTR, BOOL);
	typedef BOOL (WINAPI *TSymFrom)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
	typedef BOOL (WINAPI *TSymLine)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);

	static TShutdown s_fnShutdown;
	static TShutdownMsg s_fnShutdownMsg;
	static TSymFrom s_fnFrom;
	static TSymLine s_fnLine;
	static char s_szLog[MAX_PATH];
	static int s_nExceptions;

	static void Log(const char* fmt, ...)
	{
		FILE* f = fopen(s_szLog, "a");
		if (!f) return;
		va_list a;
		va_start(a, fmt);
		vfprintf(f, fmt, a);
		va_end(a);
		fclose(f);
	}

	static void Frame(void* p)
	{
		HMODULE hMod = NULL;
		char szMod[MAX_PATH] = "?";
		if (GetModuleHandleExA(6, (LPCSTR)p, &hMod)) GetModuleFileNameA(hMod, szMod, MAX_PATH);
		const char* pName = strrchr(szMod, '\\');
		Log("  %s+0x%x", pName ? pName + 1 : szMod, (unsigned)((char*)p - (char*)hMod));

		char buf[sizeof(SYMBOL_INFO) + 256] = { 0 };
		SYMBOL_INFO* s = (SYMBOL_INFO*)buf;
		s->SizeOfStruct = sizeof(SYMBOL_INFO);
		s->MaxNameLen = 255;
		DWORD64 d64 = 0;
		if (s_fnFrom && s_fnFrom(GetCurrentProcess(), (DWORD64)(UINT_PTR)p, &d64, s)) Log("  %s", s->Name);
		IMAGEHLP_LINE64 line = { sizeof(IMAGEHLP_LINE64) };
		DWORD d32 = 0;
		if (s_fnLine && s_fnLine(GetCurrentProcess(), (DWORD64)(UINT_PTR)p - 1, &d32, &line))
			Log("  [%s:%u]", line.FileName, (unsigned)line.LineNumber);
		Log("\n");
	}

	static void Stack()
	{
		void* p[48];
		// The SDK targets an older _WIN32_WINNT, so resolve newer APIs at run time.
		typedef USHORT (WINAPI *TCapture)(ULONG, ULONG, PVOID*, PULONG);
		TCapture fn = (TCapture)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlCaptureStackBackTrace");
		USHORT n = fn ? fn(1, 48, p, NULL) : 0;
		for (USHORT i = 0; i < n; ++i) Frame(p[i]);
	}

	static void Shutdown()
	{
		Log("Shutdown() from\n");
		Stack();
		s_fnShutdown();
	}

	static void ShutdownWithMessage(const wchar_t* fmt, ...)
	{
		wchar_t msg[1024] = L"";
		va_list a;
		va_start(a, fmt);
		_vsnwprintf(msg, 1023, fmt, a);
		va_end(a);
		Log("ShutdownWithMessage(\"%ls\") from\n", msg);
		Stack();
		s_fnShutdownMsg(L"%s", msg);
	}

	static LONG CALLBACK OnException(EXCEPTION_POINTERS* e)
	{
		DWORD c = e->ExceptionRecord->ExceptionCode;
		if ((c == 0xC0000005 || c == 0xC000001D || c == 0xC0000094 || c == 0xC0000096 || c == 0xC00000FD)
			&& s_nExceptions++ < 5)
		{
			Log("exception %08x at\n", (unsigned)c);
			Frame(e->ExceptionRecord->ExceptionAddress);
			Stack();
		}
		return EXCEPTION_CONTINUE_SEARCH;
	}

	// Everything installed points into this DLL, so all of it must come out when the DLL unloads.
	// A handler left behind made any later exception jump into freed memory: a crash on quit that
	// Windows blamed on "steamclient.dll_unloaded".
	static PVOID s_pHandler;
	static ILTClient* s_pClient;

	struct Uninstaller
	{
		~Uninstaller()
		{
			if (s_pHandler)
			{
				typedef ULONG (WINAPI *TRemoveVeh)(PVOID);
				TRemoveVeh fn = (TRemoveVeh)GetProcAddress(GetModuleHandleA("kernel32.dll"),
					"RemoveVectoredExceptionHandler");
				if (fn) fn(s_pHandler);
				s_pHandler = NULL;
			}
			if (s_pClient)
			{
				s_pClient->Shutdown = s_fnShutdown;
				s_pClient->ShutdownWithMessage = s_fnShutdownMsg;
				s_pClient = NULL;
			}
		}
	};
	static Uninstaller s_Uninstaller;

	static void Install(ILTClient* pClient)
	{
		if (s_pHandler) return;
		if (!SplitTestEnv("FEAR_SPLIT_LOG", s_szLog, MAX_PATH)) return;
		HMODULE h = LoadLibraryA("dbghelp.dll");
		char szSym[MAX_PATH] = "";
		SplitTestEnv("FEAR_SPLIT_SYMS", szSym, MAX_PATH);
		if (h)
		{
			TSymInit fnInit = (TSymInit)GetProcAddress(h, "SymInitialize");
			if (fnInit && fnInit(GetCurrentProcess(), szSym, TRUE))
			{
				s_fnFrom = (TSymFrom)GetProcAddress(h, "SymFromAddr");
				s_fnLine = (TSymLine)GetProcAddress(h, "SymGetLineFromAddr64");
			}
		}
		s_fnShutdown = pClient->Shutdown;
		s_fnShutdownMsg = pClient->ShutdownWithMessage;
		pClient->Shutdown = Shutdown;
		pClient->ShutdownWithMessage = ShutdownWithMessage;
		typedef PVOID (WINAPI *TAddVeh)(ULONG, LONG (CALLBACK *)(EXCEPTION_POINTERS*));
		TAddVeh fnVeh = (TAddVeh)GetProcAddress(GetModuleHandleA("kernel32.dll"), "AddVectoredExceptionHandler");
		if (fnVeh) s_pHandler = fnVeh(1, OnException);
		s_pClient = pClient;
		Log("diag installed\n");
	}
}
