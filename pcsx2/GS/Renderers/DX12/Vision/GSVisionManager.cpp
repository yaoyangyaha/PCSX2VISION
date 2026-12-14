// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/Renderers/DX12/Vision/GSVisionManager.h"
#include "GS/Renderers/DX12/GSDevice12.h"
#include "GS/Renderers/DX12/GSTexture12.h"

#include "Config.h"
#include "Host.h"
#include "IconsFontAwesome.h"

#include "common/Console.h"
#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/StringUtil.h"
#include "fmt/format.h"

#include <algorithm>
#include <cmath>

namespace
{
	Vision::SRMode ConvertSRMode(GSVisionSRMode m)
	{
		return static_cast<Vision::SRMode>(static_cast<u8>(m));
	}

	Vision::SRQuality ConvertSRQuality(GSVisionSRQuality q)
	{
		return static_cast<Vision::SRQuality>(static_cast<u8>(q));
	}

	Vision::DLSSModel ConvertDLSSModel(GSVisionDLSSModel m)
	{
		return static_cast<Vision::DLSSModel>(static_cast<u8>(m));
	}

	Vision::FSRVersion ConvertFSRVersion(GSVisionFSRVersion v)
	{
		return static_cast<Vision::FSRVersion>(static_cast<u8>(v));
	}

	Vision::FGMode ConvertFGMode(GSVisionFGMode m)
	{
		return static_cast<Vision::FGMode>(static_cast<u8>(m));
	}

	Vision::OpticalFlowMode ConvertOFMode(GSVisionOpticalFlowMode m)
	{
		return static_cast<Vision::OpticalFlowMode>(static_cast<u8>(m));
	}

	u32 AlignEven(u32 v, u32 min_v, u32 max_v)
	{
		const u32 even_min = (min_v + 1u) & ~1u;
		const u32 even_max = std::max(even_min, max_v & ~1u);
		return std::clamp<u32>(v & ~1u, even_min, even_max);
	}

	float QualityScaleFactor(Vision::SRQuality q)
	{
		switch (q)
		{
			case Vision::SRQuality::NativeAA:
				return 1.0f;
			case Vision::SRQuality::Quality:
				return 1.0f / 1.5f;
			case Vision::SRQuality::Balanced:
				return 1.0f / 1.7f;
			case Vision::SRQuality::Performance:
				return 0.5f;
			case Vision::SRQuality::UltraPerformance:
				return 1.0f / 3.0f;
			default:
				return 1.0f / 1.5f;
		}
	}
} // namespace

GSVisionManager::~GSVisionManager()
{
	Shutdown(nullptr);
}

void GSVisionManager::LogBridge(bool is_error, const char* tag, const char* msg)
{
	if (is_error)
		Console.ErrorFmt("[{}] {}", tag ? tag : "Vision", msg ? msg : "");
	else
		Console.WriteLnFmt("[{}] {}", tag ? tag : "Vision", msg ? msg : "");
}

ID3D12GraphicsCommandList* GSVisionManager::FlushCommandListCallback(void* user_ctx)
{
	auto* dev = static_cast<GSDevice12*>(user_ctx);
	if (!dev)
		return nullptr;
	if (!dev->ExecuteCommandList(GSDevice12::WaitType::None))
		return nullptr;
	return dev->GetCommandList().list4.get();
}

void GSVisionManager::Shutdown(GSDevice12* dev)
{
	if (dev && dev->GetDevice() && dev->GetCommandList().list4)
		dev->ExecuteCommandList(true);

	ReleaseSrResources(dev);
	ReleaseFgResources(dev);

	if (m_sr_ngx_params)
	{
		m_ngx_core.DestroyParameters(m_sr_ngx_params);
		m_sr_ngx_params = nullptr;
	}
	if (m_sr_ngx_params_pass2)
	{
		m_ngx_core.DestroyParameters(m_sr_ngx_params_pass2);
		m_sr_ngx_params_pass2 = nullptr;
	}
	if (m_fg_ngx_params)
	{
		m_ngx_core.DestroyParameters(m_fg_ngx_params);
		m_fg_ngx_params = nullptr;
	}

	m_shaders.Shutdown();
	m_ngx_core.Shutdown();
	m_ngx_init_attempted = false;
}

bool GSVisionManager::CreateCommittedTexture(ID3D12Device* device,
	u32 w,
	u32 h,
	DXGI_FORMAT fmt,
	D3D12_RESOURCE_FLAGS flags,
	wil::com_ptr_nothrow<ID3D12Resource>& out_res)
{
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = w;
	desc.Height = h;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = fmt;
	desc.SampleDesc.Count = 1;
	desc.Flags = flags;

	return SUCCEEDED(device->CreateCommittedResource(
		&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(out_res.put())));
}

bool GSVisionManager::CreateCommittedBuffer(ID3D12Device* device,
	u64 bytes,
	D3D12_RESOURCE_FLAGS flags,
	wil::com_ptr_nothrow<ID3D12Resource>& out_res)
{
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = bytes;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = flags;

	return SUCCEEDED(device->CreateCommittedResource(
		&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(out_res.put())));
}

bool GSVisionManager::EnsureComputeInitialized(GSDevice12& dev)
{
	if (m_app_dir.empty())
	{
		m_app_dir = StringUtil::UTF8StringToWideString(std::string(Path::GetDirectory(FileSystem::GetProgramPath())));
		m_data_dir = StringUtil::UTF8StringToWideString(EmuFolders::DataRoot);
		m_cache_dir = StringUtil::UTF8StringToWideString(EmuFolders::Cache);
	}

	if (m_shaders.IsInitialized())
		return true;

	return m_shaders.Initialize(dev.GetDevice(), &LogBridge);
}

bool GSVisionManager::EnsureNgxInitialized(GSDevice12& dev)
{
	if (m_ngx_core.IsInitialized())
		return true;
	if (m_ngx_init_attempted)
		return false;

	m_ngx_init_attempted = true;
	return m_ngx_core.Initialize(dev.GetDevice(), m_app_dir, m_data_dir, m_cache_dir, &LogBridge);
}

