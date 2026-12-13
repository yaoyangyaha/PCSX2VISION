// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "VisionTypes.h"

#include <windows.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#ifdef PCSX2VISION_HAS_FFX_SDK_HEADERS
#include <ffx_api.h>
#include <ffx_api_loader.h>
#include <ffx_api_types.h>
#include <ffx_upscale.h>
#include <ffx_framegeneration.h>
#include <dx12/ffx_api_dx12.h>
#include <dx12/ffx_api_framegeneration_dx12.h>
#else

typedef void* ffxContext;
typedef uint32_t ffxReturnCode_t;
typedef uint64_t ffxStructType_t;

static constexpr ffxReturnCode_t FFX_API_RETURN_OK = 0;
static constexpr ffxReturnCode_t FFX_API_RETURN_ERROR = 1;
static constexpr ffxReturnCode_t FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE = 2;
static constexpr ffxReturnCode_t FFX_API_RETURN_ERROR_RUNTIME_ERROR = 3;
static constexpr ffxReturnCode_t FFX_API_RETURN_NO_PROVIDER = 4;
static constexpr ffxReturnCode_t FFX_API_RETURN_ERROR_MEMORY = 5;
static constexpr ffxReturnCode_t FFX_API_RETURN_ERROR_PARAMETER = 6;
static constexpr ffxReturnCode_t FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE = 7;

static constexpr uint32_t FFX_API_MESSAGE_TYPE_ERROR = 0;
static constexpr uint32_t FFX_API_MESSAGE_TYPE_WARNING = 1;

static constexpr ffxStructType_t FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12 = 0x00000002ull;
static constexpr ffxStructType_t FFX_API_QUERY_DESC_TYPE_GET_VERSIONS = 0x00000004ull;
static constexpr ffxStructType_t FFX_API_DESC_TYPE_OVERRIDE_VERSION = 0x00000005ull;
static constexpr ffxStructType_t FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION = 0x00000006ull;

static constexpr ffxStructType_t FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE = 0x00010000ull;
static constexpr ffxStructType_t FFX_API_DISPATCH_DESC_TYPE_UPSCALE = 0x00010001ull;
static constexpr ffxStructType_t FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION = 0x0001000bull;

static constexpr ffxStructType_t FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION = 0x00020001ull;
static constexpr ffxStructType_t FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION = 0x00020002ull;
static constexpr ffxStructType_t FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION = 0x00020003ull;
static constexpr ffxStructType_t FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE = 0x00020004ull;
static constexpr ffxStructType_t FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO = 0x0002000aull;
static constexpr ffxStructType_t FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2 = 0x0002000cull;
static constexpr ffxStructType_t FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION = 0x0002000eull;

static constexpr uint32_t FFX_UPSCALER_VERSION = (4u << 22) | (1u << 12) | 2u;
static constexpr uint32_t FFX_FRAMEGENERATION_VERSION = (4u << 22) | (0u << 12) | 2u;

static constexpr uint32_t FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE = (1u << 0);
static constexpr uint32_t FFX_UPSCALE_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS = (1u << 1);

static constexpr uint32_t FFX_FRAMEGENERATION_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS = (1u << 1);
static constexpr uint32_t FFX_FRAMEGENERATION_ENABLE_HIGH_DYNAMIC_RANGE = (1u << 5);
static constexpr uint32_t FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY = (1u << 3);

enum FfxApiSurfaceFormat : uint32_t
{
	FFX_API_SURFACE_FORMAT_UNKNOWN = 0,
	FFX_API_SURFACE_FORMAT_R32G32B32A32_FLOAT = 3,
	FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT = 4,
	FFX_API_SURFACE_FORMAT_R32_FLOAT = 28,
	FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM = 10,
	FFX_API_SURFACE_FORMAT_R8G8B8A8_SRGB = 12,
	FFX_API_SURFACE_FORMAT_B8G8R8A8_UNORM = 14,
	FFX_API_SURFACE_FORMAT_R11G11B10_FLOAT = 16,
	FFX_API_SURFACE_FORMAT_R10G10B10A2_UNORM = 17,
	FFX_API_SURFACE_FORMAT_R16G16_FLOAT = 18,
};

