// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "VisionComputeShaders.h"
#include "VisionNvofApi.h"
#include "VisionTypes.h"

#include <wrl/client.h>
#include <cstdint>

namespace Vision
{
	class VisionOpticalFlow
	{
	public:
		VisionOpticalFlow() = default;
		~VisionOpticalFlow();

		VisionOpticalFlow(const VisionOpticalFlow&) = delete;
		VisionOpticalFlow& operator=(const VisionOpticalFlow&) = delete;

		bool Initialize(ID3D12Device* device,
			uint32_t vendor_id,
			uint32_t width,
			uint32_t height,
			OpticalFlowMode mode,
			LogCallback log_cb);
		void Shutdown();

		bool UsesNvof() const { return m_use_nvof; }
		bool NeedsBgraInput() const { return m_use_nvof; }
		bool IsDisabled() const { return m_mode == OpticalFlowMode::Disabled; }

		uint32_t CurrentSlot() const { return m_cur_slot; }
		ID3D12Resource* PreviousLuma() const { return m_luma[1u - m_cur_slot].Get(); }
		ID3D12Resource* CurrentLuma() const { return m_luma[m_cur_slot].Get(); }
		D3D12_RESOURCE_STATES& PreviousLumaState() { return m_luma_state[1u - m_cur_slot]; }
		D3D12_RESOURCE_STATES& CurrentLumaState() { return m_luma_state[m_cur_slot]; }

		ID3D12Resource* CurrentBgra() const { return m_bgra[m_cur_slot].Get(); }
		D3D12_RESOURCE_STATES& CurrentBgraState() { return m_bgra_state[m_cur_slot]; }

		ID3D12Resource* MotionTexture() const { return m_flow_out.Get(); }
		D3D12_RESOURCE_STATES& MotionState() { return m_flow_out_state; }

		ID3D12Resource* ZeroMotionTexture() const { return m_zero_motion.Get(); }
		D3D12_RESOURCE_STATES& ZeroMotionState() { return m_zero_motion_state; }

		// Computes optical flow into MotionTexture() (left in NON_PIXEL_SHADER_RESOURCE) or returns ZeroMotionTexture() on reset/disabled.
		// If NVOF is active, `flush_queue_fn` executes the active command list so the queue can signal `in_fence` before nvOFExecuteD3D12.
		using FlushCommandListFn = ID3D12GraphicsCommandList* (*)(void* user_ctx);
		ID3D12Resource* Execute(ID3D12GraphicsCommandList*& cmd_list,
			ID3D12CommandQueue* queue,
			VisionComputeShaders& shaders,
			bool reset,
			FlushCommandListFn flush_fn,
			void* flush_ctx);

		void AdvanceFrame() { m_cur_slot = 1u - m_cur_slot; }

	private:
		bool TryInitNvof(ID3D12Device* device);
		void ShutdownNvof();
		bool CreateCommittedTex(uint32_t w,
			uint32_t h,
			DXGI_FORMAT fmt,
			D3D12_RESOURCE_FLAGS flags,
			Microsoft::WRL::ComPtr<ID3D12Resource>& out_res);

		ID3D12Device* m_device = nullptr;
		LogCallback m_log = nullptr;
		OpticalFlowMode m_mode = OpticalFlowMode::Auto;
		uint32_t m_width = 0;
		uint32_t m_height = 0;
		uint32_t m_coarse_w = 0;
		uint32_t m_coarse_h = 0;
		uint32_t m_cur_slot = 0;
		bool m_has_prev = false;
		bool m_use_nvof = false;
		bool m_zero_initialized = false;

		Microsoft::WRL::ComPtr<ID3D12Resource> m_luma[2];
		D3D12_RESOURCE_STATES m_luma_state[2]{D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON};
		Microsoft::WRL::ComPtr<ID3D12Resource> m_coarse_luma[2];
		Microsoft::WRL::ComPtr<ID3D12Resource> m_coarse_flow;
		Microsoft::WRL::ComPtr<ID3D12Resource> m_flow_out;
		D3D12_RESOURCE_STATES m_flow_out_state = D3D12_RESOURCE_STATE_COMMON;
		Microsoft::WRL::ComPtr<ID3D12Resource> m_zero_motion;
		D3D12_RESOURCE_STATES m_zero_motion_state = D3D12_RESOURCE_STATE_COMMON;

		// NVOF state
		HMODULE m_nvof_dll = nullptr;
		NV_OF_D3D12_API_FUNCTION_LIST m_nvof_fns{};
		NvOFHandle m_nvof_handle = nullptr;
		uint32_t m_nvof_grid = 4;
		uint32_t m_nvof_grid_w = 0;
		uint32_t m_nvof_grid_h = 0;
		Microsoft::WRL::ComPtr<ID3D12Resource> m_bgra[2];
		D3D12_RESOURCE_STATES m_bgra_state[2]{D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON};
		Microsoft::WRL::ComPtr<ID3D12Resource> m_nvof_raw_flow;
		Microsoft::WRL::ComPtr<ID3D12Resource> m_nvof_raw_cost;
		NvOFGPUBufferHandle m_h_bgra[2]{};
		NvOFGPUBufferHandle m_h_raw_flow = nullptr;
		NvOFGPUBufferHandle m_h_raw_cost = nullptr;
		Microsoft::WRL::ComPtr<ID3D12Fence> m_nvof_in_fence;
		Microsoft::WRL::ComPtr<ID3D12Fence> m_nvof_out_fence;
		uint64_t m_nvof_in_val = 0;
		uint64_t m_nvof_out_val = 1;
	};
} // namespace Vision
