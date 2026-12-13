// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "VisionNgxCore.h"
#include "VisionTypes.h"

#include <cstdint>

namespace Vision
{
	class VisionDlssSr
	{
	public:
		struct CreateDesc
		{
			uint32_t input_width = 0;
			uint32_t input_height = 0;
			uint32_t output_width = 0;
			uint32_t output_height = 0;
			SRQuality quality = SRQuality::Quality;
			DLSSModel model = DLSSModel::PresetK;
			bool hdr = false;
		};

		struct EvalDesc
		{
			ID3D12Resource* color = nullptr;
			ID3D12Resource* output = nullptr;
			ID3D12Resource* depth = nullptr;
			ID3D12Resource* motion_vectors = nullptr;
			bool reset = false;
			float sharpness = 0.0f;
		};

		VisionDlssSr() = default;
		~VisionDlssSr();

		VisionDlssSr(const VisionDlssSr&) = delete;
		VisionDlssSr& operator=(const VisionDlssSr&) = delete;

		bool Create(VisionNgxCore& core,
			ID3D12GraphicsCommandList* cmd_list,
			NVSDK_NGX_Parameter* params,
			const CreateDesc& desc,
			LogCallback log_cb);
		void Release();
		bool Evaluate(ID3D12GraphicsCommandList* cmd_list,
			NVSDK_NGX_Parameter* params,
			const EvalDesc& desc);

		bool IsCreated() const { return m_handle != nullptr || m_bypass; }
		bool IsBypass() const { return m_bypass; }
		uint64_t LastCreateResult() const { return m_create_result; }

	private:
		VisionNgxFunctions m_funcs{};
		NVSDK_NGX_Handle* m_handle = nullptr;
		LogCallback m_log = nullptr;
		uint64_t m_create_result = 0;
		uint32_t m_in_width = 0;
		uint32_t m_in_height = 0;
		uint32_t m_out_width = 0;
		uint32_t m_out_height = 0;
		bool m_bypass = false;
	};

	class VisionDlssFg
	{
	public:
		struct Capability
		{
			bool available = false;
			bool needs_updated_driver = false;
			uint32_t multi_frame_count_max = 0;
			int64_t feature_init_result = 0;
		};

		struct CreateDesc
		{
			uint32_t width = 0;
			uint32_t height = 0;
			uint32_t render_width = 0;
			uint32_t render_height = 0;
			DXGI_FORMAT backbuffer_format = DXGI_FORMAT_R8G8B8A8_UNORM;
		};

		struct EvalDesc
		{
			ID3D12Resource* backbuffer = nullptr;
			ID3D12Resource* depth = nullptr;
			ID3D12Resource* motion_vectors = nullptr;
			ID3D12Resource* output_interpolated = nullptr;
			ID3D12Resource* output_disable_interpolation = nullptr;
			uint64_t frame_id = 0;
			uint32_t multi_frame_count = 1;
			uint32_t multi_frame_index = 1;
			bool reset = false;
		};

		VisionDlssFg() = default;
		~VisionDlssFg();

		VisionDlssFg(const VisionDlssFg&) = delete;
		VisionDlssFg& operator=(const VisionDlssFg&) = delete;

		static bool QueryCapability(VisionNgxCore& core, Capability& out_caps, LogCallback log_cb);

		bool Create(VisionNgxCore& core,
			ID3D12GraphicsCommandList* cmd_list,
			NVSDK_NGX_Parameter* params,
			const CreateDesc& desc,
			LogCallback log_cb);
		void Release();
		bool Evaluate(ID3D12GraphicsCommandList* cmd_list,
			NVSDK_NGX_Parameter* params,
			const EvalDesc& desc);

		bool IsCreated() const { return m_handle != nullptr; }
		bool HasFailed() const { return m_fatal; }
		uint64_t LastCreateResult() const { return m_create_result; }

	private:
		VisionNgxFunctions m_funcs{};
		NVSDK_NGX_Handle* m_handle = nullptr;
		LogCallback m_log = nullptr;
		uint64_t m_create_result = 0;
		uint32_t m_width = 0;
		uint32_t m_height = 0;
		bool m_fatal = false;
	};
} // namespace Vision
