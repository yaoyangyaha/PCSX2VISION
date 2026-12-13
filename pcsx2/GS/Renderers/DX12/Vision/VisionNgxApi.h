// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "VisionTypes.h"

#include <windows.h>
#include <cstdint>

struct ID3D11Resource;

#ifdef PCSX2VISION_HAS_NGX_SDK_HEADERS
#pragma warning(push, 0)
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_defs.h>
#include <nvsdk_ngx_defs_dlssg.h>
#pragma warning(pop)
#else

#ifndef NVSDK_CONV
#define NVSDK_CONV __cdecl
#endif

using NVSDK_NGX_Result = unsigned int;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_Success = 0x1u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_Fail = 0xBAD00000u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_FeatureNotSupported = 0xBAD00001u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_PlatformError = 0xBAD00002u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_FeatureAlreadyExists = 0xBAD00003u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_FeatureNotFound = 0xBAD00004u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_InvalidParameter = 0xBAD00005u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_OutOfGPUMemory = 0xBAD00008u;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_UnableToInitializeFeature = 0xBAD0000Cu;
static constexpr NVSDK_NGX_Result NVSDK_NGX_Result_FAIL_OutOfDate = 0xBAD0000Du;

enum NVSDK_NGX_Version : unsigned int
{
	NVSDK_NGX_Version_API = 0x0000015u,
};

enum NVSDK_NGX_EngineType : int
{
	NVSDK_NGX_ENGINE_TYPE_CUSTOM = 0,
	NVSDK_NGX_ENGINE_TYPE_UNREAL = 1,
	NVSDK_NGX_ENGINE_TYPE_UNITY = 2,
};

enum NVSDK_NGX_Logging_Level : int
{
	NVSDK_NGX_LOGGING_LEVEL_OFF = 0,
	NVSDK_NGX_LOGGING_LEVEL_ON = 1,
	NVSDK_NGX_LOGGING_LEVEL_VERBOSE = 2,
};

enum NVSDK_NGX_Feature : int
{
	NVSDK_NGX_Feature_SuperSampling = 1,
	NVSDK_NGX_Feature_FrameGeneration = 11,
};

enum NVSDK_NGX_PerfQuality_Value : int
{
	NVSDK_NGX_PerfQuality_Value_MaxPerf = 0,
	NVSDK_NGX_PerfQuality_Value_Balanced = 1,
	NVSDK_NGX_PerfQuality_Value_MaxQuality = 2,
	NVSDK_NGX_PerfQuality_Value_UltraPerformance = 3,
	NVSDK_NGX_PerfQuality_Value_UltraQuality = 4,
	NVSDK_NGX_PerfQuality_Value_DLAA = 5,
};

enum NVSDK_NGX_DLSS_Feature_Flags : int
{
	NVSDK_NGX_DLSS_Feature_Flags_None = 0,
	NVSDK_NGX_DLSS_Feature_Flags_IsHDR = 1 << 0,
	NVSDK_NGX_DLSS_Feature_Flags_MVLowRes = 1 << 1,
	NVSDK_NGX_DLSS_Feature_Flags_MVJittered = 1 << 2,
	NVSDK_NGX_DLSS_Feature_Flags_DepthInverted = 1 << 3,
	NVSDK_NGX_DLSS_Feature_Flags_AutoExposure = 1 << 6,
};

enum NVSDK_NGX_DLSS_Hint_Render_Preset : unsigned int
{
	NVSDK_NGX_DLSS_Hint_Render_Preset_Default = 0,
	NVSDK_NGX_DLSS_Hint_Render_Preset_K = 11,
	NVSDK_NGX_DLSS_Hint_Render_Preset_L = 12,
	NVSDK_NGX_DLSS_Hint_Render_Preset_M = 13,
};

enum NVSDK_NGX_DLSSG_ResourceFlags : unsigned int
{
	NVSDK_NGX_DLSSG_ResourceFlags_Backbuffer = 1u << 0,
	NVSDK_NGX_DLSSG_ResourceFlags_MVecs = 1u << 1,
	NVSDK_NGX_DLSSG_ResourceFlags_Depth = 1u << 2,
	NVSDK_NGX_DLSSG_ResourceFlags_HUDLess = 1u << 3,
	NVSDK_NGX_DLSSG_ResourceFlags_UI = 1u << 4,
	NVSDK_NGX_DLSSG_ResourceFlags_UIAlpha = 1u << 5,
	NVSDK_NGX_DLSSG_ResourceFlags_BidirectionalDistortionField = 1u << 6,
};

struct NVSDK_NGX_Handle
{
	unsigned int Id;
};

