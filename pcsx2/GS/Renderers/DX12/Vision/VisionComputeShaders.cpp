// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "VisionComputeShaders.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Vision
{
	namespace
	{
		const char* kVisionShadersHlsl = R"HLSL(
cbuffer VisionConstants : register(b0)
{
    uint4 uParams0;
    float4 fParams0;
    float4 fParams1;
    uint4 uParams1;
};

SamplerState sLinear : register(s0);
SamplerState sPoint  : register(s1);

float3 SrgbToLinear(float3 c)
{
    float3 lo = c / 12.92;
    float3 hi = pow(max((c + 0.055) / 1.055, 0.0), 2.4);
    return lerp(lo, hi, step(0.04045, c));
}

float3 LinearToSrgb(float3 c)
{
    c = saturate(c);
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055;
    return lerp(lo, hi, step(0.0031308, c));
}

float ComputeLuma(float3 rgb)
{
    return dot(rgb, float3(0.2126, 0.7152, 0.0722));
}

float Lanczos2(float x)
{
    x = abs(x);
    if (x >= 2.0)
        return 0.0;
    if (x < 1e-4)
        return 1.0;
    float px = 3.14159265 * x;
    return (sin(px) / px) * (sin(0.5 * px) / (0.5 * px));
}

Texture2D<float4> tTex0 : register(t0);
Texture2D<float4> tTex1 : register(t1);
Texture2D<float4> tTex2 : register(t2);
Texture2D<float4> tTex3 : register(t3);

Texture2D<int2> tIntFlow : register(t0);
Texture2D<uint> tUintCost : register(t1);

RWTexture2D<float4> uOut0 : register(u0);
RWTexture2D<unorm float> uOutLuma : register(u1);
RWTexture2D<unorm float4> uOutBgra : register(u2);

RWTexture2D<float2> uFlowOut : register(u0);
RWTexture2D<float> uOutR32 : register(u0);
RWTexture2D<float2> uOutRG16 : register(u0);

[numthreads(16, 16, 1)]
void CSMainSrgbToLinear(uint3 tid : SV_DispatchThreadID)
{
    uint srcCropW = uParams0.x;
    uint srcCropH = uParams0.y;
    uint dstW = uParams0.z;
    uint dstH = uParams0.w;
    if (tid.x >= dstW || tid.y >= dstH)
        return;

    uint srcX = uParams1.z;
    uint srcY = uParams1.w;

    float4 lin;
    if (srcCropW == dstW && srcCropH == dstH)
    {
        float4 srgb = saturate(tTex0.Load(int3(srcX + tid.x, srcY + tid.y, 0)));
        lin = float4(SrgbToLinear(srgb.rgb), srgb.a);
    }
    else
    {
        float2 filterScale = max(float2(srcCropW, srcCropH) / float2(dstW, dstH), float2(1.0, 1.0));
        float2 invScale = 1.0 / filterScale;
        float2 center = float2(srcX, srcY) + ((float2(tid.xy) + 0.5) / float2(dstW, dstH)) * float2(srcCropW, srcCropH) - 0.5;
        int2 ic = int2(floor(center));
        int2 rad = clamp(int2(ceil(2.0 * filterScale)), int2(2, 2), int2(6, 6));
        int2 minP = int2(srcX, srcY);
        int2 maxP = int2(srcX + srcCropW - 1u, srcY + srcCropH - 1u);

        float4 sum = float4(0.0, 0.0, 0.0, 0.0);
        float wsum = 0.0;
        for (int dy = -rad.y; dy <= rad.y; ++dy)
        {
            float wy = Lanczos2((float(ic.y + dy) - center.y) * invScale.y);
            for (int dx = -rad.x; dx <= rad.x; ++dx)
            {
                float wx = Lanczos2((float(ic.x + dx) - center.x) * invScale.x);
                float w = wx * wy;
                int2 sp = clamp(ic + int2(dx, dy), minP, maxP);
                float4 s = saturate(tTex0.Load(int3(sp, 0)));
                sum += float4(SrgbToLinear(s.rgb), s.a) * w;
                wsum += w;
            }
        }
        lin = sum / max(wsum, 1e-5);
        lin.rgb = max(lin.rgb, 0.0);
        lin.a = saturate(lin.a);
    }

    uOut0[tid.xy] = lin;
    if (uParams1.x != 0 || uParams1.y != 0)
    {
        float3 srgbOut = LinearToSrgb(lin.rgb);
        if (uParams1.x != 0)
            uOutLuma[tid.xy] = ComputeLuma(srgbOut);
        if (uParams1.y != 0)
            uOutBgra[tid.xy] = float4(srgbOut, 1.0);
    }
}

[numthreads(16, 16, 1)]
void CSMainLinearToSrgb(uint3 tid : SV_DispatchThreadID)
{
    uint dstW = uParams0.x;
    uint dstH = uParams0.y;
    if (tid.x >= dstW || tid.y >= dstH)
        return;

    float4 lin = tTex0[tid.xy];
    float3 c = LinearToSrgb(lin.rgb);
    float sharpness = fParams0.x;
    if (sharpness > 0.001)
    {
        int2 p = int2(tid.xy);
        int2 maxP = int2(dstW - 1u, dstH - 1u);
        float3 n = LinearToSrgb(tTex0[int2(p.x, max(p.y - 1, 0))].rgb);
        float3 s = LinearToSrgb(tTex0[int2(p.x, min(p.y + 1, maxP.y))].rgb);
        float3 w = LinearToSrgb(tTex0[int2(max(p.x - 1, 0), p.y)].rgb);
        float3 e = LinearToSrgb(tTex0[int2(min(p.x + 1, maxP.x), p.y)].rgb);

        float3 min4 = min(min(n, s), min(w, e));
        float3 max4 = max(max(n, s), max(w, e));
        float3 hitMin = min(min4, c) / (4.0 * max4 + 1e-5);
        float3 hitMax = (1.0 - max(max4, c)) / (4.0 * min4 - 4.0 - 1e-5);
        float3 lobe = max(-0.1875, min(max(hitMin, hitMax), 0.0)) * sharpness;
        c = saturate((c + lobe * (n + s + w + e)) / (1.0 + 4.0 * lobe));
    }

    uOut0[tid.xy] = float4(c, saturate(lin.a));
}

[numthreads(16, 16, 1)]
void CSMainScaleMotion(uint3 tid : SV_DispatchThreadID)
{
    uint dstW = uParams0.x;
    uint dstH = uParams0.y;
    if (tid.x >= dstW || tid.y >= dstH)
        return;

    float2 uv = (float2(tid.xy) + 0.5) / float2(dstW, dstH);
    float2 mv = tTex0.SampleLevel(sLinear, uv, 0).xy;
    uFlowOut[tid.xy] = mv * fParams0.xy;
}

[numthreads(16, 16, 1)]
void CSMainFillConstant(uint3 tid : SV_DispatchThreadID)
{
    uint dstW = uParams0.x;
    uint dstH = uParams0.y;
    if (tid.x >= dstW || tid.y >= dstH)
        return;

    uOut0[tid.xy] = fParams0;
}

[numthreads(16, 16, 1)]
void CSMainFillConstantR32(uint3 tid : SV_DispatchThreadID)
{
    uint dstW = uParams0.x;
    uint dstH = uParams0.y;
    if (tid.x >= dstW || tid.y >= dstH)
        return;

    uOutR32[tid.xy] = fParams0.x;
}

[numthreads(16, 16, 1)]
void CSMainFillConstantRG16(uint3 tid : SV_DispatchThreadID)
{
    uint dstW = uParams0.x;
    uint dstH = uParams0.y;
    if (tid.x >= dstW || tid.y >= dstH)
        return;

    uOutRG16[tid.xy] = fParams0.xy;
}

[numthreads(16, 16, 1)]
void CSMainScaleCopy(uint3 tid : SV_DispatchThreadID)
{
    uint dstW = uParams0.x;
    uint dstH = uParams0.y;
    if (tid.x >= dstW || tid.y >= dstH)
        return;

    float2 uv = (float2(tid.xy) + 0.5) / float2(dstW, dstH);
    float2 srcUv = lerp(fParams0.xy, fParams0.zw, uv);
    float4 col = saturate(tTex0.SampleLevel(sLinear, srcUv, 0));

    uOut0[tid.xy] = float4(col.rgb, 1.0);
    if (uParams1.x != 0)
        uOutLuma[tid.xy] = ComputeLuma(col.rgb);
    if (uParams1.y != 0)
        uOutBgra[tid.xy] = float4(col.rgb, 1.0);
}

[numthreads(16, 16, 1)]
void CSMainNvofDensify(uint3 tid : SV_DispatchThreadID)
{
    uint gridW = uParams0.x;
    uint gridH = uParams0.y;
    uint workW = uParams0.z;
    uint workH = uParams0.w;
    uint gridSize = max(uParams1.x, 1u);
    uint costThreshold = uParams1.y;

    if (tid.x >= workW || tid.y >= workH)
        return;

    uint gx = min(tid.x / gridSize, gridW - 1);
    uint gy = min(tid.y / gridSize, gridH - 1);
    int2 raw = tIntFlow[uint2(gx, gy)];
    float2 v = float2(raw) / 32.0;
    uint cost = tUintCost[uint2(gx, gy)];

    if (cost >= costThreshold)
    {
        uFlowOut[tid.xy] = float2(0.0, 0.0);
        return;
    }

    float2 q = float2(tid.xy) + v;
    if (any(q < 0.0) || any(q > float2(workW - 1, workH - 1)))
    {
        uFlowOut[tid.xy] = float2(0.0, 0.0);
        return;
    }

    float2 prevUv = (q + 0.5) / float2(workW, workH);
    float prevLuma = tTex2.SampleLevel(sLinear, prevUv, 0).r;
    float curLuma = tTex3[tid.xy].r;
    float err = abs(curLuma - prevLuma);
    float trust = 1.0 - smoothstep(0.03, 0.15, err);

    uFlowOut[tid.xy] = v * trust;
}

[numthreads(16, 16, 1)]
void CSMainLumaDownsample4x(uint3 tid : SV_DispatchThreadID)
{
    uint coarseW = uParams0.x;
    uint coarseH = uParams0.y;
    uint fullW = uParams0.z;
    uint fullH = uParams0.w;
    if (tid.x >= coarseW || tid.y >= coarseH)
        return;

    float sum = 0.0;
    uint2 base = tid.xy * 4u;
    [unroll]
    for (uint dy = 0; dy < 4; ++dy)
    {
        [unroll]
        for (uint dx = 0; dx < 4; ++dx)
        {
            uint2 p = min(base + uint2(dx, dy), uint2(fullW - 1, fullH - 1));
            sum += tTex0[p].r;
        }
    }
    uOutLuma[tid.xy] = sum * (1.0 / 16.0);
}

[numthreads(16, 16, 1)]
void CSMainGpuOfCoarse(uint3 tid : SV_DispatchThreadID)
{
    uint coarseW = uParams0.x;
    uint coarseH = uParams0.y;
    if (tid.x >= coarseW || tid.y >= coarseH)
        return;

    int2 center = int2(tid.xy);
    int2 maxC = int2(coarseW - 1, coarseH - 1);

    float curPatch[9];
    int idx = 0;
    [unroll]
    for (int py = -1; py <= 1; ++py)
    {
        [unroll]
        for (int px = -1; px <= 1; ++px)
        {
            curPatch[idx++] = tTex1[clamp(center + int2(px, py), int2(0, 0), maxC)].r;
        }
    }

    float bestSad = 1e9;
    int2 bestShift = int2(0, 0);

    // Zero-bias slight preference prevents noise drift on static HUD/PS2 pixels
    for (int sy = -4; sy <= 4; ++sy)
    {
        for (int sx = -4; sx <= 4; ++sx)
        {
            float sad = 0.002 * (abs(sx) + abs(sy));
            int pIdx = 0;
            [unroll]
            for (int py = -1; py <= 1; ++py)
            {
                [unroll]
                for (int px = -1; px <= 1; ++px)
                {
                    int2 q = clamp(center + int2(sx + px, sy + py), int2(0, 0), maxC);
                    sad += abs(curPatch[pIdx++] - tTex0[q].r);
                }
            }
            if (sad < bestSad)
            {
                bestSad = sad;
                bestShift = int2(sx, sy);
            }
        }
    }

    uFlowOut[tid.xy] = float2(bestShift) * 4.0;
}

[numthreads(16, 16, 1)]
void CSMainGpuOfRefine(uint3 tid : SV_DispatchThreadID)
{
    uint fullW = uParams0.x;
    uint fullH = uParams0.y;
    uint coarseW = uParams0.z;
    uint coarseH = uParams0.w;
    if (tid.x >= fullW || tid.y >= fullH)
        return;

    float2 coarseUv = (float2(tid.xy) + 0.5) / float2(fullW, fullH);
    float2 initFlow = tTex2.SampleLevel(sLinear, coarseUv, 0).xy;

    int2 center = int2(tid.xy);
    int2 maxP = int2(fullW - 1, fullH - 1);
    float2 invSize = 1.0 / float2(fullW, fullH);

    // Local 3x3 integer refinement around coarse flow
    float2 bestFlow = initFlow;
    float bestErr = 1e9;
    [unroll]
    for (int ry = -1; ry <= 1; ++ry)
    {
        [unroll]
        for (int rx = -1; rx <= 1; ++rx)
        {
            float2 cand = initFlow + float2(rx, ry);
            float err = 0.0;
            [unroll]
            for (int py = -1; py <= 1; ++py)
            {
                [unroll]
                for (int px = -1; px <= 1; ++px)
                {
                    float curV = tTex1[clamp(center + int2(px, py), int2(0, 0), maxP)].r;
                    float2 qUv = (float2(center + int2(px, py)) + cand + 0.5) * invSize;
                    float prevV = tTex0.SampleLevel(sLinear, saturate(qUv), 0).r;
                    err += abs(curV - prevV);
                }
            }
            if (err < bestErr)
            {
                bestErr = err;
                bestFlow = cand;
            }
        }
    }

    // 1 iteration of 3x3 Lucas-Kanade subpixel refinement
    float sumIx2 = 0.0, sumIy2 = 0.0, sumIxIy = 0.0, sumIxIt = 0.0, sumIyIt = 0.0;
    [unroll]
    for (int py = -1; py <= 1; ++py)
    {
        [unroll]
        for (int px = -1; px <= 1; ++px)
        {
            int2 p = clamp(center + int2(px, py), int2(1, 1), maxP - int2(1, 1));
            float curC = tTex1[p].r;
            float ix = 0.5 * (tTex1[p + int2(1, 0)].r - tTex1[p - int2(1, 0)].r);
            float iy = 0.5 * (tTex1[p + int2(0, 1)].r - tTex1[p - int2(0, 1)].r);
            float2 qUv = (float2(p) + bestFlow + 0.5) * invSize;
            float prevV = tTex0.SampleLevel(sLinear, saturate(qUv), 0).r;
            float it = curC - prevV;
            sumIx2 += ix * ix;
            sumIy2 += iy * iy;
            sumIxIy += ix * iy;
            sumIxIt += ix * it;
            sumIyIt += iy * it;
        }
    }

    float det = sumIx2 * sumIy2 - sumIxIy * sumIxIy;
    if (det > 1e-4)
    {
        float2 delta = float2(
            (sumIy2 * sumIxIt - sumIxIy * sumIyIt) / det,
            (sumIx2 * sumIyIt - sumIxIy * sumIxIt) / det);
        bestFlow += clamp(delta, -1.0, 1.0);
    }

    float2 finalQ = float2(tid.xy) + bestFlow;
    if (any(finalQ < 0.0) || any(finalQ > float2(fullW - 1, fullH - 1)))
    {
        uFlowOut[tid.xy] = float2(0.0, 0.0);
        return;
    }

    float finalPrev = tTex0.SampleLevel(sLinear, (finalQ + 0.5) * invSize, 0).r;
    float curLuma = tTex1[tid.xy].r;
    float trust = 1.0 - smoothstep(0.03, 0.16, abs(curLuma - finalPrev));
    uFlowOut[tid.xy] = bestFlow * trust;
}
)HLSL";
	} // namespace

	VisionComputeShaders::~VisionComputeShaders()
	{
		Shutdown();
	}

	bool VisionComputeShaders::Initialize(ID3D12Device* device, LogCallback log_cb)
	{
		Shutdown();
		m_device = device;
		m_log = log_cb;
		if (!m_device)
			return false;

		D3D12_DESCRIPTOR_RANGE srv_range{};
		srv_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		srv_range.NumDescriptors = 4;
		srv_range.BaseShaderRegister = 0;
		srv_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE uav_range{};
		uav_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
		uav_range.NumDescriptors = 4;
		uav_range.BaseShaderRegister = 0;
		uav_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER params[3]{};
		params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		params[0].Constants.ShaderRegister = 0;
		params[0].Constants.Num32BitValues = 16;
		params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[1].DescriptorTable.NumDescriptorRanges = 1;
		params[1].DescriptorTable.pDescriptorRanges = &srv_range;
		params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[2].DescriptorTable.NumDescriptorRanges = 1;
		params[2].DescriptorTable.pDescriptorRanges = &uav_range;
		params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		D3D12_STATIC_SAMPLER_DESC samplers[2]{};
		for (int i = 0; i < 2; ++i)
		{
			samplers[i].Filter = (i == 0) ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
			samplers[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			samplers[i].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			samplers[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			samplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
			samplers[i].MaxLOD = D3D12_FLOAT32_MAX;
			samplers[i].ShaderRegister = static_cast<UINT>(i);
			samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		}

		D3D12_ROOT_SIGNATURE_DESC rs_desc{};
		rs_desc.NumParameters = 3;
		rs_desc.pParameters = params;
		rs_desc.NumStaticSamplers = 2;
		rs_desc.pStaticSamplers = samplers;
		rs_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

		Microsoft::WRL::ComPtr<ID3DBlob> sig_blob;
		Microsoft::WRL::ComPtr<ID3DBlob> err_blob;
		HRESULT hr = D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig_blob, &err_blob);
		if (FAILED(hr))
		{
			EmitLog(m_log, true, "Vision-CS", "D3D12SerializeRootSignature failed.");
			return false;
		}
		hr = m_device->CreateRootSignature(0, sig_blob->GetBufferPointer(), sig_blob->GetBufferSize(), IID_PPV_ARGS(&m_root_sig));
		if (FAILED(hr))
		{
			EmitLog(m_log, true, "Vision-CS", "CreateRootSignature failed.");
			return false;
		}

		D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
		heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		heap_desc.NumDescriptors = kTotalDescriptors;
		heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		hr = m_device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&m_heap));
		if (FAILED(hr))
		{
			EmitLog(m_log, true, "Vision-CS", "CreateDescriptorHeap failed.");
			return false;
		}
		m_desc_size = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

		if (!CompileComputePSO(kVisionShadersHlsl, "CSMainSrgbToLinear", m_pso_srgb_to_linear) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainLinearToSrgb", m_pso_linear_to_srgb) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainScaleMotion", m_pso_scale_motion) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainFillConstant", m_pso_fill_const) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainFillConstantR32", m_pso_fill_const_r32) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainFillConstantRG16", m_pso_fill_const_rg16) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainScaleCopy", m_pso_scale_copy) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainNvofDensify", m_pso_nvof_densify) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainLumaDownsample4x", m_pso_luma_downsample) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainGpuOfCoarse", m_pso_gpu_of_coarse) ||
			!CompileComputePSO(kVisionShadersHlsl, "CSMainGpuOfRefine", m_pso_gpu_of_refine))
		{
			Shutdown();
			return false;
		}

		m_initialized = true;
		return true;
	}

	void VisionComputeShaders::Shutdown()
	{
		m_pso_gpu_of_refine.Reset();
		m_pso_gpu_of_coarse.Reset();
		m_pso_luma_downsample.Reset();
		m_pso_nvof_densify.Reset();
		m_pso_scale_copy.Reset();
		m_pso_fill_const_rg16.Reset();
		m_pso_fill_const_r32.Reset();
		m_pso_fill_const.Reset();
		m_pso_scale_motion.Reset();
		m_pso_linear_to_srgb.Reset();
		m_pso_srgb_to_linear.Reset();
		m_heap.Reset();
		m_root_sig.Reset();
		m_device = nullptr;
		m_initialized = false;
		m_slot_cursor = 0;
	}

	bool VisionComputeShaders::CompileComputePSO(
		const char* hlsl, const char* entry_point, Microsoft::WRL::ComPtr<ID3D12PipelineState>& out_pso)
	{
		Microsoft::WRL::ComPtr<ID3DBlob> cs_blob;
		Microsoft::WRL::ComPtr<ID3DBlob> err_blob;
		const HRESULT hr = D3DCompile(hlsl, std::strlen(hlsl), "VisionComputeShaders.hlsl", nullptr, nullptr, entry_point,
			"cs_5_1", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &cs_blob, &err_blob);
		if (FAILED(hr))
		{
			char msg[256]{};
			const char* err_txt = err_blob ? static_cast<const char*>(err_blob->GetBufferPointer()) : "unknown";
			std::snprintf(msg, sizeof(msg), "D3DCompile(%s) failed: %.180s", entry_point, err_txt);
			EmitLog(m_log, true, "Vision-CS", msg);
			return false;
		}

		D3D12_COMPUTE_PIPELINE_STATE_DESC pso_desc{};
		pso_desc.pRootSignature = m_root_sig.Get();
		pso_desc.CS = {cs_blob->GetBufferPointer(), cs_blob->GetBufferSize()};
		const HRESULT pso_hr = m_device->CreateComputePipelineState(&pso_desc, IID_PPV_ARGS(&out_pso));
		if (FAILED(pso_hr))
		{
			char msg[128]{};
			std::snprintf(msg, sizeof(msg), "CreateComputePipelineState(%s) hr=0x%08X", entry_point, static_cast<unsigned>(pso_hr));
			EmitLog(m_log, true, "Vision-CS", msg);
			return false;
		}
		return true;
	}

	VisionComputeShaders::DescriptorAlloc VisionComputeShaders::AllocateSlot()
	{
		const uint32_t slot = m_slot_cursor;
		m_slot_cursor = (m_slot_cursor + 1) % kMaxSlots;
		const uint32_t srv_base_idx = slot * kDescriptorsPerSlot;
		const uint32_t uav_base_idx = srv_base_idx + 4;

		const D3D12_CPU_DESCRIPTOR_HANDLE cpu_start = m_heap->GetCPUDescriptorHandleForHeapStart();
		const D3D12_GPU_DESCRIPTOR_HANDLE gpu_start = m_heap->GetGPUDescriptorHandleForHeapStart();

		DescriptorAlloc alloc{};
		alloc.srv_cpu.ptr = cpu_start.ptr + static_cast<SIZE_T>(srv_base_idx) * m_desc_size;
		alloc.srv_gpu.ptr = gpu_start.ptr + static_cast<UINT64>(srv_base_idx) * m_desc_size;
		alloc.uav_cpu.ptr = cpu_start.ptr + static_cast<SIZE_T>(uav_base_idx) * m_desc_size;
		alloc.uav_gpu.ptr = gpu_start.ptr + static_cast<UINT64>(uav_base_idx) * m_desc_size;
		return alloc;
	}

	void VisionComputeShaders::StageSrv(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, ID3D12Resource* res)
	{
		if (!res)
		{
			StageNullSrv(base, index, DXGI_FORMAT_R8G8B8A8_UNORM);
			return;
		}
		D3D12_CPU_DESCRIPTOR_HANDLE dst{base.ptr + static_cast<SIZE_T>(index) * m_desc_size};
		D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.Texture2D.MipLevels = 1;
		srv.Format = res->GetDesc().Format;
		m_device->CreateShaderResourceView(res, &srv, dst);
	}

	void VisionComputeShaders::StageNullSrv(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, DXGI_FORMAT fmt)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE dst{base.ptr + static_cast<SIZE_T>(index) * m_desc_size};
		D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.Texture2D.MipLevels = 1;
		srv.Format = fmt;
		m_device->CreateShaderResourceView(nullptr, &srv, dst);
	}

	void VisionComputeShaders::StageUav(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, ID3D12Resource* res)
	{
		if (!res)
		{
			StageNullUav(base, index, DXGI_FORMAT_R8G8B8A8_UNORM);
			return;
		}
		D3D12_CPU_DESCRIPTOR_HANDLE dst{base.ptr + static_cast<SIZE_T>(index) * m_desc_size};
		D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
		uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		uav.Format = res->GetDesc().Format;
		m_device->CreateUnorderedAccessView(res, nullptr, &uav, dst);
	}

	void VisionComputeShaders::StageNullUav(D3D12_CPU_DESCRIPTOR_HANDLE base, uint32_t index, DXGI_FORMAT fmt)
	{
		D3D12_CPU_DESCRIPTOR_HANDLE dst{base.ptr + static_cast<SIZE_T>(index) * m_desc_size};
		D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
		uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		uav.Format = fmt;
		m_device->CreateUnorderedAccessView(nullptr, nullptr, &uav, dst);
	}

	void VisionComputeShaders::BindPipelineState(ID3D12GraphicsCommandList* cmd_list)
	{
		ID3D12DescriptorHeap* heaps[] = {m_heap.Get()};
		cmd_list->SetDescriptorHeaps(1, heaps);
		cmd_list->SetComputeRootSignature(m_root_sig.Get());
	}

	void VisionComputeShaders::Transition(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* resource,
		D3D12_RESOURCE_STATES& tracked_state,
		D3D12_RESOURCE_STATES target_state)
	{
		if (!resource || tracked_state == target_state)
			return;
		D3D12_RESOURCE_BARRIER rb{};
		rb.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		rb.Transition.pResource = resource;
		rb.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		rb.Transition.StateBefore = tracked_state;
		rb.Transition.StateAfter = target_state;
		cmd_list->ResourceBarrier(1, &rb);
		tracked_state = target_state;
	}

	void VisionComputeShaders::DispatchSrgbToLinear(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* src_srgb,
		ID3D12Resource* dst_linear,
		ID3D12Resource* dst_luma,
		ID3D12Resource* dst_bgra,
		uint32_t src_x,
		uint32_t src_y,
		uint32_t src_crop_w,
		uint32_t src_crop_h,
		uint32_t dst_w,
		uint32_t dst_h)
	{
		const D3D12_RESOURCE_DESC src_desc = src_srgb->GetDesc();
		const float inv_w = 1.0f / static_cast<float>(src_desc.Width);
		const float inv_h = 1.0f / static_cast<float>(src_desc.Height);

		struct
		{
			uint32_t u0[4];
			float f0[4];
			float f1[4];
			uint32_t u1[4];
		} cb{};
		cb.u0[0] = src_crop_w;
		cb.u0[1] = src_crop_h;
		cb.u0[2] = dst_w;
		cb.u0[3] = dst_h;
		cb.f0[0] = static_cast<float>(src_x) * inv_w;
		cb.f0[1] = static_cast<float>(src_y) * inv_h;
		cb.f0[2] = static_cast<float>(src_x + src_crop_w) * inv_w;
		cb.f0[3] = static_cast<float>(src_y + src_crop_h) * inv_h;
		cb.u1[0] = dst_luma ? 1u : 0u;
		cb.u1[1] = dst_bgra ? 1u : 0u;
		cb.u1[2] = src_x;
		cb.u1[3] = src_y;

		const DescriptorAlloc alloc = AllocateSlot();
		StageSrv(alloc.srv_cpu, 0, src_srgb);
		StageNullSrv(alloc.srv_cpu, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageUav(alloc.uav_cpu, 0, dst_linear);
		if (dst_luma)
			StageUav(alloc.uav_cpu, 1, dst_luma);
		else
			StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
		if (dst_bgra)
			StageUav(alloc.uav_cpu, 2, dst_bgra);
		else
			StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_B8G8R8A8_UNORM);
		StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

		BindPipelineState(cmd_list);
		cmd_list->SetPipelineState(m_pso_srgb_to_linear.Get());
		cmd_list->SetComputeRoot32BitConstants(0, 16, &cb, 0);
		cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
		cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
		cmd_list->Dispatch((dst_w + 15u) / 16u, (dst_h + 15u) / 16u, 1);
	}

	void VisionComputeShaders::DispatchLinearToSrgb(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* src_linear,
		ID3D12Resource* dst_srgb,
		uint32_t width,
		uint32_t height,
		float sharpness)
	{
		struct
		{
			uint32_t u0[4];
			float f0[4];
			float f1[4];
			uint32_t u1[4];
		} cb{};
		cb.u0[0] = width;
		cb.u0[1] = height;
		cb.f0[0] = std::clamp(sharpness, 0.0f, 1.0f);

		const DescriptorAlloc alloc = AllocateSlot();
		StageSrv(alloc.srv_cpu, 0, src_linear);
		StageNullSrv(alloc.srv_cpu, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageUav(alloc.uav_cpu, 0, dst_srgb);
		StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
		StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

		BindPipelineState(cmd_list);
		cmd_list->SetPipelineState(m_pso_linear_to_srgb.Get());
		cmd_list->SetComputeRoot32BitConstants(0, 16, &cb, 0);
		cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
		cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
		cmd_list->Dispatch((width + 15u) / 16u, (height + 15u) / 16u, 1);
	}

	void VisionComputeShaders::DispatchScaleMotion(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* src_flow,
		ID3D12Resource* dst_flow,
		uint32_t src_w,
		uint32_t src_h,
		uint32_t dst_w,
		uint32_t dst_h)
	{
		struct
		{
			uint32_t u0[4];
			float f0[4];
			float f1[4];
			uint32_t u1[4];
		} cb{};
		cb.u0[0] = dst_w;
		cb.u0[1] = dst_h;
		cb.f0[0] = static_cast<float>(dst_w) / static_cast<float>((std::max)(src_w, 1u));
		cb.f0[1] = static_cast<float>(dst_h) / static_cast<float>((std::max)(src_h, 1u));

		const DescriptorAlloc alloc = AllocateSlot();
		StageSrv(alloc.srv_cpu, 0, src_flow);
		StageNullSrv(alloc.srv_cpu, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageUav(alloc.uav_cpu, 0, dst_flow);
		StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
		StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

		BindPipelineState(cmd_list);
		cmd_list->SetPipelineState(m_pso_scale_motion.Get());
		cmd_list->SetComputeRoot32BitConstants(0, 16, &cb, 0);
		cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
		cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
		cmd_list->Dispatch((dst_w + 15u) / 16u, (dst_h + 15u) / 16u, 1);
	}

	void VisionComputeShaders::DispatchFillConstant(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* dst_tex,
		uint32_t width,
		uint32_t height,
		float v0,
		float v1,
		float v2,
		float v3)
	{
		struct
		{
			uint32_t u0[4];
			float f0[4];
			float f1[4];
			uint32_t u1[4];
		} cb{};
		cb.u0[0] = width;
		cb.u0[1] = height;
		cb.f0[0] = v0;
		cb.f0[1] = v1;
		cb.f0[2] = v2;
		cb.f0[3] = v3;

		const DescriptorAlloc alloc = AllocateSlot();
		StageNullSrv(alloc.srv_cpu, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageUav(alloc.uav_cpu, 0, dst_tex);
		StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
		StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

		const DXGI_FORMAT dst_fmt = dst_tex->GetDesc().Format;
		ID3D12PipelineState* pso = m_pso_fill_const.Get();
		if (dst_fmt == DXGI_FORMAT_R32_FLOAT)
			pso = m_pso_fill_const_r32.Get();
		else if (dst_fmt == DXGI_FORMAT_R16G16_FLOAT)
			pso = m_pso_fill_const_rg16.Get();

		BindPipelineState(cmd_list);
		cmd_list->SetPipelineState(pso);
		cmd_list->SetComputeRoot32BitConstants(0, 16, &cb, 0);
		cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
		cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
		cmd_list->Dispatch((width + 15u) / 16u, (height + 15u) / 16u, 1);
	}

	void VisionComputeShaders::DispatchScaleCopy(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* src_tex,
		ID3D12Resource* dst_rgba,
		ID3D12Resource* dst_luma,
		ID3D12Resource* dst_bgra,
		float uv_x0,
		float uv_y0,
		float uv_x1,
		float uv_y1,
		uint32_t dst_w,
		uint32_t dst_h)
	{
		struct
		{
			uint32_t u0[4];
			float f0[4];
			float f1[4];
			uint32_t u1[4];
		} cb{};
		cb.u0[0] = dst_w;
		cb.u0[1] = dst_h;
		cb.f0[0] = uv_x0;
		cb.f0[1] = uv_y0;
		cb.f0[2] = uv_x1;
		cb.f0[3] = uv_y1;
		cb.u1[0] = dst_luma ? 1u : 0u;
		cb.u1[1] = dst_bgra ? 1u : 0u;

		const DescriptorAlloc alloc = AllocateSlot();
		StageSrv(alloc.srv_cpu, 0, src_tex);
		StageNullSrv(alloc.srv_cpu, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullSrv(alloc.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageUav(alloc.uav_cpu, 0, dst_rgba);
		if (dst_luma)
			StageUav(alloc.uav_cpu, 1, dst_luma);
		else
			StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
		if (dst_bgra)
			StageUav(alloc.uav_cpu, 2, dst_bgra);
		else
			StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_B8G8R8A8_UNORM);
		StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

		BindPipelineState(cmd_list);
		cmd_list->SetPipelineState(m_pso_scale_copy.Get());
		cmd_list->SetComputeRoot32BitConstants(0, 16, &cb, 0);
		cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
		cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
		cmd_list->Dispatch((dst_w + 15u) / 16u, (dst_h + 15u) / 16u, 1);
	}

	void VisionComputeShaders::DispatchNvofDensify(ID3D12GraphicsCommandList* cmd_list,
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
		uint32_t cost_threshold)
	{
		uint32_t cb[16]{};
		cb[0] = grid_w;
		cb[1] = grid_h;
		cb[2] = working_w;
		cb[3] = working_h;
		cb[12] = grid_size;
		cb[13] = cost_threshold;

		const DescriptorAlloc alloc = AllocateSlot();
		StageSrv(alloc.srv_cpu, 0, raw_flow);
		StageSrv(alloc.srv_cpu, 1, raw_cost);
		StageSrv(alloc.srv_cpu, 2, prev_luma);
		StageSrv(alloc.srv_cpu, 3, cur_luma);
		StageUav(alloc.uav_cpu, 0, flow_out);
		StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
		StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
		StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

		BindPipelineState(cmd_list);
		cmd_list->SetPipelineState(m_pso_nvof_densify.Get());
		cmd_list->SetComputeRoot32BitConstants(0, 16, cb, 0);
		cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
		cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
		cmd_list->Dispatch((working_w + 15u) / 16u, (working_h + 15u) / 16u, 1);
	}

	void VisionComputeShaders::DispatchGpuOpticalFlow(ID3D12GraphicsCommandList* cmd_list,
		ID3D12Resource* prev_luma,
		ID3D12Resource* cur_luma,
		ID3D12Resource* prev_coarse_luma,
		ID3D12Resource* cur_coarse_luma,
		ID3D12Resource* coarse_flow,
		ID3D12Resource* flow_out,
		uint32_t width,
		uint32_t height,
		uint32_t coarse_w,
		uint32_t coarse_h)
	{
		BindPipelineState(cmd_list);

		// 1. Downsample previous & current luma 4x (if needed)
		D3D12_RESOURCE_BARRIER b1[2]{};
		b1[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b1[0].Transition = {prev_coarse_luma, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
		b1[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b1[1].Transition = {cur_coarse_luma, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
		cmd_list->ResourceBarrier(2, b1);

		{
			uint32_t cb[16]{};
			cb[0] = coarse_w;
			cb[1] = coarse_h;
			cb[2] = width;
			cb[3] = height;
			cmd_list->SetPipelineState(m_pso_luma_downsample.Get());
			cmd_list->SetComputeRoot32BitConstants(0, 16, cb, 0);

			const DescriptorAlloc a0 = AllocateSlot();
			StageSrv(a0.srv_cpu, 0, prev_luma);
			StageNullSrv(a0.srv_cpu, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullSrv(a0.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullSrv(a0.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullUav(a0.uav_cpu, 0, DXGI_FORMAT_R16G16_FLOAT);
			StageUav(a0.uav_cpu, 1, prev_coarse_luma);
			StageNullUav(a0.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullUav(a0.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
			cmd_list->SetComputeRootDescriptorTable(1, a0.srv_gpu);
			cmd_list->SetComputeRootDescriptorTable(2, a0.uav_gpu);
			cmd_list->Dispatch((coarse_w + 15u) / 16u, (coarse_h + 15u) / 16u, 1);

			const DescriptorAlloc a1 = AllocateSlot();
			StageSrv(a1.srv_cpu, 0, cur_luma);
			StageNullSrv(a1.srv_cpu, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullSrv(a1.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullSrv(a1.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullUav(a1.uav_cpu, 0, DXGI_FORMAT_R16G16_FLOAT);
			StageUav(a1.uav_cpu, 1, cur_coarse_luma);
			StageNullUav(a1.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullUav(a1.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
			cmd_list->SetComputeRootDescriptorTable(1, a1.srv_gpu);
			cmd_list->SetComputeRootDescriptorTable(2, a1.uav_gpu);
			cmd_list->Dispatch((coarse_w + 15u) / 16u, (coarse_h + 15u) / 16u, 1);
		}

		// 2. Coarse block matching
		D3D12_RESOURCE_BARRIER b2[3]{};
		b2[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b2[0].Transition = {prev_coarse_luma, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
		b2[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b2[1].Transition = {cur_coarse_luma, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
		b2[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b2[2].Transition = {coarse_flow, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
		cmd_list->ResourceBarrier(3, b2);

		{
			uint32_t cb[16]{};
			cb[0] = coarse_w;
			cb[1] = coarse_h;
			const DescriptorAlloc alloc = AllocateSlot();
			StageSrv(alloc.srv_cpu, 0, prev_coarse_luma);
			StageSrv(alloc.srv_cpu, 1, cur_coarse_luma);
			StageNullSrv(alloc.srv_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullSrv(alloc.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageUav(alloc.uav_cpu, 0, coarse_flow);
			StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
			StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

			cmd_list->SetPipelineState(m_pso_gpu_of_coarse.Get());
			cmd_list->SetComputeRoot32BitConstants(0, 16, cb, 0);
			cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
			cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
			cmd_list->Dispatch((coarse_w + 15u) / 16u, (coarse_h + 15u) / 16u, 1);
		}

		// 3. Full-res refinement + Lucas-Kanade subpixel polish
		D3D12_RESOURCE_BARRIER b3{};
		b3.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b3.Transition = {coarse_flow, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
		cmd_list->ResourceBarrier(1, &b3);

		{
			uint32_t cb[16]{};
			cb[0] = width;
			cb[1] = height;
			cb[2] = coarse_w;
			cb[3] = coarse_h;
			const DescriptorAlloc alloc = AllocateSlot();
			StageSrv(alloc.srv_cpu, 0, prev_luma);
			StageSrv(alloc.srv_cpu, 1, cur_luma);
			StageSrv(alloc.srv_cpu, 2, coarse_flow);
			StageNullSrv(alloc.srv_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageUav(alloc.uav_cpu, 0, flow_out);
			StageNullUav(alloc.uav_cpu, 1, DXGI_FORMAT_R8_UNORM);
			StageNullUav(alloc.uav_cpu, 2, DXGI_FORMAT_R8G8B8A8_UNORM);
			StageNullUav(alloc.uav_cpu, 3, DXGI_FORMAT_R8G8B8A8_UNORM);

			cmd_list->SetPipelineState(m_pso_gpu_of_refine.Get());
			cmd_list->SetComputeRoot32BitConstants(0, 16, cb, 0);
			cmd_list->SetComputeRootDescriptorTable(1, alloc.srv_gpu);
			cmd_list->SetComputeRootDescriptorTable(2, alloc.uav_gpu);
			cmd_list->Dispatch((width + 15u) / 16u, (height + 15u) / 16u, 1);
		}

		D3D12_RESOURCE_BARRIER b4[3]{};
		b4[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b4[0].Transition = {prev_coarse_luma, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON};
		b4[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b4[1].Transition = {cur_coarse_luma, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON};
		b4[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		b4[2].Transition = {coarse_flow, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON};
		cmd_list->ResourceBarrier(3, b4);
	}
} // namespace Vision
