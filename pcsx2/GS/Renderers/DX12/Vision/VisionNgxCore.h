// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "VisionNgxApi.h"
#include "VisionTypes.h"

#include <string>
#include <vector>

namespace Vision
{
	class VisionNgxCore
	{
	public:
		VisionNgxCore() = default;
		~VisionNgxCore();

		VisionNgxCore(const VisionNgxCore&) = delete;
		VisionNgxCore& operator=(const VisionNgxCore&) = delete;

		bool Initialize(ID3D12Device* device,
			const std::wstring& app_dir,
			const std::wstring& data_dir,
			const std::wstring& cache_dir,
			LogCallback log_cb);
		void Shutdown();

		bool IsInitialized() const { return m_initialized; }
		uint64_t LastInitResult() const { return m_init_result; }
		const VisionNgxFunctions& Functions() const { return m_funcs; }
		const std::wstring& ResolvedRuntimeDir() const { return m_runtime_dir; }

		NVSDK_NGX_Parameter* AllocateParameters();
		NVSDK_NGX_Parameter* GetCapabilityParameters();
		void DestroyParameters(NVSDK_NGX_Parameter* params);

		static std::string ResultToString(uint64_t result);

	private:
		bool LoadNgxCoreLibrary(const std::wstring& app_dir, const std::wstring& data_dir, LogCallback log_cb);

		HMODULE m_module = nullptr;
		ID3D12Device* m_device = nullptr;
		VisionNgxFunctions m_funcs{};
		LogCallback m_log = nullptr;
		bool m_initialized = false;
		uint64_t m_init_result = 0;
		std::wstring m_runtime_dir;
		std::vector<NVSDK_NGX_Parameter*> m_live_params;
	};
} // namespace Vision