void GSVisionManager::ReleaseSrResources(GSDevice12* dev)
{
	if (dev && dev->GetDevice() && dev->GetCommandList().list4)
		dev->ExecuteCommandList(true);

	m_dlss_sr.Release();
	m_dlss_sr_pass2.Release();
	m_fsr_sr.Release();
	m_fsr_sr_pass2.Release();
	m_sr_flow.Shutdown();

	m_sr_src_copy.reset();
	m_sr_color_linear.reset();
	m_sr_depth.reset();
	m_sr_mid_linear.reset();
	m_sr_mid_depth.reset();
	m_sr_mid_motion.reset();
	m_sr_output_linear.reset();
	m_sr_output_srgb.reset();
	m_sr_src_copy_state = D3D12_RESOURCE_STATE_COMMON;
	m_sr_color_linear_state = D3D12_RESOURCE_STATE_COMMON;
	m_sr_depth_state = D3D12_RESOURCE_STATE_COMMON;
	m_sr_mid_linear_state = D3D12_RESOURCE_STATE_COMMON;
	m_sr_mid_depth_state = D3D12_RESOURCE_STATE_COMMON;
	m_sr_mid_motion_state = D3D12_RESOURCE_STATE_COMMON;
	m_sr_output_linear_state = D3D12_RESOURCE_STATE_COMMON;
	m_sr_output_srgb_state = D3D12_RESOURCE_STATE_COMMON;

	if (m_gs_sr_output)
	{
		if (dev)
			dev->Recycle(m_gs_sr_output);
		else
			delete m_gs_sr_output;
		m_gs_sr_output = nullptr;
	}

	m_sr_src_copy_w = 0;
	m_sr_src_copy_h = 0;
	m_sr_src_copy_fmt = DXGI_FORMAT_UNKNOWN;
	m_sr_render_w = 0;
	m_sr_render_h = 0;
	m_sr_mid_w = 0;
	m_sr_mid_h = 0;
	m_sr_upscale_w = 0;
	m_sr_upscale_h = 0;
	m_sr_ready = false;
	m_sr_failed = false;
	m_osd_sr_active_notified = false;
}

void GSVisionManager::ReleaseFgResources(GSDevice12* dev)
{
	if (dev && dev->GetDevice() && dev->GetCommandList().list4)
		dev->ExecuteCommandList(true);

	m_dlss_fg.Release();
	m_fsr_fg.Release();
	m_fg_flow.Shutdown();

	m_fg_src_copy.reset();
	m_fg_work_srgb.reset();
	m_fg_depth.reset();
	m_fg_disable_interp.reset();
	for (u32 i = 0; i < 3; ++i)
	{
		m_fg_gen_srgb[i].reset();
		m_fg_gen_srgb_state[i] = D3D12_RESOURCE_STATE_COMMON;
		if (m_gs_fg_outputs[i])
		{
			if (dev)
				dev->Recycle(m_gs_fg_outputs[i]);
			else
				delete m_gs_fg_outputs[i];
			m_gs_fg_outputs[i] = nullptr;
		}
	}

	m_fg_src_copy_state = D3D12_RESOURCE_STATE_COMMON;
	m_fg_work_srgb_state = D3D12_RESOURCE_STATE_COMMON;
	m_fg_depth_state = D3D12_RESOURCE_STATE_COMMON;
	m_fg_disable_interp_state = D3D12_RESOURCE_STATE_COMMON;

	m_fg_work_w = 0;
	m_fg_work_h = 0;
	m_fg_src_copy_w = 0;
	m_fg_src_copy_h = 0;
	m_fg_src_copy_fmt = DXGI_FORMAT_UNKNOWN;
	m_fg_frame_id = 0;
	m_fg_ready = false;
	m_fg_failed = false;
	m_fg_has_prev_frame = false;
	m_osd_fg_active_notified = false;
}

bool GSVisionManager::CreateSrPass(GSDevice12& dev,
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
	NVSDK_NGX_Parameter*& ngx_params)
{
	if (mode == Vision::SRMode::DLSS)
	{
		if (EnsureNgxInitialized(dev))
		{
			if (!ngx_params)
				ngx_params = m_ngx_core.AllocateParameters();
			if (ngx_params)
			{
				Vision::VisionDlssSr::CreateDesc cdesc{};
				cdesc.input_width = in_w;
				cdesc.input_height = in_h;
				cdesc.output_width = out_w;
				cdesc.output_height = out_h;
				cdesc.quality = quality;
				cdesc.model = dlss_model;
				return dlss_sr.Create(m_ngx_core, cmd_list, ngx_params, cdesc, &LogBridge);
			}
		}
		return false;
	}
	if (mode == Vision::SRMode::FSR)
	{
		return fsr_sr.Initialize(
			dev.GetDevice(), m_app_dir, m_data_dir, in_w, in_h, out_w, out_h, true, fsr_ver, &LogBridge);
	}
	return false;
}

bool GSVisionManager::EvaluateSrPass(ID3D12GraphicsCommandList* cmd_list,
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
	float sharpness)
{
	if (mode == Vision::SRMode::DLSS)
	{
		Vision::VisionDlssSr::EvalDesc ed{};
		ed.color = color;
		ed.output = output;
		ed.depth = depth;
		ed.motion_vectors = motion;
		ed.reset = reset;
		ed.sharpness = sharpness;
		return dlss_sr.Evaluate(cmd_list, ngx_params, ed);
	}
	if (mode == Vision::SRMode::FSR)
	{
		return fsr_sr.Evaluate(cmd_list, color, motion, depth, output, in_w, in_h, out_w, out_h, reset, elapsed_ms, sharpness);
	}
	return false;
}

