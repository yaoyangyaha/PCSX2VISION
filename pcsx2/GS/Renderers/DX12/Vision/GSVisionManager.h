// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "GS/GSVector.h"
#include "GS/Renderers/DX12/Vision/VisionComputeShaders.h"
#include "GS/Renderers/DX12/Vision/VisionDlssBackend.h"
#include "GS/Renderers/DX12/Vision/VisionFsrBackend.h"
#include "GS/Renderers/DX12/Vision/VisionNgxCore.h"
#include "GS/Renderers/DX12/Vision/VisionOpticalFlow.h"
#include "GS/Renderers/DX12/Vision/VisionTypes.h"

#include "common/Pcsx2Defs.h"
#include "common/RedtapeWilCom.h"
#include "common/Timer.h"

#include <array>
#include <memory>
#include <string>

class GSDevice12;
class GSTexture12;

class GSVisionManager
{
public:
	GSVisionManager() = default;
	~GSVisionManager();

	GSVisionManager(const GSVisionManager&) = delete;
	GSVisionManager& operator=(const GSVisionManager&) = delete;

	void Shutdown(GSDevice12* dev);

	bool RunSuperResolution(GSDevice12& dev,
		GSTexture12* src_tex,
		const GSVector4i& src_rect,
		u32 dst_w,
		u32 dst_h,
		GSTexture12*& out_tex);

	u32 RunFrameGeneration(GSDevice12& dev,
		GSTexture12* src_tex,
		const GSVector4& src_uv,
		u32 work_w,
		u32 work_h,
		std::array<GSTexture12*, 3>& out_gen_tex);

private:
	bool EnsureComputeInitialized(GSDevice12& dev);
	bool EnsureNgxInitialized(GSDevice12& dev);
	bool EnsureSrConfigured(GSDevice12& dev,
		u32 render_w,
		u32 render_h,
		u32 mid_w,
		u32 mid_h,
		u32 upscale_w,
		u32 upscale_h,
		Vision::SRQuality effective_quality);
	bool CreateSrPass(GSDevice12& dev,
		ID3D12GraphicsCommandList* cmd_list,
		Vision::SRMode mode,
		Vision::SRQuality quality,
		Vision::DLSSModel dlss_model,
		Vision::FSRVersion fsr_ver,
		u32 in_w,
		u32 in_h,
		u32 out_w,
		u32 out_h,
		Vision::VisionDlssSr& dlss_sr,
		Vision::VisionFsrSr& fsr_sr,
		NVSDK_NGX_Parameter*& ngx_params);
	bool EvaluateSrPass(ID3D12GraphicsCommandList* cmd_list,
		Vision::SRMode mode,
		Vision::VisionDlssSr& dlss_sr,
		Vision::VisionFsrSr& fsr_sr,
		NVSDK_NGX_Parameter* ngx_params,
		ID3D12Resource* color,
		ID3D12Resource* motion,
		ID3D12Resource* depth,
		ID3D12Resource* output,
		u32 in_w,
		u32 in_h,
		u32 out_w,
		u32 out_h,
		bool reset,
		float elapsed_ms,
		float sharpness);
	bool EnsureFgConfigured(GSDevice12& dev, u32 work_w, u32 work_h);

	void ReleaseSrResources(GSDevice12* dev);
	void ReleaseFgResources(GSDevice12* dev);

	bool CreateCommittedTexture(ID3D12Device* device,
		u32 w,
		u32 h,
		DXGI_FORMAT fmt,
		D3D12_RESOURCE_FLAGS flags,
		wil::com_ptr_nothrow<ID3D12Resource>& out_res);
	bool CreateCommittedBuffer(ID3D12Device* device,
		u64 bytes,
		D3D12_RESOURCE_FLAGS flags,
		wil::com_ptr_nothrow<ID3D12Resource>& out_res);

	static void LogBridge(bool is_error, const char* tag, const char* msg);
	static ID3D12GraphicsCommandList* FlushCommandListCallback(void* user_ctx);

	std::wstring m_app_dir;
	std::wstring m_data_dir;
	std::wstring m_cache_dir;

	Vision::VisionComputeShaders m_shaders;
	Vision::VisionNgxCore m_ngx_core;
	bool m_ngx_init_attempted = false;

