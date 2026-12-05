// The SDK's .rc files include afxres.h from MFC, which Build Tools lacks. winres.h is enough.
#include <winres.h>
#ifndef IDC_STATIC
#define IDC_STATIC -1
#endif