struct NVSDK_NGX_PathListInfo
{
	const wchar_t* const* Path;
	unsigned int Length;
};

struct NVSDK_NGX_LoggingInfo
{
	void(NVSDK_CONV* LoggingCallback)(const char* message, NVSDK_NGX_Logging_Level loggingLevel, NVSDK_NGX_Feature sourceComponent);
	NVSDK_NGX_Logging_Level MinimumLoggingLevel;
	bool DisableOtherLoggingSinks;
};

struct NVSDK_NGX_FeatureCommonInfo
{
	NVSDK_NGX_PathListInfo PathListInfo;
	void* InternalData;
	NVSDK_NGX_LoggingInfo LoggingInfo;
};

// Exact vtable layout matching nvsdk_ngx_params.h.
struct NVSDK_NGX_Parameter
{
	virtual void Set(const char* InName, unsigned long long InValue) = 0;
	virtual void Set(const char* InName, float InValue) = 0;
	virtual void Set(const char* InName, double InValue) = 0;
	virtual void Set(const char* InName, unsigned int InValue) = 0;
	virtual void Set(const char* InName, int InValue) = 0;
	virtual void Set(const char* InName, ID3D11Resource* InValue) = 0;
	virtual void Set(const char* InName, ID3D12Resource* InValue) = 0;
	virtual void Set(const char* InName, void* InValue) = 0;

	virtual NVSDK_NGX_Result Get(const char* InName, unsigned long long* OutValue) const = 0;
	virtual NVSDK_NGX_Result Get(const char* InName, float* OutValue) const = 0;
	virtual NVSDK_NGX_Result Get(const char* InName, double* OutValue) const = 0;
	virtual NVSDK_NGX_Result Get(const char* InName, unsigned int* OutValue) const = 0;
	virtual NVSDK_NGX_Result Get(const char* InName, int* OutValue) const = 0;
	virtual NVSDK_NGX_Result Get(const char* InName, ID3D11Resource** OutValue) const = 0;
	virtual NVSDK_NGX_Result Get(const char* InName, ID3D12Resource** OutValue) const = 0;
	virtual NVSDK_NGX_Result Get(const char* InName, void** OutValue) const = 0;

	virtual void Reset() = 0;
};

using PFN_NVSDK_NGX_ProgressCallback = void(NVSDK_CONV*)(float InCurrentProgress, bool& OutShouldCancel);

// Core & DLSS Super Resolution parameter names
#define NVSDK_NGX_Parameter_Width "Width"
#define NVSDK_NGX_Parameter_Height "Height"
#define NVSDK_NGX_Parameter_OutWidth "OutWidth"
#define NVSDK_NGX_Parameter_OutHeight "OutHeight"
#define NVSDK_NGX_Parameter_PerfQualityValue "PerfQualityValue"
#define NVSDK_NGX_Parameter_Sharpness "Sharpness"
#define NVSDK_NGX_Parameter_Reset "Reset"
#define NVSDK_NGX_Parameter_Color "Color"
#define NVSDK_NGX_Parameter_Output "Output"
#define NVSDK_NGX_Parameter_Depth "Depth"
#define NVSDK_NGX_Parameter_MotionVectors "MotionVectors"
#define NVSDK_NGX_Parameter_Jitter_Offset_X "Jitter.Offset.X"
#define NVSDK_NGX_Parameter_Jitter_Offset_Y "Jitter.Offset.Y"
#define NVSDK_NGX_Parameter_MV_Scale_X "MV.Scale.X"
#define NVSDK_NGX_Parameter_MV_Scale_Y "MV.Scale.Y"
#define NVSDK_NGX_Parameter_CreationNodeMask "CreationNodeMask"
#define NVSDK_NGX_Parameter_VisibilityNodeMask "VisibilityNodeMask"
#define NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags "DLSS.Feature.Create.Flags"
#define NVSDK_NGX_Parameter_DLSS_Enable_Output_Subrects "DLSS.Enable.Output.Subrects"
#define NVSDK_NGX_Parameter_DLSS_Pre_Exposure "DLSS.Pre.Exposure"
#define NVSDK_NGX_Parameter_DLSS_Exposure_Scale "DLSS.Exposure.Scale"
#define NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width "DLSS.Render.Subrect.Dimensions.Width"
#define NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height "DLSS.Render.Subrect.Dimensions.Height"
#define NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA "DLSS.Hint.Render.Preset.DLAA"
#define NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality "DLSS.Hint.Render.Preset.Quality"
#define NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced "DLSS.Hint.Render.Preset.Balanced"
#define NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance "DLSS.Hint.Render.Preset.Performance"
#define NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance "DLSS.Hint.Render.Preset.UltraPerformance"
#define NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality "DLSS.Hint.Render.Preset.UltraQuality"
#define NVSDK_NGX_Parameter_SuperSampling_Available "SuperSampling.Available"
#define NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult "SuperSampling.FeatureInitResult"
#define NVSDK_NGX_Parameter_FrameGeneration_Available "FrameGeneration.Available"
#define NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult "FrameGeneration.FeatureInitResult"
#define NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver "FrameGeneration.NeedsUpdatedDriver"
#define NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMajor "FrameGeneration.MinDriverVersionMajor"
#define NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMinor "FrameGeneration.MinDriverVersionMinor"