enum FfxApiResourceType : uint32_t
{
	FFX_API_RESOURCE_TYPE_BUFFER = 0,
	FFX_API_RESOURCE_TYPE_TEXTURE1D = 1,
	FFX_API_RESOURCE_TYPE_TEXTURE2D = 2,
	FFX_API_RESOURCE_TYPE_TEXTURE3D = 3,
};

enum FfxApiResourceUsage : uint32_t
{
	FFX_API_RESOURCE_USAGE_READ_ONLY = 0,
	FFX_API_RESOURCE_USAGE_RENDERTARGET = (1u << 0),
	FFX_API_RESOURCE_USAGE_UAV = (1u << 1),
};

enum FfxApiResourceStates : uint32_t
{
	FFX_API_RESOURCE_STATE_COMMON = (1u << 0),
	FFX_API_RESOURCE_STATE_UNORDERED_ACCESS = (1u << 1),
	FFX_API_RESOURCE_STATE_COMPUTE_READ = (1u << 2),
	FFX_API_RESOURCE_STATE_PIXEL_READ = (1u << 3),
	FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ = (FFX_API_RESOURCE_STATE_PIXEL_READ | FFX_API_RESOURCE_STATE_COMPUTE_READ),
};

enum FfxApiBackbufferTransferFunction : uint32_t
{
	FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB = 0,
	FFX_API_BACKBUFFER_TRANSFER_FUNCTION_PQ = 1,
	FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SCRGB = 2,
};

struct ffxApiHeader
{
	ffxStructType_t type;
	ffxApiHeader* pNext;
};

struct ffxAllocationCallbacks
{
	void* pUserData;
	void* (*alloc)(void* pUserData, uint64_t size);
	void (*dealloc)(void* pUserData, void* pMem);
};

typedef void (*ffxApiMessage)(uint32_t type, const wchar_t* message);

struct FfxApiDimensions2D
{
	uint32_t width;
	uint32_t height;
};

struct FfxApiFloatCoords2D
{
	float x;
	float y;
};

struct FfxApiRect2D
{
	int32_t left;
	int32_t top;
	int32_t width;
	int32_t height;
};

struct FfxApiResourceDescription
{
	uint32_t type;
	uint32_t format;
	uint32_t width;
	uint32_t height;
	uint32_t depth;
	uint32_t mipCount;
	uint32_t flags;
	uint32_t usage;
};

struct FfxApiResource
{
	void* resource;
	FfxApiResourceDescription description;
	uint32_t state;
};

struct ffxCreateBackendDX12Desc
{
	ffxApiHeader header;
	ID3D12Device* device;
};

struct ffxQueryDescGetVersions
{
	ffxApiHeader header;
	uint64_t createDescType;
	void* device;
	uint64_t* outputCount;
	uint64_t* versionIds;
	const char** versionNames;
};

struct ffxOverrideVersion
{
	ffxApiHeader header;
	uint64_t versionId;
};

struct ffxQueryGetProviderVersion
{
	ffxApiHeader header;
	uint64_t versionId;
	const char* versionName;
};

struct ffxCreateContextDescUpscaleVersion
{
	ffxApiHeader header;
	uint32_t version;
};

struct ffxCreateContextDescUpscale
{
	ffxApiHeader header;
	uint32_t flags;
	FfxApiDimensions2D maxRenderSize;
	FfxApiDimensions2D maxUpscaleSize;
	ffxApiMessage fpMessage;
};

struct ffxDispatchDescUpscale
{
	ffxApiHeader header;
	void* commandList;
	FfxApiResource color;
	FfxApiResource depth;
	FfxApiResource motionVectors;
	FfxApiResource exposure;
	FfxApiResource reactive;
	FfxApiResource transparencyAndComposition;
	FfxApiResource output;
	FfxApiFloatCoords2D jitterOffset;
	FfxApiFloatCoords2D motionVectorScale;
	FfxApiDimensions2D renderSize;
	FfxApiDimensions2D upscaleSize;
	bool enableSharpening;
	float sharpness;
	float frameTimeDelta;
	float preExposure;
	bool reset;
	float cameraNear;
	float cameraFar;
	float cameraFovAngleVertical;
	float viewSpaceToMetersFactor;
	uint32_t flags;
};