	// Super Resolution state
	Vision::VisionDlssSr m_dlss_sr;
	Vision::VisionDlssSr m_dlss_sr_pass2;
	Vision::VisionFsrSr m_fsr_sr;
	Vision::VisionFsrSr m_fsr_sr_pass2;
	Vision::VisionOpticalFlow m_sr_flow;
	NVSDK_NGX_Parameter* m_sr_ngx_params = nullptr;
	NVSDK_NGX_Parameter* m_sr_ngx_params_pass2 = nullptr;

	Vision::SRMode m_active_sr_mode = Vision::SRMode::Disabled;
	Vision::SRQuality m_active_sr_quality = Vision::SRQuality::Quality;
	Vision::DLSSModel m_active_dlss_model = Vision::DLSSModel::PresetK;
	Vision::FSRVersion m_active_fsr_version = Vision::FSRVersion::Auto;
	Vision::OpticalFlowMode m_active_sr_of_mode = Vision::OpticalFlowMode::Auto;
	u32 m_sr_src_copy_w = 0;
	u32 m_sr_src_copy_h = 0;
	DXGI_FORMAT m_sr_src_copy_fmt = DXGI_FORMAT_UNKNOWN;
	u32 m_sr_render_w = 0;
	u32 m_sr_render_h = 0;
	u32 m_sr_mid_w = 0;
	u32 m_sr_mid_h = 0;
	u32 m_sr_upscale_w = 0;
	u32 m_sr_upscale_h = 0;
	bool m_sr_ready = false;
	bool m_sr_failed = false;

	wil::com_ptr_nothrow<ID3D12Resource> m_sr_src_copy;
	D3D12_RESOURCE_STATES m_sr_src_copy_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_sr_color_linear;
	D3D12_RESOURCE_STATES m_sr_color_linear_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_sr_depth;
	D3D12_RESOURCE_STATES m_sr_depth_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_sr_mid_linear;
	D3D12_RESOURCE_STATES m_sr_mid_linear_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_sr_mid_depth;
	D3D12_RESOURCE_STATES m_sr_mid_depth_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_sr_mid_motion;
	D3D12_RESOURCE_STATES m_sr_mid_motion_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_sr_output_linear;
	D3D12_RESOURCE_STATES m_sr_output_linear_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_sr_output_srgb;
	D3D12_RESOURCE_STATES m_sr_output_srgb_state = D3D12_RESOURCE_STATE_COMMON;
	GSTexture12* m_gs_sr_output = nullptr;

	// Frame Generation state
	Vision::VisionDlssFg m_dlss_fg;
	Vision::VisionFsrFg m_fsr_fg;
	Vision::VisionOpticalFlow m_fg_flow;
	NVSDK_NGX_Parameter* m_fg_ngx_params = nullptr;

	Vision::FGMode m_active_fg_mode = Vision::FGMode::Disabled;
	Vision::OpticalFlowMode m_active_fg_of_mode = Vision::OpticalFlowMode::Auto;
	u32 m_fg_work_w = 0;
	u32 m_fg_work_h = 0;
	u32 m_fg_src_copy_w = 0;
	u32 m_fg_src_copy_h = 0;
	DXGI_FORMAT m_fg_src_copy_fmt = DXGI_FORMAT_UNKNOWN;
	u32 m_fg_max_gen_frames = 1;
	u64 m_fg_frame_id = 0;
	bool m_fg_ready = false;
	bool m_fg_failed = false;
	bool m_fg_has_prev_frame = false;

	wil::com_ptr_nothrow<ID3D12Resource> m_fg_src_copy;
	D3D12_RESOURCE_STATES m_fg_src_copy_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_fg_work_srgb;
	D3D12_RESOURCE_STATES m_fg_work_srgb_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_fg_depth;
	D3D12_RESOURCE_STATES m_fg_depth_state = D3D12_RESOURCE_STATE_COMMON;
	wil::com_ptr_nothrow<ID3D12Resource> m_fg_disable_interp;
	D3D12_RESOURCE_STATES m_fg_disable_interp_state = D3D12_RESOURCE_STATE_COMMON;
	std::array<wil::com_ptr_nothrow<ID3D12Resource>, 3> m_fg_gen_srgb;
	std::array<D3D12_RESOURCE_STATES, 3> m_fg_gen_srgb_state{
		D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON};
	std::array<GSTexture12*, 3> m_gs_fg_outputs{};

	Common::Timer::Value m_last_sr_time = 0;
	Common::Timer::Value m_last_fg_time = 0;

	bool m_osd_sr_warned = false;
	bool m_osd_fg_warned = false;
	bool m_osd_sr_active_notified = false;
	bool m_osd_fg_active_notified = false;
};
