// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "VisionFsrBackend.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace Vision
{
	namespace
	{
		bool FfxFileExistsW(const std::wstring& path)
		{
			const DWORD attrs = GetFileAttributesW(path.c_str());
			return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
		}

		std::wstring FfxJoinPathW(const std::wstring& base, const wchar_t* child)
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

		struct DirectoryGuard
		{
			std::wstring previous;
			bool had_previous = false;

			explicit DirectoryGuard(const std::wstring& directory)
			{
				const DWORD needed = GetDllDirectoryW(0, nullptr);
				if (needed > 1)
				{
					previous.resize(needed);
					const DWORD len = GetDllDirectoryW(needed, previous.data());
					had_previous = len > 0 && len < needed;
					previous.resize(had_previous ? len : 0);
				}
				SetDllDirectoryW(directory.c_str());
			}

			~DirectoryGuard() { SetDllDirectoryW(had_previous ? previous.c_str() : nullptr); }
		};

		HMODULE LoadResidentFidelityFxModule(const std::wstring& path, const char* tag, LogCallback log_cb)
		{
			static std::mutex s_mutex;
			static std::map<std::wstring, HMODULE> s_modules;
			std::lock_guard<std::mutex> lock(s_mutex);
			if (const auto it = s_modules.find(path); it != s_modules.end())
				return it->second;

			HMODULE mod =
				LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
			if (mod)
			{
				HMODULE pinned = nullptr;
				GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
					reinterpret_cast<LPCWSTR>(mod), &pinned);
				s_modules.emplace(path, mod);
			}
			else
			{
				char msg[128]{};
				std::snprintf(msg, sizeof(msg), "FidelityFX DLL load failed win32=%lu", GetLastError());
				EmitLog(log_cb, false, tag, msg);
			}
			return mod;
		}

		bool ResolveFfxLoaderDir(const std::wstring& app_dir, const std::wstring& data_dir, std::wstring& out_dir)
		{
			const std::wstring candidates[] = {
				FfxJoinPathW(app_dir, L"vision\\amd"),
				app_dir,
				FfxJoinPathW(data_dir, L"vision\\amd"),
			};
			for (const std::wstring& dir : candidates)
			{
				if (dir.empty())
					continue;
				if (FfxFileExistsW(FfxJoinPathW(dir, L"amd_fidelityfx_loader_dx12.dll")))
				{
					out_dir = dir;
					return true;
				}
			}
			return false;
		}

		FfxApiSurfaceFormat SurfaceFormatFromDxgi(DXGI_FORMAT format)
		{
			switch (format)
			{
				case DXGI_FORMAT_R8G8B8A8_UNORM:
					return FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
				case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
					return FFX_API_SURFACE_FORMAT_R8G8B8A8_SRGB;
				case DXGI_FORMAT_R10G10B10A2_UNORM:
					return FFX_API_SURFACE_FORMAT_R10G10B10A2_UNORM;
				case DXGI_FORMAT_B8G8R8A8_UNORM:
					return FFX_API_SURFACE_FORMAT_B8G8R8A8_UNORM;
				case DXGI_FORMAT_R11G11B10_FLOAT:
					return FFX_API_SURFACE_FORMAT_R11G11B10_FLOAT;
				case DXGI_FORMAT_R16G16B16A16_FLOAT:
					return FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT;
				case DXGI_FORMAT_R16G16_FLOAT:
					return FFX_API_SURFACE_FORMAT_R16G16_FLOAT;
				case DXGI_FORMAT_R32_FLOAT:
					return FFX_API_SURFACE_FORMAT_R32_FLOAT;
				default:
					return FFX_API_SURFACE_FORMAT_UNKNOWN;
			}
		}

		FfxApiResource MakeResource(ID3D12Resource* resource, uint32_t state)
		{
			FfxApiResource api{};
			if (!resource)
				return api;
			const D3D12_RESOURCE_DESC desc = resource->GetDesc();
			api.resource = resource;
			api.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
			api.description.format = SurfaceFormatFromDxgi(desc.Format);
			api.description.width = static_cast<uint32_t>(desc.Width);
			api.description.height = desc.Height;
			api.description.depth = desc.DepthOrArraySize;
			api.description.mipCount = desc.MipLevels;
			api.description.flags = 0;
			api.description.usage = FFX_API_RESOURCE_USAGE_READ_ONLY;
			if ((desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) != 0)
				api.description.usage |= FFX_API_RESOURCE_USAGE_UAV;
			api.state = state;
			return api;
		}

		const char* ReturnName(ffxReturnCode_t code)
		{
			switch (code)
			{
				case FFX_API_RETURN_OK:
					return "OK";
				case FFX_API_RETURN_ERROR:
					return "ERROR";
				case FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE:
					return "ERROR_UNKNOWN_DESCTYPE";
				case FFX_API_RETURN_ERROR_RUNTIME_ERROR:
					return "ERROR_RUNTIME_ERROR";
				case FFX_API_RETURN_NO_PROVIDER:
					return "NO_PROVIDER";
				case FFX_API_RETURN_ERROR_MEMORY:
					return "ERROR_MEMORY";
				case FFX_API_RETURN_ERROR_PARAMETER:
					return "ERROR_PARAMETER";
				case FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE:
					return "PROVIDER_NO_SUPPORT_NEW_DESCTYPE";
				default:
					return "OTHER";
			}
		}

		__declspec(noinline) ffxReturnCode_t CallFfxCreateContext(
			PfnFfxCreateContext fn, ffxContext* context, ffxApiHeader* desc, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return FFX_API_RETURN_ERROR;
			ffxReturnCode_t res = FFX_API_RETURN_ERROR;
			__try
			{
				res = fn(context, desc, nullptr);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				res = FFX_API_RETURN_ERROR_RUNTIME_ERROR;
			}
			return res;
		}

		__declspec(noinline) ffxReturnCode_t CallFfxDestroyContext(
			PfnFfxDestroyContext fn, ffxContext* context, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return FFX_API_RETURN_ERROR;
			ffxReturnCode_t res = FFX_API_RETURN_ERROR;
			__try
			{
				res = fn(context, nullptr);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				res = FFX_API_RETURN_ERROR_RUNTIME_ERROR;
			}
			return res;
		}

		__declspec(noinline) ffxReturnCode_t CallFfxConfigure(
			PfnFfxConfigure fn, ffxContext* context, const ffxApiHeader* desc, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return FFX_API_RETURN_ERROR;
			ffxReturnCode_t res = FFX_API_RETURN_ERROR;
			__try
			{
				res = fn(context, desc);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				res = FFX_API_RETURN_ERROR_RUNTIME_ERROR;
			}
			return res;
		}

		__declspec(noinline) ffxReturnCode_t CallFfxQuery(
			PfnFfxQuery fn, ffxContext* context, ffxApiHeader* desc, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return FFX_API_RETURN_ERROR;
			ffxReturnCode_t res = FFX_API_RETURN_ERROR;
			__try
			{
				res = fn(context, desc);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				res = FFX_API_RETURN_ERROR_RUNTIME_ERROR;
			}
			return res;
		}

		__declspec(noinline) ffxReturnCode_t CallFfxDispatch(
			PfnFfxDispatch fn, ffxContext* context, const ffxApiHeader* desc, uint32_t& seh_code)
		{
			seh_code = 0;
			if (!fn)
				return FFX_API_RETURN_ERROR;
			ffxReturnCode_t res = FFX_API_RETURN_ERROR;
			__try
			{
				res = fn(context, desc);
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				seh_code = static_cast<uint32_t>(GetExceptionCode());
				res = FFX_API_RETURN_ERROR_RUNTIME_ERROR;
			}
			return res;
		}
	} // namespace

	VisionFsrSr::~VisionFsrSr()
	{
		Release();
	}

	bool VisionFsrSr::Initialize(ID3D12Device* device,
		const std::wstring& app_dir,
		const std::wstring& data_dir,
		uint32_t max_render_w,
		uint32_t max_render_h,
		uint32_t max_upscale_w,
		uint32_t max_upscale_h,
		bool hdr,
		FSRVersion version_mode,
		LogCallback log_cb)
	{
		Release();
		m_log = log_cb;
		if (!device || max_render_w == 0 || max_render_h == 0 || max_upscale_w == 0 || max_upscale_h == 0)
			return false;

		std::wstring root;
		if (!ResolveFfxLoaderDir(app_dir, data_dir, root))
		{
			EmitLog(m_log, true, "Vision-FSR-SR", "amd_fidelityfx_loader_dx12.dll not found in vision/amd/.");
			return false;
		}

		DirectoryGuard guard(root);
		HMODULE loader = LoadResidentFidelityFxModule(FfxJoinPathW(root, L"amd_fidelityfx_loader_dx12.dll"), "Vision-FSR-SR", m_log);
		if (!loader)
			return false;

		const std::wstring upscaler_path = FfxJoinPathW(root, L"amd_fidelityfx_upscaler_dx12.dll");
		if (FfxFileExistsW(upscaler_path))
			LoadResidentFidelityFxModule(upscaler_path, "Vision-FSR-SR", m_log);

		ffxLoadFunctions(&m_funcs, loader);
		if (!m_funcs.CreateContext || !m_funcs.DestroyContext || !m_funcs.Dispatch || !m_funcs.Query)
		{
			EmitLog(m_log, true, "Vision-FSR-SR", "FidelityFX loader missing required entry points.");
			return false;
		}

		struct Candidate
		{
			uint64_t id = 0;
			std::string name;
		};
		std::vector<Candidate> candidates;

		{
			ffxQueryDescGetVersions versions{};
			versions.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
			versions.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
			versions.device = device;
			uint64_t count = 0;
			uint32_t seh = 0;
			versions.outputCount = &count;
			ffxReturnCode_t qres = CallFfxQuery(m_funcs.Query, nullptr, &versions.header, seh);
			if (qres == FFX_API_RETURN_OK && seh == 0 && count > 0 && count <= 64)
			{
				std::vector<uint64_t> ids(static_cast<size_t>(count), 0);
				std::vector<const char*> raw_names(static_cast<size_t>(count), nullptr);
				versions.outputCount = &count;
				versions.versionIds = ids.data();
				versions.versionNames = raw_names.data();
				qres = CallFfxQuery(m_funcs.Query, nullptr, &versions.header, seh);
				if (qres == FFX_API_RETURN_OK && seh == 0 && count <= ids.size())
				{
					std::vector<std::string> names;
					names.reserve(static_cast<size_t>(count));
					for (size_t i = 0; i < static_cast<size_t>(count); ++i)
						names.emplace_back(raw_names[i] ? raw_names[i] : "");
					const std::vector<size_t> order = RankedFfxProviderIndices(names, version_mode);
					for (size_t idx : order)
						candidates.push_back({ids[idx], names[idx]});
				}
			}
			if (candidates.empty() && version_mode != FSRVersion::Auto)
			{
				EmitLog(m_log, true, "Vision-FSR-SR", "Requested FSR provider version is unavailable on this adapter.");
				return false;
			}
		}

		ffxCreateBackendDX12Desc backend{};
		backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
		backend.device = device;

		ffxCreateContextDescUpscaleVersion ver_desc{};
		ver_desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
		ver_desc.version = FFX_UPSCALER_VERSION;

		ffxCreateContextDescUpscale upscale_desc{};
		upscale_desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
		upscale_desc.flags = hdr ? FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE : 0u;
		upscale_desc.maxRenderSize = {max_render_w, max_render_h};
		upscale_desc.maxUpscaleSize = {max_upscale_w, max_upscale_h};

		std::string reported;
		const auto try_create = [&](std::optional<uint64_t> override_id, const std::string& expected_name) -> bool {
			ffxOverrideVersion override_ver{};
			override_ver.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
			override_ver.versionId = override_id.value_or(0);

			upscale_desc.header.pNext = &backend.header;
			backend.header.pNext = &ver_desc.header;
			ver_desc.header.pNext = override_id.has_value() ? &override_ver.header : nullptr;

			uint32_t seh = 0;
			ffxReturnCode_t res = CallFfxCreateContext(m_funcs.CreateContext, &m_context, &upscale_desc.header, seh);
			if (res != FFX_API_RETURN_OK || seh != 0 || !m_context)
			{
				if (m_context)
				{
					uint32_t dseh = 0;
					CallFfxDestroyContext(m_funcs.DestroyContext, &m_context, dseh);
					m_context = nullptr;
				}
				backend.header.pNext = override_id.has_value() ? &override_ver.header : nullptr;
				res = CallFfxCreateContext(m_funcs.CreateContext, &m_context, &upscale_desc.header, seh);
			}
			if (res != FFX_API_RETURN_OK || seh != 0 || !m_context)
			{
				if (m_context)
				{
					uint32_t dseh = 0;
					CallFfxDestroyContext(m_funcs.DestroyContext, &m_context, dseh);
					m_context = nullptr;
				}
				return false;
			}

			ffxQueryGetProviderVersion actual{};
			actual.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
			if (CallFfxQuery(m_funcs.Query, &m_context, &actual.header, seh) == FFX_API_RETURN_OK && seh == 0 &&
				actual.versionName && *actual.versionName)
				reported = actual.versionName;
			else
				reported = expected_name;

			const FfxSemver parsed = ParseFfxSemver(reported);
			if (parsed.valid && version_mode != FSRVersion::Auto && !MatchesFsrVersion(reported, version_mode))
			{
				uint32_t dseh = 0;
				CallFfxDestroyContext(m_funcs.DestroyContext, &m_context, dseh);
				m_context = nullptr;
				reported.clear();
				return false;
			}
			return true;
		};

		bool ready = false;
		for (const Candidate& cand : candidates)
		{
			if (try_create(cand.id, cand.name))
			{
				ready = true;
				break;
			}
		}
		if (!ready && version_mode == FSRVersion::Auto)
			ready = try_create(std::nullopt, "default");

		if (!ready)
		{
			EmitLog(m_log, true, "Vision-FSR-SR", "Failed to create AMD FSR Upscaler context.");
			return false;
		}

		m_provider_version = reported;
		m_max_render_w = max_render_w;
		m_max_render_h = max_render_h;
		m_max_upscale_w = max_upscale_w;
		m_max_upscale_h = max_upscale_h;

		char msg[192]{};
		std::snprintf(msg, sizeof(msg), "FSR-SR ready provider=%s maxRender=%ux%u maxUpscale=%ux%u",
			m_provider_version.empty() ? "unknown" : m_provider_version.c_str(),
			max_render_w, max_render_h, max_upscale_w, max_upscale_h);
		EmitLog(m_log, false, "Vision-FSR-SR", msg);
		return true;
	}

	void VisionFsrSr::Release()
	{
		if (m_context && m_funcs.DestroyContext)
		{
			uint32_t seh = 0;
			CallFfxDestroyContext(m_funcs.DestroyContext, &m_context, seh);
		}
		m_context = nullptr;
		m_provider_version.clear();
	}

	bool VisionFsrSr::Evaluate(ID3D12GraphicsCommandList* cmd_list,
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
		float sharpness)
	{
		if (!m_context || !m_funcs.Dispatch || !cmd_list || !color || !motion || !depth || !output || color == output)
			return false;
		if (render_w > m_max_render_w || render_h > m_max_render_h || upscale_w > m_max_upscale_w || upscale_h > m_max_upscale_h)
			return false;

		ffxDispatchDescUpscale dispatch{};
		dispatch.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
		dispatch.commandList = cmd_list;
		dispatch.color = MakeResource(color, FFX_API_RESOURCE_STATE_COMPUTE_READ);
		dispatch.depth = MakeResource(depth, FFX_API_RESOURCE_STATE_COMPUTE_READ);
		dispatch.motionVectors = MakeResource(motion, FFX_API_RESOURCE_STATE_COMPUTE_READ);
		dispatch.output = MakeResource(output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
		dispatch.jitterOffset = {0.0f, 0.0f};
		dispatch.motionVectorScale = {1.0f, 1.0f};
		dispatch.renderSize = {render_w, render_h};
		dispatch.upscaleSize = {upscale_w, upscale_h};
		dispatch.sharpness = std::isfinite(sharpness) ? std::clamp(sharpness, 0.0f, 1.0f) : 0.0f;
		dispatch.enableSharpening = dispatch.sharpness > 0.0f;
		dispatch.frameTimeDelta = (std::isfinite(frame_time_ms) && frame_time_ms > 0.0f) ? frame_time_ms : 16.6667f;
		dispatch.preExposure = 1.0f;
		dispatch.reset = reset;
		dispatch.cameraNear = 0.1f;
		dispatch.cameraFar = 1000.0f;
		dispatch.cameraFovAngleVertical = 1.0f;
		dispatch.viewSpaceToMetersFactor = 1.0f;

		uint32_t seh = 0;
		const ffxReturnCode_t res = CallFfxDispatch(m_funcs.Dispatch, &m_context, &dispatch.header, seh);
		if (res != FFX_API_RETURN_OK || seh != 0)
		{
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "FSR-SR Dispatch failed: %s (0x%X seh=0x%X)", ReturnName(res),
				static_cast<unsigned>(res), seh);
			EmitLog(m_log, true, "Vision-FSR-SR", msg);
			return false;
		}
		return true;
	}

	VisionFsrFg::~VisionFsrFg()
	{
		Release();
	}

	bool VisionFsrFg::Initialize(ID3D12Device* device,
		const std::wstring& app_dir,
		const std::wstring& data_dir,
		uint32_t width,
		uint32_t height,
		DXGI_FORMAT format,
		LogCallback log_cb)
	{
		Release();
		m_log = log_cb;
		m_failed = false;
		if (!device || width == 0 || height == 0)
			return false;

		std::wstring root;
		if (!ResolveFfxLoaderDir(app_dir, data_dir, root))
		{
			EmitLog(m_log, true, "Vision-FSR-FG", "amd_fidelityfx_loader_dx12.dll not found in vision/amd/.");
			m_failed = true;
			return false;
		}

		DirectoryGuard guard(root);
		HMODULE loader =
			LoadResidentFidelityFxModule(FfxJoinPathW(root, L"amd_fidelityfx_loader_dx12.dll"), "Vision-FSR-FG", m_log);
		HMODULE fg_mod = LoadResidentFidelityFxModule(
			FfxJoinPathW(root, L"amd_fidelityfx_framegeneration_dx12.dll"), "Vision-FSR-FG", m_log);
		if (!loader || !fg_mod)
		{
			m_failed = true;
			return false;
		}

		ffxLoadFunctions(&m_funcs, loader);
		if (!m_funcs.CreateContext || !m_funcs.DestroyContext || !m_funcs.Query || !m_funcs.Configure || !m_funcs.Dispatch)
		{
			EmitLog(m_log, true, "Vision-FSR-FG", "FidelityFX loader missing Frame Generation API functions.");
			m_failed = true;
			return false;
		}

		std::vector<uint64_t> ranked_ids;
		std::vector<std::string> ranked_names;
		{
			ffxQueryDescGetVersions versions{};
			versions.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
			versions.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
			versions.device = device;
			uint64_t count = 0;
			uint32_t seh = 0;
			versions.outputCount = &count;
			if (CallFfxQuery(m_funcs.Query, nullptr, &versions.header, seh) == FFX_API_RETURN_OK && seh == 0 && count > 0 &&
				count <= 64)
			{
				std::vector<uint64_t> ids(static_cast<size_t>(count), 0);
				std::vector<const char*> raw_names(static_cast<size_t>(count), nullptr);
				versions.versionIds = ids.data();
				versions.versionNames = raw_names.data();
				if (CallFfxQuery(m_funcs.Query, nullptr, &versions.header, seh) == FFX_API_RETURN_OK && seh == 0 &&
					count <= ids.size())
				{
					std::vector<std::string> names;
					names.reserve(static_cast<size_t>(count));
					for (size_t i = 0; i < static_cast<size_t>(count); ++i)
						names.emplace_back(raw_names[i] ? raw_names[i] : "");
					const std::vector<size_t> order = RankedFfxProviderIndices(names, FSRVersion::Auto);
					for (size_t idx : order)
					{
						ranked_ids.push_back(ids[idx]);
						ranked_names.push_back(names[idx]);
					}
				}
			}
		}

		ffxCreateBackendDX12Desc backend{};
		backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
		backend.device = device;

		ffxCreateContextDescFrameGenerationVersion api_ver{};
		api_ver.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;
		api_ver.version = FFX_FRAMEGENERATION_VERSION;

		ffxCreateContextDescFrameGeneration desc{};
		desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
		desc.flags = FFX_FRAMEGENERATION_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS;
		if (format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R10G10B10A2_UNORM)
			desc.flags |= FFX_FRAMEGENERATION_ENABLE_HIGH_DYNAMIC_RANGE;
		desc.displaySize = {width, height};
		desc.maxRenderSize = {width, height};
		desc.backBufferFormat = SurfaceFormatFromDxgi(format);

		const auto try_create = [&](std::optional<uint64_t> override_id, const std::string& expected) -> bool {
			ffxOverrideVersion override_ver{};
			override_ver.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
			override_ver.versionId = override_id.value_or(0);

			desc.header.pNext = &backend.header;
			backend.header.pNext = &api_ver.header;
			api_ver.header.pNext = override_id.has_value() ? &override_ver.header : nullptr;

			uint32_t seh = 0;
			ffxReturnCode_t res = CallFfxCreateContext(m_funcs.CreateContext, &m_context, &desc.header, seh);
			if (res != FFX_API_RETURN_OK || seh != 0 || !m_context)
			{
				if (m_context)
				{
					uint32_t dseh = 0;
					CallFfxDestroyContext(m_funcs.DestroyContext, &m_context, dseh);
					m_context = nullptr;
				}
				backend.header.pNext = override_id.has_value() ? &override_ver.header : nullptr;
				res = CallFfxCreateContext(m_funcs.CreateContext, &m_context, &desc.header, seh);
			}
			if (res != FFX_API_RETURN_OK || seh != 0 || !m_context)
			{
				if (m_context)
				{
					uint32_t dseh = 0;
					CallFfxDestroyContext(m_funcs.DestroyContext, &m_context, dseh);
					m_context = nullptr;
				}
				return false;
			}

			ffxQueryGetProviderVersion actual{};
			actual.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
			if (CallFfxQuery(m_funcs.Query, &m_context, &actual.header, seh) == FFX_API_RETURN_OK && seh == 0 &&
				actual.versionName && *actual.versionName)
				m_provider_version = actual.versionName;
			else
				m_provider_version = expected;
			return true;
		};

		bool ready = false;
		for (size_t i = 0; i < ranked_ids.size(); ++i)
		{
			if (try_create(ranked_ids[i], ranked_names[i]))
			{
				ready = true;
				break;
			}
		}
		if (!ready)
			ready = try_create(std::nullopt, "default");

		if (!ready)
		{
			EmitLog(m_log, true, "Vision-FSR-FG", "Failed to create AMD FSR Frame Generation context.");
			m_failed = true;
			return false;
		}

		m_width = width;
		m_height = height;
		m_backbuffer_format = desc.backBufferFormat;
		m_frame_id = 0;

		char msg[160]{};
		std::snprintf(msg, sizeof(msg), "FSR-FG ready provider=%s extent=%ux%u",
			m_provider_version.empty() ? "unknown" : m_provider_version.c_str(), width, height);
		EmitLog(m_log, false, "Vision-FSR-FG", msg);
		return true;
	}

	void VisionFsrFg::Release()
	{
		if (m_context && m_funcs.DestroyContext)
		{
			uint32_t seh = 0;
			CallFfxDestroyContext(m_funcs.DestroyContext, &m_context, seh);
		}
		m_context = nullptr;
		m_provider_version.clear();
		m_frame_id = 0;
		m_failed = false;
	}

	bool VisionFsrFg::Generate(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* color,
		ID3D12Resource* motion,
		ID3D12Resource* depth,
		ID3D12Resource* output,
		bool reset,
		float elapsed_ms)
	{
		if (!m_context || m_failed || !cmd_list || !color || !motion || !depth || !output || color == output)
			return false;

		const D3D12_RESOURCE_DESC c_desc = color->GetDesc();
		const D3D12_RESOURCE_DESC m_desc = motion->GetDesc();
		const D3D12_RESOURCE_DESC d_desc = depth->GetDesc();
		const D3D12_RESOURCE_DESC o_desc = output->GetDesc();
		if (c_desc.Width != m_width || c_desc.Height != m_height || o_desc.Width != c_desc.Width ||
			o_desc.Height != c_desc.Height || c_desc.Format != o_desc.Format ||
			static_cast<uint32_t>(SurfaceFormatFromDxgi(c_desc.Format)) != m_backbuffer_format ||
			m_desc.Width != c_desc.Width || m_desc.Height != c_desc.Height || m_desc.Format != DXGI_FORMAT_R16G16_FLOAT ||
			d_desc.Width != c_desc.Width || d_desc.Height != c_desc.Height || d_desc.Format != DXGI_FORMAT_R32_FLOAT ||
			(o_desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0)
		{
			EmitLog(m_log, true, "Vision-FSR-FG", "FSR-FG input/output resource dimensions or formats mismatch context.");
			m_failed = true;
			return false;
		}

		const float delta_ms = (std::isfinite(elapsed_ms) && elapsed_ms > 0.0f) ? elapsed_ms : 16.6667f;

		ffxConfigureDescFrameGeneration configure{};
		configure.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
		configure.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
		configure.frameGenerationEnabled = true;
		configure.frameID = m_frame_id;
		configure.generationRect = {0, 0, static_cast<int32_t>(m_width), static_cast<int32_t>(m_height)};
		uint32_t seh = 0;
		ffxReturnCode_t res = CallFfxConfigure(m_funcs.Configure, &m_context, &configure.header, seh);
		if (res != FFX_API_RETURN_OK || seh != 0)
		{
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "FSR-FG Configure failed: %s seh=0x%X", ReturnName(res), seh);
			EmitLog(m_log, true, "Vision-FSR-FG", msg);
			m_failed = true;
			return false;
		}

		ffxDispatchDescFrameGenerationPrepareV2 prepare_v2{};
		prepare_v2.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
		prepare_v2.commandList = cmd_list;
		prepare_v2.frameID = m_frame_id;
		prepare_v2.renderSize = {m_width, m_height};
		prepare_v2.motionVectorScale = {1.0f, 1.0f};
		prepare_v2.frameTimeDelta = delta_ms;
		prepare_v2.reset = reset;
		prepare_v2.cameraNear = 0.1f;
		prepare_v2.cameraFar = 1000.0f;
		prepare_v2.cameraFovAngleVertical = 1.0f;
		prepare_v2.viewSpaceToMetersFactor = 1.0f;
		prepare_v2.cameraUp[1] = 1.0f;
		prepare_v2.cameraRight[0] = 1.0f;
		prepare_v2.cameraForward[2] = 1.0f;
		prepare_v2.depth = MakeResource(depth, FFX_API_RESOURCE_STATE_COMMON);
		prepare_v2.motionVectors = MakeResource(motion, FFX_API_RESOURCE_STATE_COMMON);

		res = CallFfxDispatch(m_funcs.Dispatch, &m_context, &prepare_v2.header, seh);
		if (res == FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE && seh == 0)
		{
			// Fallback for older 3.1.x runtimes without PrepareV2
			ffxDispatchDescFrameGenerationPrepareCameraInfo cam{};
			cam.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO;
			cam.cameraUp[1] = 1.0f;
			cam.cameraRight[0] = 1.0f;
			cam.cameraForward[2] = 1.0f;

			ffxDispatchDescFrameGenerationPrepare prepare_v1{};
			prepare_v1.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE;
			prepare_v1.header.pNext = &cam.header;
			prepare_v1.frameID = m_frame_id;
			prepare_v1.commandList = cmd_list;
			prepare_v1.renderSize = {m_width, m_height};
			prepare_v1.motionVectorScale = {1.0f, 1.0f};
			prepare_v1.frameTimeDelta = delta_ms;
			prepare_v1.unused_reset = reset;
			prepare_v1.cameraNear = 0.1f;
			prepare_v1.cameraFar = 1000.0f;
			prepare_v1.cameraFovAngleVertical = 1.0f;
			prepare_v1.viewSpaceToMetersFactor = 1.0f;
			prepare_v1.depth = MakeResource(depth, FFX_API_RESOURCE_STATE_COMMON);
			prepare_v1.motionVectors = MakeResource(motion, FFX_API_RESOURCE_STATE_COMMON);
			res = CallFfxDispatch(m_funcs.Dispatch, &m_context, &prepare_v1.header, seh);
		}
		if (res != FFX_API_RETURN_OK || seh != 0)
		{
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "FSR-FG Prepare failed: %s seh=0x%X", ReturnName(res), seh);
			EmitLog(m_log, true, "Vision-FSR-FG", msg);
			m_failed = true;
			return false;
		}

		const DXGI_FORMAT fmt = color->GetDesc().Format;
		ffxDispatchDescFrameGeneration dispatch{};
		dispatch.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
		dispatch.commandList = cmd_list;
		dispatch.frameID = m_frame_id;
		dispatch.reset = reset;
		dispatch.presentColor = MakeResource(color, FFX_API_RESOURCE_STATE_COMMON);
		dispatch.outputs[0] = MakeResource(output, FFX_API_RESOURCE_STATE_COMMON);
		dispatch.numGeneratedFrames = 1;
		dispatch.generationRect = configure.generationRect;
		dispatch.backbufferTransferFunction = (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT)
			? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SCRGB
			: ((fmt == DXGI_FORMAT_R10G10B10A2_UNORM) ? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_PQ
													  : FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB);
		dispatch.minMaxLuminance[0] = 0.0f;
		dispatch.minMaxLuminance[1] = 1000.0f;

		res = CallFfxDispatch(m_funcs.Dispatch, &m_context, &dispatch.header, seh);
		if (res != FFX_API_RETURN_OK || seh != 0)
		{
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "FSR-FG Generate failed: %s seh=0x%X", ReturnName(res), seh);
			EmitLog(m_log, true, "Vision-FSR-FG", msg);
			m_failed = true;
			return false;
		}

		++m_frame_id;
		return true;
	}
} // namespace Vision