struct ffxCreateContextDescFrameGenerationVersion
{
	ffxApiHeader header;
	uint32_t version;
};

struct ffxCreateContextDescFrameGeneration
{
	ffxApiHeader header;
	uint32_t flags;
	FfxApiDimensions2D displaySize;
	FfxApiDimensions2D maxRenderSize;
	uint32_t backBufferFormat;
};

typedef ffxReturnCode_t (*ffxApiPresentCallbackFunc)(ffxApiHeader* params, void* pUserCtx);
typedef ffxReturnCode_t (*ffxApiFrameGenerationDispatchFunc)(ffxApiHeader* params, void* pUserCtx);

struct ffxConfigureDescFrameGeneration
{
	ffxApiHeader header;
	void* swapChain;
	ffxApiPresentCallbackFunc presentCallback;
	void* presentCallbackUserContext;
	ffxApiFrameGenerationDispatchFunc frameGenerationCallback;
	void* frameGenerationCallbackUserContext;
	bool frameGenerationEnabled;
	bool allowAsyncWorkloads;
	FfxApiResource HUDLessColor;
	uint32_t flags;
	bool onlyPresentGenerated;
	FfxApiRect2D generationRect;
	uint64_t frameID;
};

struct ffxDispatchDescFrameGenerationPrepare
{
	ffxApiHeader header;
	uint64_t frameID;
	uint32_t flags;
	void* commandList;
	FfxApiDimensions2D renderSize;
	FfxApiFloatCoords2D jitterOffset;
	FfxApiFloatCoords2D motionVectorScale;
	float frameTimeDelta;
	bool unused_reset;
	float cameraNear;
	float cameraFar;
	float cameraFovAngleVertical;
	float viewSpaceToMetersFactor;
	FfxApiResource depth;
	FfxApiResource motionVectors;
};

struct ffxDispatchDescFrameGenerationPrepareCameraInfo
{
	ffxApiHeader header;
	float cameraPosition[3];
	float cameraUp[3];
	float cameraRight[3];
	float cameraForward[3];
};

struct ffxDispatchDescFrameGenerationPrepareV2
{
	ffxApiHeader header;
	uint64_t frameID;
	uint32_t flags;
	void* commandList;
	FfxApiDimensions2D renderSize;
	FfxApiFloatCoords2D jitterOffset;
	FfxApiFloatCoords2D motionVectorScale;
	float frameTimeDelta;
	bool reset;
	float cameraNear;
	float cameraFar;
	float cameraFovAngleVertical;
	float viewSpaceToMetersFactor;
	FfxApiResource depth;
	FfxApiResource motionVectors;
	float cameraPosition[3];
	float cameraUp[3];
	float cameraRight[3];
	float cameraForward[3];
};

struct ffxDispatchDescFrameGeneration
{
	ffxApiHeader header;
	void* commandList;
	FfxApiResource presentColor;
	FfxApiResource outputs[4];
	uint32_t numGeneratedFrames;
	bool reset;
	uint32_t backbufferTransferFunction;
	float minMaxLuminance[2];
	FfxApiRect2D generationRect;
	uint64_t frameID;
};

typedef ffxReturnCode_t (*PfnFfxCreateContext)(ffxContext* context, ffxApiHeader* desc, const ffxAllocationCallbacks* memCb);
typedef ffxReturnCode_t (*PfnFfxDestroyContext)(ffxContext* context, const ffxAllocationCallbacks* memCb);
typedef ffxReturnCode_t (*PfnFfxConfigure)(ffxContext* context, const ffxApiHeader* desc);
typedef ffxReturnCode_t (*PfnFfxQuery)(ffxContext* context, ffxApiHeader* desc);
typedef ffxReturnCode_t (*PfnFfxDispatch)(ffxContext* context, const ffxApiHeader* desc);

