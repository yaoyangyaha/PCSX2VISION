// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "VisionDlssBackend.h"

#include <algorithm>
#include <cstdio>

namespace Vision
{
	namespace
	{
		__declspec(noinline) NVSDK_NGX_Result CallCreateFeature(
			VisionNgxFunctions::PFN_CreateFeature fn,
			ID3D12GraphicsCommandList* cmd_list,
			NVSDK_NGX_Feature feature,
			NVSDK_NGX_Parameter* params,
			NVSDK_NGX_Handle** handle,
			uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(cmd_list, feature, params, handle);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		__declspec(noinline) NVSDK_NGX_Result CallEvaluateFeature(
			VisionNgxFunctions::PFN_EvaluateFeature fn,
			ID3D12GraphicsCommandList* cmd_list,
			const NVSDK_NGX_Handle* handle,
			const NVSDK_NGX_Parameter* params,
			uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(cmd_list, handle, params, nullptr);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		__declspec(noinline) NVSDK_NGX_Result CallReleaseFeature(
			VisionNgxFunctions::PFN_ReleaseFeature fn, NVSDK_NGX_Handle* handle, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(handle);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		NVSDK_NGX_PerfQuality_Value MapPerfQuality(SRQuality quality)
		{
			switch (quality)
			{
				case SRQuality::NativeAA:
					return NVSDK_NGX_PerfQuality_Value_DLAA;
				case SRQuality::Quality:
					return NVSDK_NGX_PerfQuality_Value_MaxQuality;
				case SRQuality::Balanced:
					return NVSDK_NGX_PerfQuality_Value_Balanced;
				case SRQuality::Performance:
					return NVSDK_NGX_PerfQuality_Value_MaxPerf;
				case SRQuality::UltraPerformance:
					return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
				default:
					return NVSDK_NGX_PerfQuality_Value_MaxQuality;
			}
		}

		unsigned int MapRenderPreset(DLSSModel model)
		{
			switch (model)
			{
				case DLSSModel::PresetM:
					return static_cast<unsigned int>(NVSDK_NGX_DLSS_Hint_Render_Preset_M);
				case DLSSModel::PresetL:
					return static_cast<unsigned int>(NVSDK_NGX_DLSS_Hint_Render_Preset_L);
				case DLSSModel::PresetK:
				default:
					return static_cast<unsigned int>(NVSDK_NGX_DLSS_Hint_Render_Preset_K);
			}
		}

		void SetFloatArray(NVSDK_NGX_Parameter* params, const char* prefix, const float* values, unsigned int count)
		{
			for (unsigned int i = 0; i < count; ++i)
			{
				char key[96]{};
				std::snprintf(key, sizeof(key), "%s.%u", prefix, i);
				params->Set(key, values[i]);
			}
		}

		void SetMatrix4x4(NVSDK_NGX_Parameter* params, const char* prefix, const float m[4][4])
		{
			for (unsigned int r = 0; r < 4; ++r)
			{
				for (unsigned int c = 0; c < 4; ++c)
				{
					char key[96]{};
					std::snprintf(key, sizeof(key), "%s.%u", prefix, r * 4 + c);
					params->Set(key, m[r][c]);
				}
			}
		}

		void SetUIntPair(NVSDK_NGX_Parameter* params, const char* prefix, unsigned int x, unsigned int y)
		{
			char kx[96]{};
			char ky[96]{};
			std::snprintf(kx, sizeof(kx), "%s.X", prefix);
			std::snprintf(ky, sizeof(ky), "%s.Y", prefix);
			params->Set(kx, x);
			params->Set(ky, y);
		}
	} // namespace

	VisionDlssSr::~VisionDlssSr()
	{
		Release();
	}

	bool VisionDlssSr::Create(VisionNgxCore& core,
		ID3D12GraphicsCommandList* cmd_list,
		NVSDK_NGX_Parameter* params,
		const CreateDesc& desc,
		LogCallback log_cb)
	{
		Release();
		m_log = log_cb;
		m_funcs = core.Functions();

		if (!core.IsInitialized() || !cmd_list || !params || !m_funcs.IsLoaded())
			return false;

		if (desc.input_width == 0 || desc.input_height == 0 || desc.output_width == 0 || desc.output_height == 0)
			return false;

		m_in_width = desc.input_width;
		m_in_height = desc.input_height;
		m_out_width = desc.output_width;
		m_out_height = desc.output_height;

		const bool native_aa = (desc.quality == SRQuality::NativeAA);
		if (!native_aa && desc.input_width == desc.output_width && desc.input_height == desc.output_height)
		{
			m_bypass = true;
			EmitLog(m_log, false, "Vision-DLSS-SR", "1:1 resolution matched without NativeAA; using bypass.");
			return true;
		}
		if (native_aa && (desc.input_width != desc.output_width || desc.input_height != desc.output_height))
			return false;

		m_bypass = false;

		const unsigned int flags = static_cast<unsigned int>(
			NVSDK_NGX_DLSS_Feature_Flags_IsHDR |
			NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
			NVSDK_NGX_DLSS_Feature_Flags_AutoExposure);
		const unsigned int preset = MapRenderPreset(desc.model);

		NVSDK_NGX_PerfQuality_Value perf_quality = MapPerfQuality(desc.quality);
		if (!native_aa)
		{
			const float scale = (std::max)(
				static_cast<float>(desc.output_width) / static_cast<float>(desc.input_width),
				static_cast<float>(desc.output_height) / static_cast<float>(desc.input_height));
			if (scale >= 2.4f)
				perf_quality = NVSDK_NGX_PerfQuality_Value_UltraPerformance;
			else if (scale >= 1.85f)
				perf_quality = NVSDK_NGX_PerfQuality_Value_MaxPerf;
			else if (scale >= 1.60f)
				perf_quality = NVSDK_NGX_PerfQuality_Value_Balanced;
			else
				perf_quality = NVSDK_NGX_PerfQuality_Value_MaxQuality;
		}

		params->Set(NVSDK_NGX_Parameter_CreationNodeMask, 1u);
		params->Set(NVSDK_NGX_Parameter_VisibilityNodeMask, 1u);
		params->Set(NVSDK_NGX_Parameter_Width, static_cast<unsigned int>(desc.input_width));
		params->Set(NVSDK_NGX_Parameter_Height, static_cast<unsigned int>(desc.input_height));
		params->Set(NVSDK_NGX_Parameter_OutWidth, static_cast<unsigned int>(desc.output_width));
		params->Set(NVSDK_NGX_Parameter_OutHeight, static_cast<unsigned int>(desc.output_height));
		params->Set(NVSDK_NGX_Parameter_PerfQualityValue, static_cast<int>(perf_quality));
		params->Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags, static_cast<int>(flags));
		params->Set(NVSDK_NGX_Parameter_DLSS_Enable_Output_Subrects, 0);

		for (const char* hint : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA,
				 NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
				 NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
				 NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
				 NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance,
				 NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality})
		{
			params->Set(hint, preset);
		}

		uint32_t seh_code = 0;
		const NVSDK_NGX_Result result =
			CallCreateFeature(m_funcs.CreateFeature, cmd_list, NVSDK_NGX_Feature_SuperSampling, params, &m_handle, seh_code);
		m_create_result = static_cast<uint64_t>(result);

		char msg[192]{};
		std::snprintf(msg, sizeof(msg), "Create DLSS-SR %ux%u -> %ux%u%s preset=%u result=%s seh=0x%X",
			desc.input_width, desc.input_height, desc.output_width, desc.output_height, native_aa ? " (DLAA)" : "",
			preset, VisionNgxCore::ResultToString(m_create_result).c_str(), seh_code);
		EmitLog(m_log, result != NVSDK_NGX_Result_Success, "Vision-DLSS-SR", msg);

		if (result != NVSDK_NGX_Result_Success || !m_handle)
		{
			int init_res = 0;
			params->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &init_res);
			char detail[128]{};
			std::snprintf(detail, sizeof(detail), "DLSS-SR FeatureInitResult=0x%X", static_cast<unsigned>(init_res));
			EmitLog(m_log, true, "Vision-DLSS-SR", detail);
			m_handle = nullptr;
			return false;
		}