bool GSVisionManager::EnsureSrConfigured(GSDevice12& dev,
	u32 render_w,
	u32 render_h,
	u32 mid_w,
	u32 mid_h,
	u32 upscale_w,
	u32 upscale_h,
	Vision::SRQuality effective_quality)
{
	const Vision::SRMode mode = ConvertSRMode(GSConfig.VisionSRMode);
	const Vision::SRQuality quality = effective_quality;
	const Vision::DLSSModel dlss_model = ConvertDLSSModel(GSConfig.VisionDLSSModel);
	const Vision::FSRVersion fsr_ver = ConvertFSRVersion(GSConfig.VisionFSRVersion);
	const Vision::OpticalFlowMode of_mode = ConvertOFMode(GSConfig.VisionOpticalFlowMode);

	const bool config_changed = (mode != m_active_sr_mode) || (quality != m_active_sr_quality) ||
		(mode == Vision::SRMode::DLSS && dlss_model != m_active_dlss_model) ||
		(mode == Vision::SRMode::FSR && fsr_ver != m_active_fsr_version) ||
		(of_mode != m_active_sr_of_mode);
	const bool size_changed = (render_w != m_sr_render_w || render_h != m_sr_render_h ||
		mid_w != m_sr_mid_w || mid_h != m_sr_mid_h || upscale_w != m_sr_upscale_w || upscale_h != m_sr_upscale_h);

	if (config_changed)
		m_osd_sr_warned = false;

	if (!config_changed && !size_changed)
		return m_sr_ready && !m_sr_failed;

	ReleaseSrResources(&dev);

	m_active_sr_mode = mode;
	m_active_sr_quality = quality;
	m_active_dlss_model = dlss_model;
	m_active_fsr_version = fsr_ver;
	m_active_sr_of_mode = of_mode;

	if (mode == Vision::SRMode::Disabled)
		return false;

	ID3D12Device* device = dev.GetDevice();
	if (!EnsureComputeInitialized(dev))
	{
		m_sr_failed = true;
		return false;
	}

	const bool use_two_pass = (mid_w > 0 && mid_h > 0);
	if (!CreateCommittedTexture(device, render_w, render_h, DXGI_FORMAT_R16G16B16A16_FLOAT,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_sr_color_linear) ||
		!CreateCommittedTexture(device, render_w, render_h, DXGI_FORMAT_R32_FLOAT,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_sr_depth) ||
		!CreateCommittedTexture(device, upscale_w, upscale_h, DXGI_FORMAT_R16G16B16A16_FLOAT,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_sr_output_linear) ||
		!CreateCommittedTexture(device, upscale_w, upscale_h, DXGI_FORMAT_R8G8B8A8_UNORM,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_sr_output_srgb))
	{
		ReleaseSrResources(&dev);
		m_sr_failed = true;
		return false;
	}

	if (use_two_pass &&
		(!CreateCommittedTexture(device, mid_w, mid_h, DXGI_FORMAT_R16G16B16A16_FLOAT,
			 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_sr_mid_linear) ||
		 !CreateCommittedTexture(device, mid_w, mid_h, DXGI_FORMAT_R32_FLOAT,
			 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_sr_mid_depth) ||
		 !CreateCommittedTexture(device, mid_w, mid_h, DXGI_FORMAT_R16G16_FLOAT,
			 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_sr_mid_motion)))
	{
		ReleaseSrResources(&dev);
		m_sr_failed = true;
		return false;
	}

	m_gs_sr_output = static_cast<GSTexture12*>(
		dev.CreateRenderTarget(static_cast<int>(upscale_w), static_cast<int>(upscale_h), GSTexture::Format::Color, false, false));
	if (!m_gs_sr_output)
	{
		ReleaseSrResources(&dev);
		m_sr_failed = true;
		return false;
	}

	if (!m_sr_flow.Initialize(device, dev.GetAdapterVendorID(), render_w, render_h, of_mode, &LogBridge))
	{
		ReleaseSrResources(&dev);
		m_sr_failed = true;
		return false;
	}

	// Initialize constant depth texture(s) (0.9f)
	ID3D12GraphicsCommandList* cmd_list = dev.GetCommandList().list4.get();
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_depth.get(), m_sr_depth_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	m_shaders.DispatchFillConstant(cmd_list, m_sr_depth.get(), render_w, render_h, 0.9f, 0.0f, 0.0f, 1.0f);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_depth.get(), m_sr_depth_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

	if (use_two_pass)
	{
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_sr_mid_depth.get(), m_sr_mid_depth_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		m_shaders.DispatchFillConstant(cmd_list, m_sr_mid_depth.get(), mid_w, mid_h, 0.9f, 0.0f, 0.0f, 1.0f);
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_sr_mid_depth.get(), m_sr_mid_depth_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	}

	const u32 pass1_out_w = use_two_pass ? mid_w : upscale_w;
	const u32 pass1_out_h = use_two_pass ? mid_h : upscale_h;
	const Vision::SRQuality pass1_quality = use_two_pass ? Vision::SRQuality::Quality : quality;
	bool ok = CreateSrPass(dev, cmd_list, mode, pass1_quality, dlss_model, fsr_ver, render_w, render_h, pass1_out_w,
		pass1_out_h, m_dlss_sr, m_fsr_sr, m_sr_ngx_params);
	if (ok && use_two_pass)
	{
		ok = CreateSrPass(dev, cmd_list, mode, quality, dlss_model, fsr_ver, mid_w, mid_h, upscale_w, upscale_h,
			m_dlss_sr_pass2, m_fsr_sr_pass2, m_sr_ngx_params_pass2);
	}

	if (!ok && !m_osd_sr_warned)
	{
		m_osd_sr_warned = true;
		if (mode == Vision::SRMode::DLSS)
		{
			Host::AddIconOSDMessage("VisionDlssSrUnavailable", ICON_FA_TRIANGLE_EXCLAMATION,
				TRANSLATE_SV("GS", "NVIDIA DLSS Super Resolution failed to initialize. Ensure an RTX GPU and nvngx_dlss.dll in vision/nvidia/ are available."),
				10.0f);
		}
		else if (mode == Vision::SRMode::FSR)
		{
			Host::AddIconOSDMessage("VisionFsrSrUnavailable", ICON_FA_TRIANGLE_EXCLAMATION,
				TRANSLATE_SV("GS", "AMD FSR Super Resolution failed to initialize. Place amd_fidelityfx_loader_dx12.dll and amd_fidelityfx_upscaler_dx12.dll in vision/amd/."),
				10.0f);
		}
	}

	dev.RestoreDescriptorHeapsAndState();

	if (!ok)
	{
		dev.ExecuteCommandList(true);
		ReleaseSrResources(&dev);
		m_sr_failed = true;
		return false;
	}

	if (mode == Vision::SRMode::DLSS)
		dev.ExecuteCommandList(false);

	m_sr_render_w = render_w;
	m_sr_render_h = render_h;
	m_sr_mid_w = mid_w;
	m_sr_mid_h = mid_h;
	m_sr_upscale_w = upscale_w;
	m_sr_upscale_h = upscale_h;
	m_sr_ready = true;
	m_sr_failed = false;

	if (!m_osd_sr_active_notified)
	{
		m_osd_sr_active_notified = true;
		const char* backend_name = (mode == Vision::SRMode::DLSS) ? "NVIDIA DLSS" : "AMD FSR";
		if (use_two_pass)
		{
			Host::AddIconOSDMessage("VisionActiveSR", ICON_FA_TV,
				fmt::format("PCSX2VISION: {} 2-Pass SR ({}x{} -> {}x{} -> {}x{})",
					backend_name, render_w, render_h, mid_w, mid_h, upscale_w, upscale_h),
				5.0f);
		}
		else if (render_w == upscale_w && render_h == upscale_h)
		{
			Host::AddIconOSDMessage("VisionActiveSR", ICON_FA_TV,
				fmt::format("PCSX2VISION: {} {} ({}x{})",
					backend_name, (mode == Vision::SRMode::DLSS) ? "DLAA" : "Native AA", upscale_w, upscale_h),
				5.0f);
		}
		else
		{
			Host::AddIconOSDMessage("VisionActiveSR", ICON_FA_TV,
				fmt::format(TRANSLATE_FS("GS", "PCSX2VISION: {} Super Resolution active ({}x{} -> {}x{})"),
					backend_name, render_w, render_h, upscale_w, upscale_h),
				5.0f);
		}
	}

	return true;
}

