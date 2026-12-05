// Force-included into every translation unit: headers VC 7.1 pulled in implicitly.
#pragma once
#include <ctype.h>
#include <string.h>
#include <wchar.h>
#include <string>

// The splitscreen test hooks (bots, logs, test messages, test switches) only run when FEAR_SPLIT_*
// environment variables are set, and all of them read the environment here. A release build
// (SPLIT_RELEASE) reads every variable as unset, so none of the hooks can run.
extern "C" __declspec(dllimport) unsigned long __stdcall GetEnvironmentVariableA(const char*, char*, unsigned long);
inline unsigned long SplitTestEnv(const char* pszName, char* pszBuf, unsigned long nSize)
{
#ifdef SPLIT_RELEASE
	(void)pszName;
	if (pszBuf && nSize)
		pszBuf[0] = 0;
	return 0;
#else
	return GetEnvironmentVariableA(pszName, pszBuf, nSize);
#endif
}