// DLSS Frame Generation (DLSS-G) parameter names
#define NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax "DLSSG.MultiFrameCountMax"
#define NVSDK_NGX_DLSSG_Parameter_MultiFrameCount "DLSSG.MultiFrameCount"
#define NVSDK_NGX_DLSSG_Parameter_MultiFrameIndex "DLSSG.MultiFrameIndex"
#define NVSDK_NGX_DLSSG_Parameter_BackbufferFrameID "DLSSG.BackbufferFrameID"
#define NVSDK_NGX_DLSSG_Parameter_Backbuffer "DLSSG.Backbuffer"
#define NVSDK_NGX_DLSSG_Parameter_Depth "DLSSG.Depth"
#define NVSDK_NGX_DLSSG_Parameter_MVecs "DLSSG.MVecs"
#define NVSDK_NGX_DLSSG_Parameter_OutputInterpolated "DLSSG.OutputInterpolated"
#define NVSDK_NGX_DLSSG_Parameter_OutputDisableInterpolation "DLSSG.OutputDisableInterpolation"
#define NVSDK_NGX_DLSSG_Parameter_ResourceAlwaysProvided_Flags "DLSSG.ResourceAlwaysProvided.Flags"
#define NVSDK_NGX_DLSSG_Parameter_ResourceNeverProvided_Flags "DLSSG.ResourceNeverProvided.Flags"
#define NVSDK_NGX_DLSSG_Parameter_Width "DLSSG.Width"
#define NVSDK_NGX_DLSSG_Parameter_Height "DLSSG.Height"
#define NVSDK_NGX_DLSSG_Parameter_NativeBackbufferFormat "DLSSG.NativeBackbufferFormat"
#define NVSDK_NGX_DLSSG_Parameter_RenderWidth "DLSSG.RenderWidth"
#define NVSDK_NGX_DLSSG_Parameter_RenderHeight "DLSSG.RenderHeight"
#define NVSDK_NGX_DLSSG_Parameter_DynamicResolutionScaling "DLSSG.DynamicResolutionScaling"
#define NVSDK_NGX_DLSSG_Parameter_CameraViewToClip "DLSSG.CameraViewToClip"
#define NVSDK_NGX_DLSSG_Parameter_ClipToCameraView "DLSSG.ClipToCameraView"
#define NVSDK_NGX_DLSSG_Parameter_ClipToLensClip "DLSSG.ClipToLensClip"
#define NVSDK_NGX_DLSSG_Parameter_ClipToPrevClip "DLSSG.ClipToPrevClip"
#define NVSDK_NGX_DLSSG_Parameter_PrevClipToClip "DLSSG.PrevClipToClip"
#define NVSDK_NGX_DLSSG_Parameter_JitterOffset "DLSSG.JitterOffset"
#define NVSDK_NGX_DLSSG_Parameter_MvecScale "DLSSG.MvecScale"
#define NVSDK_NGX_DLSSG_Parameter_CameraNear "DLSSG.CameraNear"
#define NVSDK_NGX_DLSSG_Parameter_CameraFar "DLSSG.CameraFar"
#define NVSDK_NGX_DLSSG_Parameter_CameraFOV "DLSSG.CameraFOV"
#define NVSDK_NGX_DLSSG_Parameter_CameraAspectRatio "DLSSG.CameraAspectRatio"
#define NVSDK_NGX_DLSSG_Parameter_CameraUp "DLSSG.CameraUp"
#define NVSDK_NGX_DLSSG_Parameter_CameraRight "DLSSG.CameraRight"
#define NVSDK_NGX_DLSSG_Parameter_CameraFwd "DLSSG.CameraFwd"
#define NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR "DLSSG.ColorBuffersHDR"
#define NVSDK_NGX_DLSSG_Parameter_DepthInverted "DLSSG.DepthInverted"
#define NVSDK_NGX_DLSSG_Parameter_CameraMotionIncluded "DLSSG.CameraMotionIncluded"
#define NVSDK_NGX_DLSSG_Parameter_Reset "DLSSG.Reset"
#define NVSDK_NGX_DLSSG_Parameter_AutomodeOverrideReset "DLSSG.AutomodeOverrideReset"
#define NVSDK_NGX_DLSSG_Parameter_NotRenderingGameFrames "DLSSG.NotRenderingGameFrames"
#define NVSDK_NGX_DLSSG_Parameter_OrthoProjection "DLSSG.OrthoProjection"
#define NVSDK_NGX_DLSSG_Parameter_MotionVectorsDilated "DLSSG.MotionVectorsDilated"
#define NVSDK_NGX_DLSSG_Parameter_MotionVectorsInvalidValue "DLSSG.MotionVectorsInvalidValue"
#define NVSDK_NGX_DLSSG_Parameter_MenuDetectionEnabled "DLSSG.MenuDetectionEnabled"
#define NVSDK_NGX_DLSSG_Parameter_BackbufferSubrectSize "DLSSG.BackbufferSubrectSize"
#define NVSDK_NGX_DLSSG_Parameter_OutputInterpolatedSubrectSize "DLSSG.OutputInterpolatedSubrectSize"
#define NVSDK_NGX_DLSSG_Parameter_MVecsSubrectSize "DLSSG.MVecsSubrectSize"
#define NVSDK_NGX_DLSSG_Parameter_DepthSubrectSize "DLSSG.DepthSubrectSize"

