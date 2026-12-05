// A std::string with the VC 7.1 (MSVCP71) memory layout, only for data that crosses into the
// unchanged engine: allocator byte + padding, 16-byte buffer or pointer, size, capacity.
#pragma once
#include <string>
#include <stdlib.h>
#include <string.h>

class LTVC71String
{
public:
	LTVC71String()
	{
		memset(this, 0, sizeof(*this));
		m_nRes = kSmall - 1;
	}
	LTVC71String(const LTVC71String& other)
	{
		memset(this, 0, sizeof(*this));
		m_nRes = kSmall - 1;
		Set(other.c_str());
	}
	LTVC71String& operator=(const LTVC71String& other)
	{
		if (this != &other) Set(other.c_str());
		return *this;
	}
	LTVC71String& operator=(const char* psz)
	{
		Set(psz);
		return *this;
	}

	const char* c_str() const { return m_nRes >= kSmall ? m_Bx.p : m_Bx.buf; }
	operator std::string() const { return std::string(c_str(), m_nSize); }

	// No destructor on purpose: a long buffer may have come from the engine's MSVCP71 heap.
	// These objects are a few one-off request structs, so the worst case is a tiny leak.

private:
	enum { kSmall = 16 };

	void Set(const char* psz)
	{
		size_t n = psz ? strlen(psz) : 0;
		char* pDest = m_Bx.buf;
		m_nRes = kSmall - 1;
		if (n >= kSmall)
		{
			pDest = (char*)malloc(n + 1);
			if (!pDest) { n = 0; pDest = m_Bx.buf; }
			else { m_Bx.p = pDest; m_nRes = (unsigned)n; }
		}
		if (n) memcpy(pDest, psz, n);
		pDest[n] = 0;
		m_nSize = (unsigned)n;
	}

	unsigned m_nAlloc;
	union { char buf[kSmall]; char* p; } m_Bx;
	unsigned m_nSize;
	unsigned m_nRes;
};

static_assert(sizeof(LTVC71String) == 28, "must match VC 7.1 std::string");
