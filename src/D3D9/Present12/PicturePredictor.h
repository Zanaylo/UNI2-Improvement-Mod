#pragma once

#include <d3d12.h>

#include <cstdint>

class IPicturePredictor
{
public:
	virtual ~IPicturePredictor() = default;
	virtual uint32_t PictureSerial() = 0;
	virtual bool Predict(uint32_t shownSerial, float ahead, ID3D12Resource* target) = 0;
};
