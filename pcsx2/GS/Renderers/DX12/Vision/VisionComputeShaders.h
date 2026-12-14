// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "VisionTypes.h"

#include <wrl/client.h>
#include <cstdint>

namespace Vision
{
	class VisionComputeShaders
	{
	public:
		VisionComputeShaders() = default;
		~VisionComputeShaders();

		VisionComputeShaders(const VisionComputeShaders&) = delete;
		VisionComputeShaders& operator=(const VisionComputeShaders&) = delete;

		bool Initialize(ID3D12Device* device, LogCallback log_cb);
		void Shutdown();

		bool IsInitialized() const { return m_initialized; }

		void BindPipelineState(ID3D12GraphicsCommandList* cmd_list);

		// Convert/crop/scale R8G8B8A8_UNORM sRGB input into R16G16B16A16_FLOAT linear + R8_UNORM luma (and optional B8G8R8A8_UNORM).
		void DispatchSrgbToLinear(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* src_srgb,
			ID3D12Resource* dst_linear,
			ID3D12Resource* dst_luma,
			ID3D12Resource* dst_bgra,
			uint32_t src_x,
			uint32_t src_y,
			uint32_t src_crop_w,
			uint32_t src_crop_h,
			uint32_t dst_w,
			uint32_t dst_h);

		// Convert R16G16B16A16_FLOAT linear output back to R8G8B8A8_UNORM sRGB (with optional RCAS sharpening).
		void DispatchLinearToSrgb(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* src_linear,
			ID3D12Resource* dst_srgb,
			uint32_t width,
			uint32_t height,
			float sharpness = 0.0f);

		// Resample and rescale R16G16_FLOAT pixel motion vectors from src_w x src_h to dst_w x dst_h.
		void DispatchScaleMotion(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* src_flow,
			ID3D12Resource* dst_flow,
			uint32_t src_w,
			uint32_t src_h,
			uint32_t dst_w,
			uint32_t dst_h);

		// Fill R32_FLOAT constant depth texture (e.g. 0.9f) or R16G16_FLOAT zero motion texture.
		void DispatchFillConstant(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* dst_tex,
			uint32_t width,
			uint32_t height,
			float v0,
			float v1,
			float v2,
			float v3);

		// Bilinear resize/crop R8G8B8A8_UNORM (or BGRA8) into R8G8B8A8_UNORM and optionally R8_UNORM luma / BGRA8.
		void DispatchScaleCopy(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* src_tex,
			ID3D12Resource* dst_rgba,
			ID3D12Resource* dst_luma,
			ID3D12Resource* dst_bgra,
			float uv_x0,
			float uv_y0,
			float uv_x1,
			float uv_y1,
			uint32_t dst_w,
			uint32_t dst_h);

		// Expand NVOF S10.5 R16G16_SINT + R8_UINT cost grid into dense R16G16_FLOAT current->previous pixel motion.
		void DispatchNvofDensify(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* raw_flow,
			ID3D12Resource* raw_cost,
			ID3D12Resource* prev_luma,
			ID3D12Resource* cur_luma,
			ID3D12Resource* flow_out,
			uint32_t grid_w,
			uint32_t grid_h,
			uint32_t working_w,
			uint32_t working_h,
			uint32_t grid_size,
			uint32_t cost_threshold);

		// Vendor-agnostic GPU optical flow using luma pyramid + coarse block search + Lucas-Kanade subpixel refinement.
		void DispatchGpuOpticalFlow(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* prev_luma,
			ID3D12Resource* cur_luma,
			ID3D12Resource* prev_coarse_luma,
			ID3D12Resource* cur_coarse_luma,
			ID3D12Resource* coarse_flow,
			ID3D12Resource* flow_out,
			uint32_t width,
			uint32_t height,
			uint32_t coarse_w,
			uint32_t coarse_h);

		static void Transition(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* resource,
			D3D12_RESOURCE_STATES& tracked_state,
			D3D12_RESOURCE_STATES target_state);

	private:
		struct DescriptorAlloc
		{
			D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu{};
			D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu{};
			D3D12_CPU_DESCRIPTOR_HANDLE uav_cpu{};
			D3D12_GPU_DESCRIPTOR_HANDLE uav_gpu{};
		};

		bool CompileComputePSO(const char* hlsl,
			const char* entry_point,
			Microsoft::WRL::ComPtr<ID3D12PipelineState>& out_pso);
		DescriptorAlloc AllocateSlot();
		void StageSrv(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, ID3D12Resource* res);
		void StageNullSrv(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, DXGI_FORMAT fmt);
		void StageUav(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, ID3D12Resource* res);
		void StageNullUav(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, DXGI_FORMAT fmt);

		static constexpr uint32_t kDescriptorsPerSlot = 8; // 4 SRVs + 4 UAVs
		static constexpr uint32_t kMaxSlots = 512;
		static constexpr uint32_t kTotalDescriptors = kDescriptorsPerSlot * kMaxSlots;

		ID3D12Device* m_device = nullptr;
		LogCallback m_log = nullptr;
		bool m_initialized = false;

		Microsoft::WRL::ComPtr<ID3D12RootSignature> m_root_sig;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_heap;
		uint32_t m_desc_size = 0;
		uint32_t m_slot_cursor = 0;

		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_srgb_to_linear;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_linear_to_srgb;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_scale_motion;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_fill_const;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_fill_const_r32;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_fill_const_rg16;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_scale_copy;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_nvof_densify;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_luma_downsample;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_gpu_of_coarse;
		Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso_gpu_of_refine;
	};
} // namespace Vision
