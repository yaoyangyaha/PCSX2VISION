// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "VisionFfxApi.h"
#include "VisionTypes.h"

#include <cstdint>
#include <string>

namespace Vision
{
	class VisionFsrSr
	{
	public:
		VisionFsrSr() = default;
		~VisionFsrSr();

		VisionFsrSr(const VisionFsrSr&) = delete;
		VisionFsrSr& operator=(const VisionFsrSr&) = delete;

		bool Initialize(ID3D12Device* device,
			const std::wstring& app_dir,
			const std::wstring& data_dir,
			uint32_t max_render_w,
			uint32_t max_render_h,
			uint32_t max_upscale_w,
			uint32_t max_upscale_h,
			bool hdr,
			FSRVersion version_mode,
			LogCallback log_cb);
		void Release();

		bool Evaluate(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* color,
			ID3D12Resource* motion,
			ID3D12Resource* depth,
			ID3D12Resource* output,
			uint32_t render_w,
			uint32_t render_h,
			uint32_t upscale_w,
			uint32_t upscale_h,
			bool reset,
			float frame_time_ms,
			float sharpness);

		bool IsCreated() const { return m_context != nullptr; }
		const std::string& ProviderVersion() const { return m_provider_version; }

	private:
		ffxFunctions m_funcs{};
		ffxContext m_context = nullptr;
		LogCallback m_log = nullptr;
		std::string m_provider_version;
		uint32_t m_max_render_w = 0;
		uint32_t m_max_render_h = 0;
		uint32_t m_max_upscale_w = 0;
		uint32_t m_max_upscale_h = 0;
	};

	class VisionFsrFg
	{
	public:
		VisionFsrFg() = default;
		~VisionFsrFg();

		VisionFsrFg(const VisionFsrFg&) = delete;
		VisionFsrFg& operator=(const VisionFsrFg&) = delete;

		bool Initialize(ID3D12Device* device,
			const std::wstring& app_dir,
			const std::wstring& data_dir,
			uint32_t width,
			uint32_t height,
			DXGI_FORMAT format,
			LogCallback log_cb);
		void Release();

		bool Generate(ID3D12GraphicsCommandList* cmd_list,
			ID3D12Resource* color,
			ID3D12Resource* motion,
			ID3D12Resource* depth,
			ID3D12Resource* output,
			bool reset,
			float elapsed_ms);

		bool IsCreated() const { return m_context != nullptr && !m_failed; }
		bool HasFailed() const { return m_failed; }
		const std::string& ProviderVersion() const { return m_provider_version; }

	private:
		ffxFunctions m_funcs{};
		ffxContext m_context = nullptr;
		LogCallback m_log = nullptr;
		std::string m_provider_version;
		uint64_t m_frame_id = 0;
		uint32_t m_width = 0;
		uint32_t m_height = 0;
		uint32_t m_backbuffer_format = 0;
		bool m_failed = false;
	};
} // namespace Vision
