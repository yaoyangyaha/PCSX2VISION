// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "VisionNgxCore.h"

#include <cstdio>

namespace Vision
{
	namespace
	{
		bool FileExistsW(const std::wstring& path)
		{
			const DWORD attrs = GetFileAttributesW(path.c_str());
			return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
		}

		bool DirExistsW(const std::wstring& path)
		{
			const DWORD attrs = GetFileAttributesW(path.c_str());
			return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
		}

		std::wstring JoinPathW(const std::wstring& base, const wchar_t* child)
		{
			if (base.empty())
				return child ? std::wstring(child) : std::wstring();
			std::wstring result = base;
			if (result.back() != L'\\' && result.back() != L'/')
				result.push_back(L'\\');
			if (child)
				result.append(child);
			return result;
		}

		void EnsureDirRecursiveW(const std::wstring& dir)
		{
			if (dir.empty() || DirExistsW(dir))
				return;
			const size_t pos = dir.find_last_of(L"\\/");
			if (pos != std::wstring::npos && pos > 2)
				EnsureDirRecursiveW(dir.substr(0, pos));
			CreateDirectoryW(dir.c_str(), nullptr);
		}

		std::wstring ReadRegistryStringW(HKEY root, const wchar_t* subkey, const wchar_t* value_name)
		{
			HKEY key = nullptr;
			if (RegOpenKeyExW(root, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
				return {};

			wchar_t buf[MAX_PATH * 2]{};
			DWORD type = 0;
			DWORD size = sizeof(buf) - sizeof(wchar_t);
			const LONG res = RegQueryValueExW(key, value_name, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
			RegCloseKey(key);
			if (res != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
				return {};

			buf[(sizeof(buf) / sizeof(wchar_t)) - 1] = L'\0';
			return std::wstring(buf);
		}

		__declspec(noinline) NVSDK_NGX_Result CallInitProjectID(
			VisionNgxFunctions::PFN_InitProjectID fn,
			const char* project_id,
			NVSDK_NGX_EngineType engine_type,
			const char* engine_version,
			const wchar_t* app_data_path,
			ID3D12Device* device,
			NVSDK_NGX_Version sdk_version,
			const NVSDK_NGX_FeatureCommonInfo* feature_info,
			uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(project_id, engine_type, engine_version, app_data_path, device, sdk_version, feature_info);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		__declspec(noinline) NVSDK_NGX_Result CallInitExt(
			VisionNgxFunctions::PFN_InitExt fn,
			unsigned long long app_id,
			const wchar_t* app_data_path,
			ID3D12Device* device,
			NVSDK_NGX_Version sdk_version,
			const NVSDK_NGX_FeatureCommonInfo* feature_info,
			uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(app_id, app_data_path, device, sdk_version, feature_info);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		__declspec(noinline) NVSDK_NGX_Result CallShutdown(
			VisionNgxFunctions::PFN_Shutdown fn, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn();
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		__declspec(noinline) NVSDK_NGX_Result CallAllocateParameters(
			VisionNgxFunctions::PFN_AllocateParameters fn, NVSDK_NGX_Parameter** out_params, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(out_params);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		__declspec(noinline) NVSDK_NGX_Result CallGetCapabilityParameters(
			VisionNgxFunctions::PFN_GetCapabilityParameters fn, NVSDK_NGX_Parameter** out_params, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(out_params);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}

		__declspec(noinline) NVSDK_NGX_Result CallDestroyParameters(
			VisionNgxFunctions::PFN_DestroyParameters fn, NVSDK_NGX_Parameter* params, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return NVSDK_NGX_Result_Fail;
			NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
			__try
			{
				result = fn(params);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				result = NVSDK_NGX_Result_FAIL_PlatformError;
			}
			return result;
		}
	} // namespace

	VisionNgxCore::~VisionNgxCore()
	{
		Shutdown();
	}

	std::string VisionNgxCore::ResultToString(uint64_t result)
	{
		switch (static_cast<uint32_t>(result))
		{
			case NVSDK_NGX_Result_Success:
				return "Success (0x1)";
			case NVSDK_NGX_Result_Fail:
				return "Fail (0xBAD00000)";
			case NVSDK_NGX_Result_FAIL_FeatureNotSupported:
				return "FeatureNotSupported (0xBAD00001)";
			case NVSDK_NGX_Result_FAIL_PlatformError:
				return "PlatformError (0xBAD00002)";
			case NVSDK_NGX_Result_FAIL_FeatureAlreadyExists:
				return "FeatureAlreadyExists (0xBAD00003)";
			case NVSDK_NGX_Result_FAIL_FeatureNotFound:
				return "FeatureNotFound (0xBAD00004)";
			case NVSDK_NGX_Result_FAIL_InvalidParameter:
				return "InvalidParameter (0xBAD00005)";
			case NVSDK_NGX_Result_FAIL_OutOfGPUMemory:
				return "OutOfGPUMemory (0xBAD00008)";
			case NVSDK_NGX_Result_FAIL_UnableToInitializeFeature:
				return "UnableToInitializeFeature (0xBAD0000C)";
			case NVSDK_NGX_Result_FAIL_OutOfDate:
				return "OutOfDate (0xBAD0000D)";
			default:
			{
				char buf[32]{};
				std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(result));
				return std::string(buf);
			}
		}
	}

	bool VisionNgxCore::LoadNgxCoreLibrary(const std::wstring& app_dir, const std::wstring& data_dir, LogCallback log_cb)
	{
		if (m_module)
			return true;

		std::vector<std::wstring> candidate_dirs;
		if (!app_dir.empty())
		{
			candidate_dirs.push_back(JoinPathW(app_dir, L"vision\\nvidia"));
			candidate_dirs.push_back(app_dir);
		}
		if (!data_dir.empty())
			candidate_dirs.push_back(JoinPathW(data_dir, L"vision\\nvidia"));

		const std::wstring drv_ngx = ReadRegistryStringW(
			HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\nvlddmkm\\NGXCore", L"NGXPath");
		if (!drv_ngx.empty())
			candidate_dirs.push_back(drv_ngx);

		const std::wstring global_ngx = ReadRegistryStringW(
			HKEY_LOCAL_MACHINE, L"SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", L"FullPath");
		if (!global_ngx.empty())
			candidate_dirs.push_back(global_ngx);

		wchar_t sys_dir[MAX_PATH]{};
		if (GetSystemDirectoryW(sys_dir, MAX_PATH) > 0)
			candidate_dirs.emplace_back(sys_dir);

		for (const std::wstring& dir : candidate_dirs)
		{
			const std::wstring dll_path = JoinPathW(dir, L"_nvngx.dll");
			if (!FileExistsW(dll_path))
				continue;

			HMODULE mod = LoadLibraryExW(
				dll_path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
			if (!mod)
				continue;

			VisionNgxFunctions funcs{};
			funcs.InitProjectID =
				reinterpret_cast<VisionNgxFunctions::PFN_InitProjectID>(GetProcAddress(mod, "NVSDK_NGX_D3D12_Init_ProjectID"));
			funcs.InitExt =
				reinterpret_cast<VisionNgxFunctions::PFN_InitExt>(GetProcAddress(mod, "NVSDK_NGX_D3D12_Init_Ext"));
			funcs.Shutdown =
				reinterpret_cast<VisionNgxFunctions::PFN_Shutdown>(GetProcAddress(mod, "NVSDK_NGX_D3D12_Shutdown"));
			funcs.AllocateParameters = reinterpret_cast<VisionNgxFunctions::PFN_AllocateParameters>(
				GetProcAddress(mod, "NVSDK_NGX_D3D12_AllocateParameters"));
			funcs.GetCapabilityParameters = reinterpret_cast<VisionNgxFunctions::PFN_GetCapabilityParameters>(
				GetProcAddress(mod, "NVSDK_NGX_D3D12_GetCapabilityParameters"));
			funcs.DestroyParameters = reinterpret_cast<VisionNgxFunctions::PFN_DestroyParameters>(
				GetProcAddress(mod, "NVSDK_NGX_D3D12_DestroyParameters"));
			funcs.CreateFeature =
				reinterpret_cast<VisionNgxFunctions::PFN_CreateFeature>(GetProcAddress(mod, "NVSDK_NGX_D3D12_CreateFeature"));
			funcs.EvaluateFeature = reinterpret_cast<VisionNgxFunctions::PFN_EvaluateFeature>(
				GetProcAddress(mod, "NVSDK_NGX_D3D12_EvaluateFeature"));
			funcs.ReleaseFeature = reinterpret_cast<VisionNgxFunctions::PFN_ReleaseFeature>(
				GetProcAddress(mod, "NVSDK_NGX_D3D12_ReleaseFeature"));

			if (!funcs.IsLoaded())
			{
				FreeLibrary(mod);
				continue;
			}

			m_module = mod;
			m_funcs = funcs;
			m_runtime_dir = dir;
			EmitLog(log_cb, false, "Vision-NGX", "Loaded _nvngx.dll successfully.");
			return true;
		}

		EmitLog(log_cb, true, "Vision-NGX", "Could not locate or load _nvngx.dll (install NVIDIA driver or place _nvngx.dll in vision/nvidia/).");
		return false;
	}

	bool VisionNgxCore::Initialize(ID3D12Device* device,
		const std::wstring& app_dir,
		const std::wstring& data_dir,
		const std::wstring& cache_dir,
		LogCallback log_cb)
	{
		if (m_initialized)
			return (m_device == device);

		m_log = log_cb;
		if (!device)
			return false;

		if (!LoadNgxCoreLibrary(app_dir, data_dir, log_cb))
			return false;

		std::vector<std::wstring> search_dirs;
		if (!app_dir.empty())
		{
			search_dirs.push_back(JoinPathW(app_dir, L"vision\\nvidia"));
			search_dirs.push_back(app_dir);
		}
		if (!data_dir.empty())
			search_dirs.push_back(JoinPathW(data_dir, L"vision\\nvidia"));
		if (!m_runtime_dir.empty())
			search_dirs.push_back(m_runtime_dir);

		std::vector<const wchar_t*> path_ptrs;
		path_ptrs.reserve(search_dirs.size());
		for (const std::wstring& s : search_dirs)
		{
			if (!s.empty())
				path_ptrs.push_back(s.c_str());
		}

		std::wstring app_data_path = JoinPathW(cache_dir.empty() ? app_dir : cache_dir, L"ngx");
		EnsureDirRecursiveW(app_data_path);

		NVSDK_NGX_FeatureCommonInfo common{};
		common.PathListInfo.Path = path_ptrs.empty() ? nullptr : path_ptrs.data();
		common.PathListInfo.Length = static_cast<unsigned int>(path_ptrs.size());

		static constexpr const char* kProjectId = "a0f57b54-1daf-4934-90ae-c4035c19df04";
		static constexpr const char* kEngineVersion = "1.0.0";

		uint32_t seh_code = 0;
		NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
		if (m_funcs.InitProjectID)
		{
			result = CallInitProjectID(m_funcs.InitProjectID, kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kEngineVersion,
				app_data_path.c_str(), device, NVSDK_NGX_Version_API, &common, seh_code);
		}

		if (result != NVSDK_NGX_Result_Success && m_funcs.InitExt)
		{
			uint32_t ext_seh = 0;
			const NVSDK_NGX_Result ext_res = CallInitExt(
				m_funcs.InitExt, 1ULL, app_data_path.c_str(), device, NVSDK_NGX_Version_API, &common, ext_seh);
			if (ext_res == NVSDK_NGX_Result_Success)
			{
				result = ext_res;
				seh_code = ext_seh;
			}
		}

		m_init_result = static_cast<uint64_t>(result);

		char msg[160]{};
		std::snprintf(msg, sizeof(msg), "NGX Core Init result=%s seh=0x%X", ResultToString(m_init_result).c_str(), seh_code);
		EmitLog(m_log, result != NVSDK_NGX_Result_Success, "Vision-NGX", msg);

		if (result != NVSDK_NGX_Result_Success)
			return false;

		m_device = device;
		m_initialized = true;
		return true;
	}

	void VisionNgxCore::Shutdown()
	{
		if (m_initialized)
		{
			while (!m_live_params.empty())
			{
				NVSDK_NGX_Parameter* params = m_live_params.back();
				m_live_params.pop_back();
				uint32_t seh = 0;
				CallDestroyParameters(m_funcs.DestroyParameters, params, seh);
			}

			uint32_t seh = 0;
			const NVSDK_NGX_Result res = CallShutdown(m_funcs.Shutdown, seh);
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "NGX Core Shutdown result=%s seh=0x%X",
				ResultToString(static_cast<uint64_t>(res)).c_str(), seh);
			EmitLog(m_log, false, "Vision-NGX", msg);

			m_device = nullptr;
			m_initialized = false;
		}

		m_funcs = {};
		m_module = nullptr;
	}

	NVSDK_NGX_Parameter* VisionNgxCore::AllocateParameters()
	{
		if (!m_initialized)
			return nullptr;

		NVSDK_NGX_Parameter* params = nullptr;
		uint32_t seh = 0;
		const NVSDK_NGX_Result res = CallAllocateParameters(m_funcs.AllocateParameters, &params, seh);
		if (res != NVSDK_NGX_Result_Success || !params || seh != 0)
		{
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "AllocateParameters failed result=%s seh=0x%X",
				ResultToString(static_cast<uint64_t>(res)).c_str(), seh);
			EmitLog(m_log, true, "Vision-NGX", msg);
			return nullptr;
		}

		m_live_params.push_back(params);
		return params;
	}

	NVSDK_NGX_Parameter* VisionNgxCore::GetCapabilityParameters()
	{
		if (!m_initialized)
			return nullptr;

		NVSDK_NGX_Parameter* params = nullptr;
		uint32_t seh = 0;
		const NVSDK_NGX_Result res = CallGetCapabilityParameters(m_funcs.GetCapabilityParameters, &params, seh);
		if (res != NVSDK_NGX_Result_Success || !params || seh != 0)
			return nullptr;

		m_live_params.push_back(params);
		return params;
	}

	void VisionNgxCore::DestroyParameters(NVSDK_NGX_Parameter* params)
	{
		if (!params)
			return;

		for (size_t i = 0; i < m_live_params.size(); ++i)
		{
			if (m_live_params[i] == params)
			{
				m_live_params[i] = m_live_params.back();
				m_live_params.pop_back();
				break;
			}
		}

		uint32_t seh = 0;
		CallDestroyParameters(m_funcs.DestroyParameters, params, seh);
	}
} // namespace Vision
