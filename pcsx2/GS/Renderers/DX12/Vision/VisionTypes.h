// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include <cstdint>

#if __has_include(<directx/d3d12.h>)
#include <directx/d3d12.h>
#else
#include <d3d12.h>
#endif

namespace Vision
{
	enum class SRMode : uint8_t
	{
		Disabled = 0,
		DLSS = 1,
		FSR = 2,
	};

	enum class SRQuality : uint8_t
	{
		NativeAA = 0,
		Quality = 1,
		Balanced = 2,
		Performance = 3,
		UltraPerformance = 4,
	};

	enum class DLSSModel : uint8_t
	{
		PresetK = 0, // DLSS 4 Transformer
		PresetM = 1, // DLSS 4.5 Transformer
		PresetL = 2, // DLSS 4.5 Ultra Performance
	};

	enum class FSRVersion : uint8_t
	{
		Auto = 0,
		FSR31 = 1,
		FSR4 = 2,
	};

	enum class FGMode : uint8_t
	{
		Disabled = 0,
		DLSS = 1,
		FSR = 2,
	};

	enum class OpticalFlowMode : uint8_t
	{
		Auto = 0,
		NVOF = 1,
		ComputeShader = 2,
		Disabled = 3,
	};

	using LogCallback = void (*)(bool is_error, const char* tag, const char* message);

	inline void EmitLog(LogCallback cb, bool is_error, const char* tag, const char* message)
	{
		if (cb)
			cb(is_error, tag, message);
	}
} // namespace Vision