bool GSVisionManager::RunSuperResolution(GSDevice12& dev,
	GSTexture12* src_tex,
	const GSVector4i& src_rect,
	u32 dst_w,
	u32 dst_h,
	GSTexture12*& out_tex)
{
	if (!src_tex || src_rect.rempty() || dst_w < 32 || dst_h < 32)
		return false;

	const u32 src_crop_w = static_cast<u32>(std::max(1, src_rect.width()));
	const u32 src_crop_h = static_cast<u32>(std::max(1, src_rect.height()));
	const Vision::SRQuality quality = ConvertSRQuality(GSConfig.VisionSRQuality);

	const u32 aligned_dst_w = AlignEven(dst_w, 32u, 7680u);
	const u32 aligned_dst_h = AlignEven(dst_h, 32u, 4320u);

	u32 render_w = src_crop_w;
	u32 render_h = src_crop_h;
	u32 mid_w = 0;
	u32 mid_h = 0;
	const u32 upscale_w = aligned_dst_w;
	const u32 upscale_h = aligned_dst_h;
	Vision::SRQuality effective_quality = quality;

	if (quality == Vision::SRQuality::NativeAA || (src_crop_w >= aligned_dst_w && src_crop_h >= aligned_dst_h))
	{
		if (quality == Vision::SRQuality::NativeAA && GSConfig.VisionSRTargetRes == GSVisionSRTargetRes::Window &&
			src_crop_w <= aligned_dst_w && src_crop_h <= aligned_dst_h)
		{
			render_w = AlignEven(src_crop_w, 32u, aligned_dst_w);
			render_h = AlignEven(src_crop_h, 32u, aligned_dst_h);
		}
		else
		{
			render_w = aligned_dst_w;
			render_h = aligned_dst_h;
		}
		effective_quality = Vision::SRQuality::NativeAA;
	}
	else
	{
		render_w = AlignEven(src_crop_w, 32u, aligned_dst_w);
		render_h = AlignEven(src_crop_h, 32u, aligned_dst_h);

		const float max_scale = std::max(
			static_cast<float>(aligned_dst_w) / static_cast<float>(render_w),
			static_cast<float>(aligned_dst_h) / static_cast<float>(render_h));
		if (max_scale > 2.5f)
		{
			const u32 target_mid_w = static_cast<u32>(std::lround(std::sqrt(static_cast<double>(render_w) * aligned_dst_w)));
			const u32 target_mid_h = static_cast<u32>(std::lround(std::sqrt(static_cast<double>(render_h) * aligned_dst_h)));
			mid_w = AlignEven(
				std::clamp<u32>(target_mid_w, render_w, std::min(aligned_dst_w, (render_w * 28u) / 10u)),
				std::max<u32>(32u, (aligned_dst_w + 2u) / 3u), aligned_dst_w);
			mid_h = AlignEven(
				std::clamp<u32>(target_mid_h, render_h, std::min(aligned_dst_h, (render_h * 28u) / 10u)),
				std::max<u32>(32u, (aligned_dst_h + 2u) / 3u), aligned_dst_h);

			render_w = AlignEven(render_w, std::max<u32>(32u, (mid_w + 2u) / 3u), mid_w);
			render_h = AlignEven(render_h, std::max<u32>(32u, (mid_h + 2u) / 3u), mid_h);

			if (!(mid_w > render_w && mid_w < aligned_dst_w && mid_h > render_h && mid_h < aligned_dst_h))
			{
				mid_w = 0;
				mid_h = 0;
				render_w = AlignEven(src_crop_w, std::max<u32>(32u, (aligned_dst_w + 2u) / 3u), aligned_dst_w);
				render_h = AlignEven(src_crop_h, std::max<u32>(32u, (aligned_dst_h + 2u) / 3u), aligned_dst_h);
			}
		}
	}

	const u32 final_upscale_w = (effective_quality == Vision::SRQuality::NativeAA) ? render_w : upscale_w;
	const u32 final_upscale_h = (effective_quality == Vision::SRQuality::NativeAA) ? render_h : upscale_h;

	if (!EnsureSrConfigured(dev, render_w, render_h, mid_w, mid_h, final_upscale_w, final_upscale_h, effective_quality))
		return false;

	if (m_active_sr_mode == Vision::SRMode::DLSS && m_dlss_sr.IsBypass())
		return false;

	const u32 tex_w = static_cast<u32>(src_tex->GetWidth());
	const u32 tex_h = static_cast<u32>(src_tex->GetHeight());
	const DXGI_FORMAT src_fmt = src_tex->GetDXGIFormat();
	if (!m_sr_src_copy || m_sr_src_copy_w != tex_w || m_sr_src_copy_h != tex_h || m_sr_src_copy_fmt != src_fmt)
	{
		if (dev.GetCommandList().list4)
			dev.ExecuteCommandList(true);
		m_sr_src_copy.reset();
		if (!CreateCommittedTexture(
				dev.GetDevice(), tex_w, tex_h, src_fmt, D3D12_RESOURCE_FLAG_NONE, m_sr_src_copy))
			return false;
		m_sr_src_copy_state = D3D12_RESOURCE_STATE_COMMON;
		m_sr_src_copy_w = tex_w;
		m_sr_src_copy_h = tex_h;
		m_sr_src_copy_fmt = src_fmt;
	}

	const Common::Timer::Value now = Common::Timer::GetCurrentValue();
	const float elapsed_ms = (m_last_sr_time != 0)
		? static_cast<float>(Common::Timer::ConvertValueToSeconds(now - m_last_sr_time) * 1000.0)
		: 16.6667f;
	m_last_sr_time = now;
	const bool reset_history = (elapsed_ms > 500.0f);

	src_tex->CommitClear();
	const D3D12CommandList& gs_cmd = dev.GetCommandList();
	ID3D12GraphicsCommandList* cmd_list = gs_cmd.list4.get();

	src_tex->TransitionToState(gs_cmd, GSTexture12::ResourceState::CopySrc);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_src_copy.get(), m_sr_src_copy_state, D3D12_RESOURCE_STATE_COPY_DEST);

	D3D12_TEXTURE_COPY_LOCATION src_loc{};
	src_loc.pResource = src_tex->GetResource();
	src_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	D3D12_TEXTURE_COPY_LOCATION dst_loc{};
	dst_loc.pResource = m_sr_src_copy.get();
	dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	cmd_list->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);

	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_src_copy.get(), m_sr_src_copy_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_color_linear.get(), m_sr_color_linear_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_flow.CurrentLuma(), m_sr_flow.CurrentLumaState(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	if (m_sr_flow.NeedsBgraInput())
	{
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_sr_flow.CurrentBgra(), m_sr_flow.CurrentBgraState(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	}

	m_shaders.DispatchSrgbToLinear(cmd_list, m_sr_src_copy.get(), m_sr_color_linear.get(), m_sr_flow.CurrentLuma(),
		m_sr_flow.NeedsBgraInput() ? m_sr_flow.CurrentBgra() : nullptr, static_cast<u32>(src_rect.left),
		static_cast<u32>(src_rect.top), src_crop_w, src_crop_h, render_w, render_h);

	ID3D12Resource* motion_res = m_sr_flow.Execute(
		cmd_list, dev.GetCommandQueue(), m_shaders, reset_history, &FlushCommandListCallback, &dev);
	if (!cmd_list || !motion_res)
	{
		if (cmd_list)
			dev.RestoreDescriptorHeapsAndState();
		return false;
	}

	const bool use_two_pass = (m_sr_mid_w > 0 && m_sr_mid_h > 0);
	ID3D12Resource* pass1_out = use_two_pass ? m_sr_mid_linear.get() : m_sr_output_linear.get();
	D3D12_RESOURCE_STATES& pass1_out_state = use_two_pass ? m_sr_mid_linear_state : m_sr_output_linear_state;

	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_color_linear.get(), m_sr_color_linear_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_depth.get(), m_sr_depth_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	Vision::VisionComputeShaders::Transition(cmd_list, pass1_out, pass1_out_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	const float sharpness = static_cast<float>(GSConfig.VisionSR_Sharpness) * 0.01f;
	const float pass1_fsr_sharpness = (!use_two_pass && m_active_sr_mode == Vision::SRMode::FSR) ? sharpness : 0.0f;
	bool eval_ok = EvaluateSrPass(cmd_list, m_active_sr_mode, m_dlss_sr, m_fsr_sr, m_sr_ngx_params, m_sr_color_linear.get(),
		motion_res, m_sr_depth.get(), pass1_out, render_w, render_h, use_two_pass ? m_sr_mid_w : final_upscale_w,
		use_two_pass ? m_sr_mid_h : final_upscale_h, reset_history, elapsed_ms, pass1_fsr_sharpness);

	if (eval_ok && use_two_pass)
	{
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_sr_mid_motion.get(), m_sr_mid_motion_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		m_shaders.DispatchScaleMotion(cmd_list, motion_res, m_sr_mid_motion.get(), render_w, render_h, m_sr_mid_w, m_sr_mid_h);

		Vision::VisionComputeShaders::Transition(
			cmd_list, m_sr_mid_linear.get(), m_sr_mid_linear_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_sr_mid_motion.get(), m_sr_mid_motion_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_sr_output_linear.get(), m_sr_output_linear_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

		const float pass2_fsr_sharpness = (m_active_sr_mode == Vision::SRMode::FSR) ? sharpness : 0.0f;
		eval_ok = EvaluateSrPass(cmd_list, m_active_sr_mode, m_dlss_sr_pass2, m_fsr_sr_pass2, m_sr_ngx_params_pass2,
			m_sr_mid_linear.get(), m_sr_mid_motion.get(), m_sr_mid_depth.get(), m_sr_output_linear.get(), m_sr_mid_w,
			m_sr_mid_h, final_upscale_w, final_upscale_h, reset_history, elapsed_ms, pass2_fsr_sharpness);
	}

	m_sr_flow.AdvanceFrame();

	if (!eval_ok)
	{
		dev.RestoreDescriptorHeapsAndState();
		return false;
	}

	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_output_linear.get(), m_sr_output_linear_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_output_srgb.get(), m_sr_output_srgb_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	m_shaders.DispatchLinearToSrgb(cmd_list, m_sr_output_linear.get(), m_sr_output_srgb.get(), final_upscale_w, final_upscale_h,
		(m_active_sr_mode == Vision::SRMode::DLSS) ? sharpness : 0.0f);

	Vision::VisionComputeShaders::Transition(
		cmd_list, m_sr_output_srgb.get(), m_sr_output_srgb_state, D3D12_RESOURCE_STATE_COPY_SOURCE);

	const D3D12CommandList& cur_gs_cmd = dev.GetCommandList();
	m_gs_sr_output->SetState(GSTexture::State::Dirty);
	m_gs_sr_output->TransitionToState(cur_gs_cmd, GSTexture12::ResourceState::CopyDst);

	D3D12_TEXTURE_COPY_LOCATION out_src{};
	out_src.pResource = m_sr_output_srgb.get();
	out_src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	D3D12_TEXTURE_COPY_LOCATION out_dst{};
	out_dst.pResource = m_gs_sr_output->GetResource();
	out_dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	cmd_list->CopyTextureRegion(&out_dst, 0, 0, 0, &out_src, nullptr);

	m_gs_sr_output->TransitionToState(cur_gs_cmd, GSTexture12::ResourceState::PixelShaderResource);
	m_gs_sr_output->SetUseFenceCounter(dev.GetCurrentFenceValue());
	dev.RestoreDescriptorHeapsAndState();

	out_tex = m_gs_sr_output;
	return true;
}

bool GSVisionManager::EnsureFgConfigured(GSDevice12& dev, u32 work_w, u32 work_h)
{
	const Vision::FGMode mode = ConvertFGMode(GSConfig.VisionFGMode);
	const Vision::OpticalFlowMode of_mode = ConvertOFMode(GSConfig.VisionOpticalFlowMode);

	const bool config_changed = (mode != m_active_fg_mode) || (of_mode != m_active_fg_of_mode);
	const bool size_changed = (work_w != m_fg_work_w || work_h != m_fg_work_h);

	if (config_changed)
		m_osd_fg_warned = false;

	if (!config_changed && !size_changed)
		return m_fg_ready && !m_fg_failed;

	ReleaseFgResources(&dev);

	m_active_fg_mode = mode;
	m_active_fg_of_mode = of_mode;

	if (mode == Vision::FGMode::Disabled)
		return false;

	ID3D12Device* device = dev.GetDevice();
	if (!EnsureComputeInitialized(dev))
	{
		m_fg_failed = true;
		return false;
	}

	if (!CreateCommittedTexture(device, work_w, work_h, DXGI_FORMAT_R8G8B8A8_UNORM,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_fg_work_srgb) ||
		!CreateCommittedTexture(device, work_w, work_h, DXGI_FORMAT_R32_FLOAT,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_fg_depth) ||
		!CreateCommittedBuffer(device, 4, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_fg_disable_interp))
	{
		ReleaseFgResources(&dev);
		m_fg_failed = true;
		return false;
	}

	const u32 slots_needed = (mode == Vision::FGMode::DLSS) ? 3u : 1u;
	for (u32 i = 0; i < slots_needed; ++i)
	{
		if (!CreateCommittedTexture(device, work_w, work_h, DXGI_FORMAT_R8G8B8A8_UNORM,
				D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_fg_gen_srgb[i]))
		{
			ReleaseFgResources(&dev);
			m_fg_failed = true;
			return false;
		}
		m_gs_fg_outputs[i] = static_cast<GSTexture12*>(
			dev.CreateRenderTarget(static_cast<int>(work_w), static_cast<int>(work_h), GSTexture::Format::Color, false, false));
		if (!m_gs_fg_outputs[i])
		{
			ReleaseFgResources(&dev);
			m_fg_failed = true;
			return false;
		}
	}

	if (!m_fg_flow.Initialize(device, dev.GetAdapterVendorID(), work_w, work_h, of_mode, &LogBridge))
	{
		ReleaseFgResources(&dev);
		m_fg_failed = true;
		return false;
	}

	ID3D12GraphicsCommandList* cmd_list = dev.GetCommandList().list4.get();
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_fg_depth.get(), m_fg_depth_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	m_shaders.DispatchFillConstant(cmd_list, m_fg_depth.get(), work_w, work_h, 0.9f, 0.0f, 0.0f, 1.0f);
	Vision::VisionComputeShaders::Transition(cmd_list, m_fg_depth.get(), m_fg_depth_state,
		(mode == Vision::FGMode::FSR) ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

	bool ok = false;
	if (mode == Vision::FGMode::DLSS)
	{
		if (EnsureNgxInitialized(dev))
		{
			Vision::VisionDlssFg::Capability caps{};
			if (Vision::VisionDlssFg::QueryCapability(m_ngx_core, caps, &LogBridge))
			{
				m_fg_max_gen_frames = std::clamp<u32>(caps.multi_frame_count_max, 1u, 3u);
				if (!m_fg_ngx_params)
					m_fg_ngx_params = m_ngx_core.AllocateParameters();
				if (m_fg_ngx_params)
				{
					Vision::VisionDlssFg::CreateDesc cdesc{};
					cdesc.width = work_w;
					cdesc.height = work_h;
					cdesc.render_width = work_w;
					cdesc.render_height = work_h;
					cdesc.backbuffer_format = DXGI_FORMAT_R8G8B8A8_UNORM;
					if (m_dlss_fg.Create(m_ngx_core, cmd_list, m_fg_ngx_params, cdesc, &LogBridge))
					{
						// Warm-up dummy evaluate required by DLSS-G before regular frames.
						Vision::VisionComputeShaders::Transition(
							cmd_list, m_fg_work_srgb.get(), m_fg_work_srgb_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
						m_shaders.DispatchFillConstant(
							cmd_list, m_fg_work_srgb.get(), work_w, work_h, 0.0f, 0.0f, 0.0f, 1.0f);
						Vision::VisionComputeShaders::Transition(cmd_list, m_fg_work_srgb.get(), m_fg_work_srgb_state,
							D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

						Vision::VisionComputeShaders::Transition(cmd_list, m_fg_flow.ZeroMotionTexture(),
							m_fg_flow.ZeroMotionState(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
						m_shaders.DispatchFillConstant(
							cmd_list, m_fg_flow.ZeroMotionTexture(), work_w, work_h, 0.0f, 0.0f, 0.0f, 0.0f);
						Vision::VisionComputeShaders::Transition(cmd_list, m_fg_flow.ZeroMotionTexture(),
							m_fg_flow.ZeroMotionState(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

						Vision::VisionComputeShaders::Transition(
							cmd_list, m_fg_gen_srgb[0].get(), m_fg_gen_srgb_state[0], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

						Vision::VisionDlssFg::EvalDesc warmup{};
						warmup.backbuffer = m_fg_work_srgb.get();
						warmup.depth = m_fg_depth.get();
						warmup.motion_vectors = m_fg_flow.ZeroMotionTexture();
						warmup.output_interpolated = m_fg_gen_srgb[0].get();
						warmup.output_disable_interpolation = m_fg_disable_interp.get();
						warmup.frame_id = 0;
						warmup.multi_frame_count = 1;
						warmup.multi_frame_index = 1;
						warmup.reset = true;
						ok = m_dlss_fg.Evaluate(cmd_list, m_fg_ngx_params, warmup);
						m_fg_frame_id = 1;
					}
				}
			}
		}

		if (!ok && !m_osd_fg_warned)
		{
			m_osd_fg_warned = true;
			Host::AddIconOSDMessage("VisionDlssFgUnavailable", ICON_FA_TRIANGLE_EXCLAMATION,
				TRANSLATE_SV("GS", "NVIDIA DLSS Frame Generation failed to initialize. Requires RTX 40/50 (or compatible driver with HAGS) and nvngx_dlssg.dll in vision/nvidia/."),
				10.0f);
		}
	}
	else if (mode == Vision::FGMode::FSR)
	{
		m_fg_max_gen_frames = 1;
		ok = m_fsr_fg.Initialize(device, m_app_dir, m_data_dir, work_w, work_h, DXGI_FORMAT_R8G8B8A8_UNORM, &LogBridge);
		if (!ok && !m_osd_fg_warned)
		{
			m_osd_fg_warned = true;
			Host::AddIconOSDMessage("VisionFsrFgUnavailable", ICON_FA_TRIANGLE_EXCLAMATION,
				TRANSLATE_SV("GS", "AMD FSR Frame Generation failed to initialize. Place amd_fidelityfx_loader_dx12.dll and amd_fidelityfx_framegeneration_dx12.dll in vision/amd/."),
				10.0f);
		}
	}

	dev.RestoreDescriptorHeapsAndState();

	if (!ok)
	{
		dev.ExecuteCommandList(true);
		ReleaseFgResources(&dev);
		m_fg_failed = true;
		return false;
	}

	if (mode == Vision::FGMode::DLSS)
		dev.ExecuteCommandList(false);

	m_fg_work_w = work_w;
	m_fg_work_h = work_h;
	m_fg_ready = true;
	m_fg_failed = false;
	m_fg_has_prev_frame = false;

	if (!m_osd_fg_active_notified)
	{
		m_osd_fg_active_notified = true;
		if (mode == Vision::FGMode::DLSS)
		{
			Host::AddIconOSDMessage("VisionActiveFG", ICON_FA_TV,
				fmt::format(TRANSLATE_FS("GS", "PCSX2VISION: NVIDIA DLSS Frame Generation active ({}x{})"), work_w, work_h),
				5.0f);
		}
		else
		{
			Host::AddIconOSDMessage("VisionActiveFG", ICON_FA_TV,
				fmt::format(TRANSLATE_FS("GS", "PCSX2VISION: AMD FSR Frame Generation active ({}x{})"), work_w, work_h),
				5.0f);
		}
	}

	return true;
}

u32 GSVisionManager::RunFrameGeneration(GSDevice12& dev,
	GSTexture12* src_tex,
	const GSVector4& src_uv,
	u32 work_w,
	u32 work_h,
	std::array<GSTexture12*, 3>& out_gen_tex)
{
	out_gen_tex.fill(nullptr);
	if (!src_tex || work_w < 64 || work_h < 64)
		return 0;

	work_w = AlignEven(work_w, 64u, 3840u);
	work_h = AlignEven(work_h, 64u, 2160u);

	if (!EnsureFgConfigured(dev, work_w, work_h))
		return 0;

	const u32 tex_w = static_cast<u32>(src_tex->GetWidth());
	const u32 tex_h = static_cast<u32>(src_tex->GetHeight());
	const DXGI_FORMAT src_fmt = src_tex->GetDXGIFormat();
	if (!m_fg_src_copy || m_fg_src_copy_w != tex_w || m_fg_src_copy_h != tex_h || m_fg_src_copy_fmt != src_fmt)
	{
		if (dev.GetCommandList().list4)
			dev.ExecuteCommandList(true);
		m_fg_src_copy.reset();
		if (!CreateCommittedTexture(
				dev.GetDevice(), tex_w, tex_h, src_fmt, D3D12_RESOURCE_FLAG_NONE, m_fg_src_copy))
			return 0;
		m_fg_src_copy_state = D3D12_RESOURCE_STATE_COMMON;
		m_fg_src_copy_w = tex_w;
		m_fg_src_copy_h = tex_h;
		m_fg_src_copy_fmt = src_fmt;
	}

	const Common::Timer::Value now = Common::Timer::GetCurrentValue();
	const float elapsed_ms = (m_last_fg_time != 0)
		? static_cast<float>(Common::Timer::ConvertValueToSeconds(now - m_last_fg_time) * 1000.0)
		: 16.6667f;
	m_last_fg_time = now;

	const bool reset_fg = !m_fg_has_prev_frame || (elapsed_ms > 500.0f);

	src_tex->CommitClear();
	const D3D12CommandList& gs_cmd = dev.GetCommandList();
	ID3D12GraphicsCommandList* cmd_list = gs_cmd.list4.get();

	src_tex->TransitionToState(gs_cmd, GSTexture12::ResourceState::CopySrc);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_fg_src_copy.get(), m_fg_src_copy_state, D3D12_RESOURCE_STATE_COPY_DEST);

	D3D12_TEXTURE_COPY_LOCATION src_loc{};
	src_loc.pResource = src_tex->GetResource();
	src_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	D3D12_TEXTURE_COPY_LOCATION dst_loc{};
	dst_loc.pResource = m_fg_src_copy.get();
	dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	cmd_list->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);

	Vision::VisionComputeShaders::Transition(
		cmd_list, m_fg_src_copy.get(), m_fg_src_copy_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_fg_work_srgb.get(), m_fg_work_srgb_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	Vision::VisionComputeShaders::Transition(
		cmd_list, m_fg_flow.CurrentLuma(), m_fg_flow.CurrentLumaState(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	if (m_fg_flow.NeedsBgraInput())
	{
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_fg_flow.CurrentBgra(), m_fg_flow.CurrentBgraState(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	}

	m_shaders.DispatchScaleCopy(cmd_list, m_fg_src_copy.get(), m_fg_work_srgb.get(), m_fg_flow.CurrentLuma(),
		m_fg_flow.NeedsBgraInput() ? m_fg_flow.CurrentBgra() : nullptr, src_uv.x, src_uv.y, src_uv.z, src_uv.w,
		work_w, work_h);

	ID3D12Resource* motion_res = m_fg_flow.Execute(
		cmd_list, dev.GetCommandQueue(), m_shaders, reset_fg, &FlushCommandListCallback, &dev);
	if (!cmd_list || !motion_res)
	{
		if (cmd_list)
			dev.RestoreDescriptorHeapsAndState();
		return 0;
	}

	u32 produced = 0;
	if (m_active_fg_mode == Vision::FGMode::DLSS)
	{
		const u32 requested_gen = static_cast<u32>(std::clamp<int>(static_cast<int>(GSConfig.VisionFG_Multiplier) - 1, 1,
			static_cast<int>(m_fg_max_gen_frames)));

		Vision::VisionComputeShaders::Transition(
			cmd_list, m_fg_work_srgb.get(), m_fg_work_srgb_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_fg_depth.get(), m_fg_depth_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

		bool ok = true;
		for (u32 sub = 1; sub <= requested_gen; ++sub)
		{
			Vision::VisionComputeShaders::Transition(cmd_list, m_fg_gen_srgb[sub - 1].get(),
				m_fg_gen_srgb_state[sub - 1], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

			Vision::VisionDlssFg::EvalDesc ed{};
			ed.backbuffer = m_fg_work_srgb.get();
			ed.depth = m_fg_depth.get();
			ed.motion_vectors = motion_res;
			ed.output_interpolated = m_fg_gen_srgb[sub - 1].get();
			ed.output_disable_interpolation = m_fg_disable_interp.get();
			ed.frame_id = m_fg_frame_id;
			ed.multi_frame_count = requested_gen;
			ed.multi_frame_index = sub;
			ed.reset = reset_fg;

			if (!m_dlss_fg.Evaluate(cmd_list, m_fg_ngx_params, ed))
			{
				ok = false;
				break;
			}
		}

		if (ok)
			produced = requested_gen;
		++m_fg_frame_id;
	}
	else if (m_active_fg_mode == Vision::FGMode::FSR)
	{
		// FidelityFX Frame Generation requires all resources in D3D12_RESOURCE_STATE_COMMON.
		D3D12_RESOURCE_STATES& motion_state =
			(motion_res == m_fg_flow.ZeroMotionTexture()) ? m_fg_flow.ZeroMotionState() : m_fg_flow.MotionState();
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_fg_work_srgb.get(), m_fg_work_srgb_state, D3D12_RESOURCE_STATE_COMMON);
		Vision::VisionComputeShaders::Transition(cmd_list, motion_res, motion_state, D3D12_RESOURCE_STATE_COMMON);
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_fg_depth.get(), m_fg_depth_state, D3D12_RESOURCE_STATE_COMMON);
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_fg_gen_srgb[0].get(), m_fg_gen_srgb_state[0], D3D12_RESOURCE_STATE_COMMON);

		if (m_fsr_fg.Generate(
				cmd_list, m_fg_work_srgb.get(), motion_res, m_fg_depth.get(), m_fg_gen_srgb[0].get(), reset_fg, elapsed_ms))
		{
			produced = 1;
		}
	}

	m_fg_flow.AdvanceFrame();
	m_fg_has_prev_frame = true;

	// Never display an uninitialized generated buffer on the very first reset frame.
	if (reset_fg)
		produced = 0;

	const D3D12CommandList& cur_gs_cmd = dev.GetCommandList();
	for (u32 i = 0; i < produced; ++i)
	{
		Vision::VisionComputeShaders::Transition(
			cmd_list, m_fg_gen_srgb[i].get(), m_fg_gen_srgb_state[i], D3D12_RESOURCE_STATE_COPY_SOURCE);
		m_gs_fg_outputs[i]->SetState(GSTexture::State::Dirty);
		m_gs_fg_outputs[i]->TransitionToState(cur_gs_cmd, GSTexture12::ResourceState::CopyDst);

		D3D12_TEXTURE_COPY_LOCATION out_src{};
		out_src.pResource = m_fg_gen_srgb[i].get();
		out_src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		D3D12_TEXTURE_COPY_LOCATION out_dst{};
		out_dst.pResource = m_gs_fg_outputs[i]->GetResource();
		out_dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		cmd_list->CopyTextureRegion(&out_dst, 0, 0, 0, &out_src, nullptr);

		m_gs_fg_outputs[i]->TransitionToState(cur_gs_cmd, GSTexture12::ResourceState::PixelShaderResource);
		m_gs_fg_outputs[i]->SetUseFenceCounter(dev.GetCurrentFenceValue());
		out_gen_tex[i] = m_gs_fg_outputs[i];
	}

	dev.RestoreDescriptorHeapsAndState();
	return produced;
}
