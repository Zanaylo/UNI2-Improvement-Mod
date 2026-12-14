#pragma once

#include <Unknwn.h>

#include <cstdint>

struct __declspec(uuid("2be7ae35-b662-4762-b360-01ded29b3ea6")) __declspec(novtable) IBufferContent : public IUnknown
{
	virtual uint32_t STDMETHODCALLTYPE WriteCount() = 0;
	virtual const uint8_t* STDMETHODCALLTYPE Bytes() = 0;
	virtual UINT STDMETHODCALLTYPE ByteCount() = 0;
};