struct ffxFunctions
{
	PfnFfxCreateContext CreateContext = nullptr;
	PfnFfxDestroyContext DestroyContext = nullptr;
	PfnFfxConfigure Configure = nullptr;
	PfnFfxQuery Query = nullptr;
	PfnFfxDispatch Dispatch = nullptr;
};

inline void ffxLoadFunctions(ffxFunctions* pFunctions, HMODULE module)
{
	if (!pFunctions)
		return;
	*pFunctions = {};
	if (!module)
		return;
	pFunctions->CreateContext = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(module, "ffxCreateContext"));
	pFunctions->DestroyContext = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(module, "ffxDestroyContext"));
	pFunctions->Configure = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(module, "ffxConfigure"));
	pFunctions->Query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(module, "ffxQuery"));
	pFunctions->Dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(module, "ffxDispatch"));
}

#endif // PCSX2VISION_HAS_FFX_SDK_HEADERS

namespace Vision
{
	struct FfxSemver
	{
		uint32_t major = 0;
		uint32_t minor = 0;
		uint32_t patch = 0;
		bool valid = false;
	};

	inline FfxSemver ParseFfxSemver(std::string_view name)
	{
		size_t i = 0;
		const auto parse_number = [&](uint32_t& out_value) {
			if (i >= name.size() || name[i] < '0' || name[i] > '9')
				return false;
			uint64_t parsed = 0;
			while (i < name.size() && name[i] >= '0' && name[i] <= '9')
			{
				parsed = parsed * 10 + static_cast<uint64_t>(name[i] - '0');
				if (parsed > 0xFFFFFFFFu)
					return false;
				++i;
			}
			out_value = static_cast<uint32_t>(parsed);
			return true;
		};

		FfxSemver parsed{};
		if (!parse_number(parsed.major))
			return {};
		if (i >= name.size() || name[i] != '.')
			return {};
		++i;
		if (!parse_number(parsed.minor))
			return {};
		if (i < name.size() && name[i] == '.')
		{
			++i;
			if (!parse_number(parsed.patch))
				return {};
		}
		parsed.valid = true;
		return parsed;
	}

	inline bool MatchesFsrVersion(std::string_view name, FSRVersion mode)
	{
		switch (mode)
		{
			case FSRVersion::FSR31:
			{
				const FfxSemver v = ParseFfxSemver(name);
				return v.valid && v.major == 3 && v.minor == 1;
			}
			case FSRVersion::FSR4:
			{
				const FfxSemver v = ParseFfxSemver(name);
				return v.valid && v.major == 4;
			}
			case FSRVersion::Auto:
			default:
				return !name.empty();
		}
	}

	inline std::vector<size_t> RankedFfxProviderIndices(const std::vector<std::string>& names, FSRVersion mode)
	{
		struct Entry
		{
			size_t index = 0;
			FfxSemver version;
		};

		std::vector<Entry> parsed;
		std::vector<Entry> unversioned;
		for (size_t i = 0; i < names.size(); ++i)
		{
			if (!MatchesFsrVersion(names[i], mode))
				continue;
			const FfxSemver v = ParseFfxSemver(names[i]);
			if (v.valid)
				parsed.push_back({i, v});
			else
				unversioned.push_back({i, v});
		}

		std::stable_sort(parsed.begin(), parsed.end(), [](const Entry& a, const Entry& b) {
			if (a.version.major != b.version.major)
				return a.version.major > b.version.major;
			if (a.version.minor != b.version.minor)
				return a.version.minor > b.version.minor;
			return a.version.patch > b.version.patch;
		});

		std::vector<size_t> order;
		order.reserve(parsed.size() + unversioned.size());
		for (const Entry& e : parsed)
			order.push_back(e.index);
		for (const Entry& e : unversioned)
			order.push_back(e.index);
		return order;
	}
} // namespace Vision