		return true;
	}

	void VisionDlssSr::Release()
	{
		if (m_handle && m_funcs.ReleaseFeature)
		{
			uint32_t seh = 0;
			CallReleaseFeature(m_funcs.ReleaseFeature, m_handle, seh);
			m_handle = nullptr;
		}
		m_bypass = false;
	}

	bool VisionDlssSr::Evaluate(ID3D12GraphicsCommandList* cmd_list, NVSDK_NGX_Parameter* params, const EvalDesc& desc)
	{
		if (m_bypass)
			return true;
		if (!m_handle || !cmd_list || !params || !desc.color || !desc.output || !desc.depth || !desc.motion_vectors)
			return false;

		params->Set(NVSDK_NGX_Parameter_Color, desc.color);
		params->Set(NVSDK_NGX_Parameter_Output, desc.output);
		params->Set(NVSDK_NGX_Parameter_Depth, desc.depth);
		params->Set(NVSDK_NGX_Parameter_MotionVectors, desc.motion_vectors);
		params->Set(NVSDK_NGX_Parameter_Jitter_Offset_X, 0.0f);
		params->Set(NVSDK_NGX_Parameter_Jitter_Offset_Y, 0.0f);
		params->Set(NVSDK_NGX_Parameter_Sharpness, desc.sharpness);
		params->Set(NVSDK_NGX_Parameter_Reset, desc.reset ? 1 : 0);
		params->Set(NVSDK_NGX_Parameter_MV_Scale_X, 1.0f);
		params->Set(NVSDK_NGX_Parameter_MV_Scale_Y, 1.0f);
		params->Set(NVSDK_NGX_Parameter_DLSS_Pre_Exposure, 1.0f);
		params->Set(NVSDK_NGX_Parameter_DLSS_Exposure_Scale, 1.0f);
		params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width, static_cast<unsigned int>(m_in_width));
		params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height, static_cast<unsigned int>(m_in_height));

		uint32_t seh_code = 0;
		const NVSDK_NGX_Result result = CallEvaluateFeature(m_funcs.EvaluateFeature, cmd_list, m_handle, params, seh_code);
		if (result != NVSDK_NGX_Result_Success || seh_code != 0)
		{
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "Evaluate DLSS-SR failed result=%s seh=0x%X",
				VisionNgxCore::ResultToString(static_cast<uint64_t>(result)).c_str(), seh_code);
			EmitLog(m_log, true, "Vision-DLSS-SR", msg);
			return false;
		}
		return true;
	}

	VisionDlssFg::~VisionDlssFg()
	{
		Release();
	}

	bool VisionDlssFg::QueryCapability(VisionNgxCore& core, Capability& out_caps, LogCallback log_cb)
	{
		out_caps = {};
		if (!core.IsInitialized())
			return false;

		NVSDK_NGX_Parameter* cap_params = core.GetCapabilityParameters();
		if (!cap_params)
		{
			EmitLog(log_cb, true, "Vision-DLSS-FG", "GetCapabilityParameters failed.");
			return false;
		}

		unsigned long long avail_ull = 0;
		int avail_i = 0;
		const NVSDK_NGX_Result g1 = cap_params->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &avail_ull);
		const NVSDK_NGX_Result g2 = cap_params->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &avail_i);
		out_caps.available =
			(g1 == NVSDK_NGX_Result_Success && avail_ull != 0) || (g2 == NVSDK_NGX_Result_Success && avail_i != 0);

		unsigned long long init_res = 0;
		if (cap_params->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &init_res) == NVSDK_NGX_Result_Success)
			out_caps.feature_init_result = static_cast<int64_t>(init_res);

		int needs_driver = 0;
		if (cap_params->Get(NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &needs_driver) == NVSDK_NGX_Result_Success)
			out_caps.needs_updated_driver = (needs_driver != 0);

		unsigned long long mf_max = 0;
		int mf_max_i = 0;
		if (cap_params->Get(NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &mf_max) == NVSDK_NGX_Result_Success)
			out_caps.multi_frame_count_max = static_cast<uint32_t>(mf_max);
		else if (cap_params->Get(NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &mf_max_i) == NVSDK_NGX_Result_Success && mf_max_i > 0)
			out_caps.multi_frame_count_max = static_cast<uint32_t>(mf_max_i);

		if (out_caps.available && out_caps.multi_frame_count_max == 0)
			out_caps.multi_frame_count_max = 1;

		core.DestroyParameters(cap_params);

		char msg[192]{};
		std::snprintf(msg, sizeof(msg), "DLSS-G Capability: available=%d multiFrameMax=%u needsUpdatedDriver=%d initRes=0x%llX",
			out_caps.available ? 1 : 0, out_caps.multi_frame_count_max, out_caps.needs_updated_driver ? 1 : 0,
			static_cast<unsigned long long>(out_caps.feature_init_result));
		EmitLog(log_cb, !out_caps.available, "Vision-DLSS-FG", msg);
		return out_caps.available;
	}

	bool VisionDlssFg::Create(VisionNgxCore& core,
		ID3D12GraphicsCommandList* cmd_list,
		NVSDK_NGX_Parameter* params,
		const CreateDesc& desc,
		LogCallback log_cb)
	{
		Release();
		m_log = log_cb;
		m_funcs = core.Functions();
		m_fatal = false;

		if (!core.IsInitialized() || !cmd_list || !params || !m_funcs.IsLoaded() || desc.width == 0 || desc.height == 0)
			return false;

		m_width = desc.width;
		m_height = desc.height;

		const unsigned int always_flags = NVSDK_NGX_DLSSG_ResourceFlags_Backbuffer |
			NVSDK_NGX_DLSSG_ResourceFlags_MVecs | NVSDK_NGX_DLSSG_ResourceFlags_Depth;
		const unsigned int never_flags = NVSDK_NGX_DLSSG_ResourceFlags_HUDLess | NVSDK_NGX_DLSSG_ResourceFlags_UI |
			NVSDK_NGX_DLSSG_ResourceFlags_UIAlpha | NVSDK_NGX_DLSSG_ResourceFlags_BidirectionalDistortionField;

		params->Set(NVSDK_NGX_Parameter_CreationNodeMask, 1u);
		params->Set(NVSDK_NGX_Parameter_VisibilityNodeMask, 1u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_ResourceAlwaysProvided_Flags, always_flags);
		params->Set(NVSDK_NGX_DLSSG_Parameter_ResourceNeverProvided_Flags, never_flags);
		params->Set(NVSDK_NGX_DLSSG_Parameter_Width, static_cast<unsigned int>(desc.width));
		params->Set(NVSDK_NGX_DLSSG_Parameter_Height, static_cast<unsigned int>(desc.height));
		params->Set(NVSDK_NGX_DLSSG_Parameter_NativeBackbufferFormat, static_cast<unsigned int>(desc.backbuffer_format));
		params->Set(NVSDK_NGX_DLSSG_Parameter_RenderWidth, static_cast<unsigned int>(desc.render_width ? desc.render_width : desc.width));
		params->Set(NVSDK_NGX_DLSSG_Parameter_RenderHeight, static_cast<unsigned int>(desc.render_height ? desc.render_height : desc.height));
		params->Set(NVSDK_NGX_DLSSG_Parameter_DynamicResolutionScaling, 0u);

		uint32_t seh_code = 0;
		const NVSDK_NGX_Result result =
			CallCreateFeature(m_funcs.CreateFeature, cmd_list, NVSDK_NGX_Feature_FrameGeneration, params, &m_handle, seh_code);
		m_create_result = static_cast<uint64_t>(result);

		char msg[192]{};
		std::snprintf(msg, sizeof(msg), "Create DLSS-G %ux%u fmt=%u result=%s seh=0x%X",
			desc.width, desc.height, static_cast<unsigned>(desc.backbuffer_format),
			VisionNgxCore::ResultToString(m_create_result).c_str(), seh_code);
		EmitLog(m_log, result != NVSDK_NGX_Result_Success, "Vision-DLSS-FG", msg);

		if (result != NVSDK_NGX_Result_Success || !m_handle)
		{
			m_fatal = true;
			m_handle = nullptr;
			return false;
		}
		return true;
	}

	void VisionDlssFg::Release()
	{
		if (m_handle && m_funcs.ReleaseFeature)
		{
			uint32_t seh = 0;
			CallReleaseFeature(m_funcs.ReleaseFeature, m_handle, seh);
			m_handle = nullptr;
		}
		m_fatal = false;
	}

	bool VisionDlssFg::Evaluate(ID3D12GraphicsCommandList* cmd_list, NVSDK_NGX_Parameter* params, const EvalDesc& desc)
	{
		if (m_fatal || !m_handle || !cmd_list || !params)
			return false;
		if (!desc.backbuffer || !desc.depth || !desc.motion_vectors || !desc.output_interpolated)
			return false;
		if (desc.multi_frame_count < 1 || desc.multi_frame_count > 5 || desc.multi_frame_index < 1 ||
			desc.multi_frame_index > desc.multi_frame_count)
			return false;

		params->Set(NVSDK_NGX_DLSSG_Parameter_Backbuffer, desc.backbuffer);
		params->Set(NVSDK_NGX_DLSSG_Parameter_Depth, desc.depth);
		params->Set(NVSDK_NGX_DLSSG_Parameter_MVecs, desc.motion_vectors);
		params->Set(NVSDK_NGX_DLSSG_Parameter_OutputInterpolated, desc.output_interpolated);
		if (desc.output_disable_interpolation)
			params->Set(NVSDK_NGX_DLSSG_Parameter_OutputDisableInterpolation, desc.output_disable_interpolation);

		params->Set(NVSDK_NGX_DLSSG_Parameter_MultiFrameCount, static_cast<unsigned int>(desc.multi_frame_count));
		params->Set(NVSDK_NGX_DLSSG_Parameter_MultiFrameIndex, static_cast<unsigned int>(desc.multi_frame_index));
		params->Set(NVSDK_NGX_DLSSG_Parameter_BackbufferFrameID, static_cast<unsigned long long>(desc.frame_id));

		float identity[4][4]{};
		float view_to_clip[4][4]{};
		float clip_to_view[4][4]{};
		for (int r = 0; r < 4; ++r)
			identity[r][r] = 1.0f;

		const float near_z = 0.1f;
		const float far_z = 1000.0f;
		const float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
		const float proj_x = 1.0f / aspect;
		const float proj_z = far_z / (far_z - near_z);
		const float proj_w = -near_z * proj_z;

		view_to_clip[0][0] = proj_x;
		view_to_clip[1][1] = 1.0f;
		view_to_clip[2][2] = proj_z;
		view_to_clip[2][3] = 1.0f;
		view_to_clip[3][2] = proj_w;

		clip_to_view[0][0] = 1.0f / proj_x;
		clip_to_view[1][1] = 1.0f;
		clip_to_view[2][3] = 1.0f / proj_w;
		clip_to_view[3][2] = 1.0f;
		clip_to_view[3][3] = -proj_z / proj_w;

		SetMatrix4x4(params, NVSDK_NGX_DLSSG_Parameter_CameraViewToClip, view_to_clip);
		SetMatrix4x4(params, NVSDK_NGX_DLSSG_Parameter_ClipToCameraView, clip_to_view);
		SetMatrix4x4(params, NVSDK_NGX_DLSSG_Parameter_ClipToLensClip, identity);
		SetMatrix4x4(params, NVSDK_NGX_DLSSG_Parameter_ClipToPrevClip, identity);
		SetMatrix4x4(params, NVSDK_NGX_DLSSG_Parameter_PrevClipToClip, identity);

		const float jitter[2] = {0.0f, 0.0f};
		const float mvec_scale[2] = {-1.0f / static_cast<float>(m_width), -1.0f / static_cast<float>(m_height)};
		const float cam_up[3] = {0.0f, 1.0f, 0.0f};
		const float cam_right[3] = {1.0f, 0.0f, 0.0f};
		const float cam_fwd[3] = {0.0f, 0.0f, 1.0f};

		SetFloatArray(params, NVSDK_NGX_DLSSG_Parameter_JitterOffset, jitter, 2);
		SetFloatArray(params, NVSDK_NGX_DLSSG_Parameter_MvecScale, mvec_scale, 2);
		SetFloatArray(params, NVSDK_NGX_DLSSG_Parameter_CameraUp, cam_up, 3);
		SetFloatArray(params, NVSDK_NGX_DLSSG_Parameter_CameraRight, cam_right, 3);
		SetFloatArray(params, NVSDK_NGX_DLSSG_Parameter_CameraFwd, cam_fwd, 3);

		params->Set(NVSDK_NGX_DLSSG_Parameter_CameraNear, near_z);
		params->Set(NVSDK_NGX_DLSSG_Parameter_CameraFar, far_z);
		params->Set(NVSDK_NGX_DLSSG_Parameter_CameraFOV, 1.5707963f);
		params->Set(NVSDK_NGX_DLSSG_Parameter_CameraAspectRatio, aspect);
		params->Set(NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR, 0u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_DepthInverted, 0u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_CameraMotionIncluded, 1u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_Reset, desc.reset ? 1u : 0u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_AutomodeOverrideReset, 0u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_NotRenderingGameFrames, 0u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_OrthoProjection, 0u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_MotionVectorsDilated, 0u);
		params->Set(NVSDK_NGX_DLSSG_Parameter_MotionVectorsInvalidValue, 3.402823466e38f);
		params->Set(NVSDK_NGX_DLSSG_Parameter_MenuDetectionEnabled, 0u);

		SetUIntPair(params, NVSDK_NGX_DLSSG_Parameter_BackbufferSubrectSize, m_width, m_height);
		SetUIntPair(params, NVSDK_NGX_DLSSG_Parameter_OutputInterpolatedSubrectSize, m_width, m_height);
		SetUIntPair(params, NVSDK_NGX_DLSSG_Parameter_MVecsSubrectSize, m_width, m_height);
		SetUIntPair(params, NVSDK_NGX_DLSSG_Parameter_DepthSubrectSize, m_width, m_height);

		uint32_t seh_code = 0;
		const NVSDK_NGX_Result result = CallEvaluateFeature(m_funcs.EvaluateFeature, cmd_list, m_handle, params, seh_code);
		if (result != NVSDK_NGX_Result_Success || seh_code != 0)
		{
			char msg[160]{};
			std::snprintf(msg, sizeof(msg), "Evaluate DLSS-G failed frame=%llu sub=%u/%u result=%s seh=0x%X",
				static_cast<unsigned long long>(desc.frame_id), desc.multi_frame_index, desc.multi_frame_count,
				VisionNgxCore::ResultToString(static_cast<uint64_t>(result)).c_str(), seh_code);
			EmitLog(m_log, true, "Vision-DLSS-FG", msg);
			m_fatal = true;
			return false;
		}
		return true;
	}
} // namespace Vision
