// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "VisionOpticalFlow.h"

#include <algorithm>
#include <cstdio>

namespace Vision
{
	namespace
	{
		constexpr uint32_t kNvidiaVendorId = 0x10DEu;
		using PFN_NvOFGetMaxSupportedApiVersion = NV_OF_STATUS(NVOFAPI*)(uint32_t*);
		using PFN_NvOFAPICreateInstanceD3D12 = NV_OF_STATUS(NVOFAPI*)(uint32_t, NV_OF_D3D12_API_FUNCTION_LIST*);
	} // namespace

	VisionOpticalFlow::~VisionOpticalFlow()
	{
		Shutdown();
	}

	bool VisionOpticalFlow::CreateCommittedTex(uint32_t w,
		uint32_t h,
		DXGI_FORMAT fmt,
		D3D12_RESOURCE_FLAGS flags,
		Microsoft::WRL::ComPtr<ID3D12Resource>& out_res)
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

		const HRESULT hr = m_device->CreateCommittedResource(
			&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&out_res));
		return SUCCEEDED(hr);
	}

	bool VisionOpticalFlow::Initialize(ID3D12Device* device,
		uint32_t vendor_id,
		uint32_t width,
		uint32_t height,
		OpticalFlowMode mode,
		LogCallback log_cb)
	{
		Shutdown();
		m_device = device;
		m_log = log_cb;
		m_mode = mode;
		m_width = width;
		m_height = height;
		m_coarse_w = std::max<uint32_t>(8u, (width + 3u) / 4u);
		m_coarse_h = std::max<uint32_t>(8u, (height + 3u) / 4u);
		m_cur_slot = 0;
		m_has_prev = false;
		m_zero_initialized = false;

		if (!m_device || width < 32 || height < 32)
			return false;

		if (!CreateCommittedTex(width, height, DXGI_FORMAT_R16G16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_zero_motion))
			return false;
		m_zero_motion_state = D3D12_RESOURCE_STATE_COMMON;

		if (mode == OpticalFlowMode::Disabled)
		{
			EmitLog(m_log, false, "Vision-OF", "Optical flow disabled; using zero motion vectors.");
			return true;
		}

		for (int i = 0; i < 2; ++i)
		{
			if (!CreateCommittedTex(width, height, DXGI_FORMAT_R8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_luma[i]) ||
				!CreateCommittedTex(m_coarse_w, m_coarse_h, DXGI_FORMAT_R8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
					m_coarse_luma[i]))
			{
				Shutdown();
				return false;
			}
			m_luma_state[i] = D3D12_RESOURCE_STATE_COMMON;
		}

		if (!CreateCommittedTex(m_coarse_w, m_coarse_h, DXGI_FORMAT_R16G16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
				m_coarse_flow) ||
			!CreateCommittedTex(width, height, DXGI_FORMAT_R16G16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, m_flow_out))
		{
			Shutdown();
			return false;
		}
		m_flow_out_state = D3D12_RESOURCE_STATE_COMMON;

		const bool try_nvof =
			(mode == OpticalFlowMode::NVOF) || (mode == OpticalFlowMode::Auto && vendor_id == kNvidiaVendorId);
		if (try_nvof && TryInitNvof(device))
		{
			m_use_nvof = true;
			EmitLog(m_log, false, "Vision-OF", "Using hardware NVIDIA Optical Flow (nvofapi64.dll).");
			return true;
		}

		if (mode == OpticalFlowMode::NVOF)
			EmitLog(m_log, false, "Vision-OF", "NVIDIA Optical Flow unavailable; falling back to GPU compute optical flow.");
		else
			EmitLog(m_log, false, "Vision-OF", "Using GPU compute optical flow.");

		m_use_nvof = false;
		return true;
	}

	bool VisionOpticalFlow::TryInitNvof(ID3D12Device* device)
	{
		D3D12_FEATURE_DATA_FORMAT_SUPPORT bgra_support{DXGI_FORMAT_B8G8R8A8_UNORM};
		if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &bgra_support, sizeof(bgra_support))) ||
			(bgra_support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) == 0)
		{
			return false;
		}

		m_nvof_dll = LoadLibraryExW(L"nvofapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (!m_nvof_dll)
			return false;

		auto get_max_ver =
			reinterpret_cast<PFN_NvOFGetMaxSupportedApiVersion>(GetProcAddress(m_nvof_dll, "NvOFGetMaxSupportedApiVersion"));
		auto create_inst =
			reinterpret_cast<PFN_NvOFAPICreateInstanceD3D12>(GetProcAddress(m_nvof_dll, "NvOFAPICreateInstanceD3D12"));
		if (!get_max_ver || !create_inst)
		{
			ShutdownNvof();
			return false;
		}

		uint32_t max_ver = 0;
		if (get_max_ver(&max_ver) != NV_OF_SUCCESS)
		{
			ShutdownNvof();
			return false;
		}
		if (create_inst(max_ver, &m_nvof_fns) != NV_OF_SUCCESS || !m_nvof_fns.nvCreateOpticalFlowD3D12 ||
			!m_nvof_fns.nvOFInit || !m_nvof_fns.nvOFRegisterResourceD3D12 || !m_nvof_fns.nvOFUnregisterResourceD3D12 ||
			!m_nvof_fns.nvOFExecuteD3D12 || !m_nvof_fns.nvOFDestroy || !m_nvof_fns.nvOFGetCaps)
		{
			ShutdownNvof();
			return false;
		}

		if (m_nvof_fns.nvCreateOpticalFlowD3D12(device, &m_nvof_handle) != NV_OF_SUCCESS || !m_nvof_handle)
		{
			ShutdownNvof();
			return false;
		}

		uint32_t grid_count = 0;
		if (m_nvof_fns.nvOFGetCaps(m_nvof_handle, NV_OF_CAPS_SUPPORTED_OUTPUT_GRID_SIZES, nullptr, &grid_count) !=
				NV_OF_SUCCESS ||
			grid_count == 0 || grid_count > 64)
		{
			ShutdownNvof();
			return false;
		}

		uint32_t grids[64]{};
		uint32_t filled = grid_count;
		if (m_nvof_fns.nvOFGetCaps(m_nvof_handle, NV_OF_CAPS_SUPPORTED_OUTPUT_GRID_SIZES, grids, &filled) != NV_OF_SUCCESS ||
			filled == 0)
		{
			ShutdownNvof();
			return false;
		}

		m_nvof_grid = 0;
		for (uint32_t i = 0; i < filled; ++i)
		{
			if (grids[i] == 4)
			{
				m_nvof_grid = 4;
				break;
			}
		}
		if (m_nvof_grid == 0)
			m_nvof_grid = grids[0];

		auto check_cap = [&](NV_OF_CAPS cap, uint32_t& out) -> bool {
			uint32_t one = 1;
			return m_nvof_fns.nvOFGetCaps(m_nvof_handle, cap, &out, &one) == NV_OF_SUCCESS;
		};
		uint32_t min_w = 0, max_w = 0, min_h = 0, max_h = 0;
		if (!check_cap(NV_OF_CAPS_WIDTH_MIN, min_w) || !check_cap(NV_OF_CAPS_WIDTH_MAX, max_w) ||
			!check_cap(NV_OF_CAPS_HEIGHT_MIN, min_h) || !check_cap(NV_OF_CAPS_HEIGHT_MAX, max_h) ||
			m_width < min_w || m_width > max_w || m_height < min_h || m_height > max_h)
		{
			ShutdownNvof();
			return false;
		}

		m_nvof_grid_w = (m_width + m_nvof_grid - 1u) / m_nvof_grid;
		m_nvof_grid_h = (m_height + m_nvof_grid - 1u) / m_nvof_grid;

		for (int i = 0; i < 2; ++i)
		{
			if (!CreateCommittedTex(m_width, m_height, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
					m_bgra[i]))
			{
				ShutdownNvof();
				return false;
			}
			m_bgra_state[i] = D3D12_RESOURCE_STATE_COMMON;
		}

		if (!CreateCommittedTex(m_nvof_grid_w, m_nvof_grid_h, DXGI_FORMAT_R16G16_SINT, D3D12_RESOURCE_FLAG_NONE,
				m_nvof_raw_flow) ||
			!CreateCommittedTex(m_nvof_grid_w, m_nvof_grid_h, DXGI_FORMAT_R8_UINT, D3D12_RESOURCE_FLAG_NONE, m_nvof_raw_cost))
		{
			ShutdownNvof();
			return false;
		}

		NV_OF_INIT_PARAMS init{};
		init.width = m_width;
		init.height = m_height;
		init.outGridSize = static_cast<NV_OF_OUTPUT_VECTOR_GRID_SIZE>(m_nvof_grid);
		init.mode = NV_OF_MODE_OPTICALFLOW;
		init.perfLevel = NV_OF_PERF_LEVEL_FAST;
		init.enableExternalHints = NV_OF_FALSE;
		init.enableOutputCost = NV_OF_TRUE;
		init.predDirection = NV_OF_PRED_DIRECTION_FORWARD;
		init.enableGlobalFlow = NV_OF_FALSE;
		init.inputBufferFormat = NV_OF_BUFFER_FORMAT_ABGR8;

		if (m_nvof_fns.nvOFInit(m_nvof_handle, &init) != NV_OF_SUCCESS)
		{
			ShutdownNvof();
			return false;
		}

		if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_nvof_in_fence))) ||
			FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_nvof_out_fence))))
		{
			ShutdownNvof();
			return false;
		}

		Microsoft::WRL::ComPtr<ID3D12Fence> reg_fence;
		if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&reg_fence))))
		{
			ShutdownNvof();
			return false;
		}
		HANDLE reg_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (!reg_event)
		{
			ShutdownNvof();
			return false;
		}

		uint64_t reg_step = 0;
		auto reg_res = [&](ID3D12Resource* res, NvOFGPUBufferHandle& out_h) -> bool {
			NV_OF_REGISTER_RESOURCE_PARAMS_D3D12 reg{};
			reg.resource = res;
			reg.hOFGpuBuffer = &out_h;
			reg.inputFencePoint = reg_step ? NV_OF_FENCE_POINT{reg_fence.Get(), reg_step}
										   : NV_OF_FENCE_POINT{m_nvof_in_fence.Get(), 0};
			reg.outputFencePoint = {reg_fence.Get(), reg_step + 1};
			if (m_nvof_fns.nvOFRegisterResourceD3D12(m_nvof_handle, &reg) != NV_OF_SUCCESS || !out_h)
				return false;
			++reg_step;
			return true;
		};

		const bool reg_ok = reg_res(m_bgra[0].Get(), m_h_bgra[0]) && reg_res(m_bgra[1].Get(), m_h_bgra[1]) &&
			reg_res(m_nvof_raw_flow.Get(), m_h_raw_flow) && reg_res(m_nvof_raw_cost.Get(), m_h_raw_cost);

		if (reg_step > 0 && reg_fence->GetCompletedValue() < reg_step)
		{
			if (SUCCEEDED(reg_fence->SetEventOnCompletion(reg_step, reg_event)))
				WaitForSingleObject(reg_event, 5000);
		}
		CloseHandle(reg_event);

		if (!reg_ok)
		{
			ShutdownNvof();
			return false;
		}

		m_nvof_in_val = 0;
		m_nvof_out_val = 1;
		return true;
	}

	void VisionOpticalFlow::ShutdownNvof()
	{
		if (m_nvof_handle && m_nvof_fns.nvOFUnregisterResourceD3D12)
		{
			auto unreg = [&](NvOFGPUBufferHandle& h) {
				if (!h)
					return;
				NV_OF_UNREGISTER_RESOURCE_PARAMS_D3D12 up{};
				up.hOFGpuBuffer = h;
				m_nvof_fns.nvOFUnregisterResourceD3D12(&up);
				h = nullptr;
			};
			unreg(m_h_raw_cost);
			unreg(m_h_raw_flow);
			unreg(m_h_bgra[1]);
			unreg(m_h_bgra[0]);
		}

		// Release D3D12 resources AFTER unregister and BEFORE nvOFDestroy/FreeLibrary.
		m_nvof_raw_cost.Reset();
		m_nvof_raw_flow.Reset();
		m_bgra[1].Reset();
		m_bgra[0].Reset();
		m_nvof_out_fence.Reset();
		m_nvof_in_fence.Reset();

		if (m_nvof_handle && m_nvof_fns.nvOFDestroy)
		{
			m_nvof_fns.nvOFDestroy(m_nvof_handle);
			m_nvof_handle = nullptr;
		}
		m_nvof_fns = {};
		if (m_nvof_dll)
		{
			FreeLibrary(m_nvof_dll);
			m_nvof_dll = nullptr;
		}
		m_use_nvof = false;
	}

	void VisionOpticalFlow::Shutdown()
	{
		ShutdownNvof();
		m_zero_motion.Reset();
		m_flow_out.Reset();
		m_coarse_flow.Reset();
		for (int i = 0; i < 2; ++i)
		{
			m_coarse_luma[i].Reset();
			m_luma[i].Reset();
			m_luma_state[i] = D3D12_RESOURCE_STATE_COMMON;
			m_bgra_state[i] = D3D12_RESOURCE_STATE_COMMON;
		}
		m_device = nullptr;
		m_has_prev = false;
		m_zero_initialized = false;
	}

	ID3D12Resource* VisionOpticalFlow::Execute(ID3D12GraphicsCommandList*& cmd_list,
		ID3D12CommandQueue* queue,
		VisionComputeShaders& shaders,
		bool reset,
		FlushCommandListFn flush_fn,
		void* flush_ctx)
	{
		if (!m_zero_initialized && m_zero_motion)
		{
			VisionComputeShaders::Transition(
				cmd_list, m_zero_motion.Get(), m_zero_motion_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
			shaders.DispatchFillConstant(cmd_list, m_zero_motion.Get(), m_width, m_height, 0.0f, 0.0f, 0.0f, 0.0f);
			VisionComputeShaders::Transition(
				cmd_list, m_zero_motion.Get(), m_zero_motion_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			m_zero_initialized = true;
		}

		if (m_mode == OpticalFlowMode::Disabled)
		{
			VisionComputeShaders::Transition(
				cmd_list, m_zero_motion.Get(), m_zero_motion_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			return m_zero_motion.Get();
		}

		if (reset || !m_has_prev)
		{
			m_has_prev = true;
			VisionComputeShaders::Transition(
				cmd_list, m_zero_motion.Get(), m_zero_motion_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			return m_zero_motion.Get();
		}

		const uint32_t cur = m_cur_slot;
		const uint32_t prev = 1u - cur;

		if (m_use_nvof && queue && flush_fn)
		{
			VisionComputeShaders::Transition(cmd_list, m_bgra[cur].Get(), m_bgra_state[cur], D3D12_RESOURCE_STATE_COMMON);
			VisionComputeShaders::Transition(cmd_list, m_bgra[prev].Get(), m_bgra_state[prev], D3D12_RESOURCE_STATE_COMMON);

			cmd_list = flush_fn(flush_ctx);
			if (!cmd_list)
				return m_zero_motion.Get();

			++m_nvof_in_val;
			queue->Signal(m_nvof_in_fence.Get(), m_nvof_in_val);

			NV_OF_FENCE_POINT in_pt{m_nvof_in_fence.Get(), m_nvof_in_val};
			NV_OF_FENCE_POINT out_pt{m_nvof_out_fence.Get(), m_nvof_out_val};
			NV_OF_EXECUTE_INPUT_PARAMS_D3D12 in_p{};
			in_p.inputFrame = m_h_bgra[cur];
			in_p.referenceFrame = m_h_bgra[prev];
			in_p.disableTemporalHints = NV_OF_TRUE;
			in_p.numFencePoints = 1;
			in_p.fencePoint = &in_pt;

			NV_OF_EXECUTE_OUTPUT_PARAMS_D3D12 out_p{};
			out_p.outputBuffer = m_h_raw_flow;
			out_p.outputCostBuffer = m_h_raw_cost;
			out_p.fencePoint = &out_pt;

			const NV_OF_STATUS st = m_nvof_fns.nvOFExecuteD3D12(m_nvof_handle, &in_p, &out_p);
			if (st == NV_OF_SUCCESS)
			{
				queue->Wait(m_nvof_out_fence.Get(), m_nvof_out_val);
				++m_nvof_out_val;

				VisionComputeShaders::Transition(
					cmd_list, m_luma[prev].Get(), m_luma_state[prev], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
				VisionComputeShaders::Transition(
					cmd_list, m_luma[cur].Get(), m_luma_state[cur], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
				VisionComputeShaders::Transition(
					cmd_list, m_flow_out.Get(), m_flow_out_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

				D3D12_RESOURCE_BARRIER raw_in[2]{};
				raw_in[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
				raw_in[0].Transition = {m_nvof_raw_flow.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
					D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
				raw_in[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
				raw_in[1].Transition = {m_nvof_raw_cost.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
					D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
				cmd_list->ResourceBarrier(2, raw_in);

				shaders.DispatchNvofDensify(cmd_list, m_nvof_raw_flow.Get(), m_nvof_raw_cost.Get(), m_luma[prev].Get(),
					m_luma[cur].Get(), m_flow_out.Get(), m_nvof_grid_w, m_nvof_grid_h, m_width, m_height, m_nvof_grid,
					200u);

				D3D12_RESOURCE_BARRIER raw_out[2]{};
				raw_out[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
				raw_out[0].Transition = {m_nvof_raw_flow.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
					D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON};
				raw_out[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
				raw_out[1].Transition = {m_nvof_raw_cost.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
					D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON};
				cmd_list->ResourceBarrier(2, raw_out);

				VisionComputeShaders::Transition(
					cmd_list, m_flow_out.Get(), m_flow_out_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
				return m_flow_out.Get();
			}

			EmitLog(m_log, true, "Vision-OF", "nvOFExecuteD3D12 failed; falling back to GPU compute optical flow.");
			ShutdownNvof();
		}

		VisionComputeShaders::Transition(
			cmd_list, m_luma[prev].Get(), m_luma_state[prev], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		VisionComputeShaders::Transition(
			cmd_list, m_luma[cur].Get(), m_luma_state[cur], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		VisionComputeShaders::Transition(cmd_list, m_flow_out.Get(), m_flow_out_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

		shaders.DispatchGpuOpticalFlow(cmd_list, m_luma[prev].Get(), m_luma[cur].Get(), m_coarse_luma[prev].Get(),
			m_coarse_luma[cur].Get(), m_coarse_flow.Get(), m_flow_out.Get(), m_width, m_height, m_coarse_w, m_coarse_h);

		VisionComputeShaders::Transition(
			cmd_list, m_flow_out.Get(), m_flow_out_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		return m_flow_out.Get();
	}
} // namespace Vision