#endif // PCSX2VISION_HAS_NGX_SDK_HEADERS

namespace Vision
{
	struct VisionNgxFunctions
	{
		using PFN_InitProjectID = NVSDK_NGX_Result(NVSDK_CONV*)(
			const char* InProjectId,
			NVSDK_NGX_EngineType InEngineType,
			const char* InEngineVersion,
			const wchar_t* InApplicationDataPath,
			ID3D12Device* InDevice,
			NVSDK_NGX_Version InSDKVersion,
			const NVSDK_NGX_FeatureCommonInfo* InFeatureInfo);
		using PFN_InitExt = NVSDK_NGX_Result(NVSDK_CONV*)(
			unsigned long long InApplicationId,
			const wchar_t* InApplicationDataPath,
			ID3D12Device* InDevice,
			NVSDK_NGX_Version InSDKVersion,
			const NVSDK_NGX_FeatureCommonInfo* InFeatureInfo);
		using PFN_Shutdown = NVSDK_NGX_Result(NVSDK_CONV*)();
		using PFN_AllocateParameters = NVSDK_NGX_Result(NVSDK_CONV*)(NVSDK_NGX_Parameter** OutParameters);
		using PFN_GetCapabilityParameters = NVSDK_NGX_Result(NVSDK_CONV*)(NVSDK_NGX_Parameter** OutParameters);
		using PFN_DestroyParameters = NVSDK_NGX_Result(NVSDK_CONV*)(NVSDK_NGX_Parameter* InParameters);
		using PFN_CreateFeature = NVSDK_NGX_Result(NVSDK_CONV*)(
			ID3D12GraphicsCommandList* InCmdList,
			NVSDK_NGX_Feature InFeatureID,
			NVSDK_NGX_Parameter* InParameters,
			NVSDK_NGX_Handle** OutHandle);
		using PFN_EvaluateFeature = NVSDK_NGX_Result(NVSDK_CONV*)(
			ID3D12GraphicsCommandList* InCmdList,
			const NVSDK_NGX_Handle* InFeatureHandle,
			const NVSDK_NGX_Parameter* InParameters,
			PFN_NVSDK_NGX_ProgressCallback InCallback);
		using PFN_ReleaseFeature = NVSDK_NGX_Result(NVSDK_CONV*)(NVSDK_NGX_Handle* InHandle);

		PFN_InitProjectID InitProjectID = nullptr;
		PFN_InitExt InitExt = nullptr;
		PFN_Shutdown Shutdown = nullptr;
		PFN_AllocateParameters AllocateParameters = nullptr;
		PFN_GetCapabilityParameters GetCapabilityParameters = nullptr;
		PFN_DestroyParameters DestroyParameters = nullptr;
		PFN_CreateFeature CreateFeature = nullptr;
		PFN_EvaluateFeature EvaluateFeature = nullptr;
		PFN_ReleaseFeature ReleaseFeature = nullptr;

		bool IsLoaded() const
		{
			return (InitProjectID || InitExt) && Shutdown && AllocateParameters && GetCapabilityParameters &&
			       DestroyParameters && CreateFeature && EvaluateFeature && ReleaseFeature;
		}
	};
} // namespace Vision
