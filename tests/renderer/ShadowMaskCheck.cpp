#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using Microsoft::WRL::ComPtr;
#define CHECK(x)                                       \
    do                                                 \
    {                                                  \
        if (!(x))                                      \
        {                                              \
            std::printf("Failed line %d\n", __LINE__); \
            return 1;                                  \
        }                                              \
    } while (0)

static std::string readSource(const char *name)
{
    std::ifstream input(std::string("external/owned-renderer/Source/") + name);
    return { std::istreambuf_iterator<char>(input), {} };
}

// Extract the production HLSL, including the receiver plane and edge treatment.
static std::string functionBody(const std::string &source, const char *signature)
{
    const auto start = source.find(signature);
    return source.substr(start, source.find("\n}", start) + 2 - start) + "\n";
}

int main()
{
    const auto native = readSource("native_shader.h");
    const std::string shader = R"(
#define NATIVE_LOOP_GUARD(id,k,n)
Texture2DArray<float> shadowDepth : register(t0);
SamplerState shadowGatherSampler : register(s0);
RWBuffer<float> outputValues : register(u0);
static float4 shadowBias[6];
)" + functionBody(readSource("shadow_softness.h"), "float shadowPlaneCompare(") +
                               functionBody(native, "float nativeShadowPlaneTap(") +
                               functionBody(native, "float nativeShadowSearch(") +
                               functionBody(native, "float4 nativeShadowBlockers(") +
                               functionBody(native, "float nativeShadowSoft(") + R"(
[numthreads(8,8,1)]void main(uint3 id:SV_DispatchThreadID){
 uint index=id.x+64*id.y;
 shadowBias[0]=float4(.05,.01,0,0);
 shadowBias[5]=float4(.025,.7,1,0);
 float2 at=float2(id.xy)+float2(.35,.8);
 float3 coord=float3(0,0,.53);
 float2 slope=float2(int(id.x%7)-3,int(id.y%5)-2)*.002;
 float2 start;sincos(index*.17,start.y,start.x);
 float search=nativeShadowSearch(0,1.5);
 float4 found=nativeShadowBlockers(0,coord,at,slope,.001,64,search,8,start,(id.x&1)!=0);
 outputValues[index]=nativeShadowSoft(0,coord,at,slope,.001,64,1.5,search,found,start,float2(2,-1));
})";
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                      D3D11_SDK_VERSION, &device, nullptr, &context)));
    std::array<float, 4096> depth{}, baseline{};
    for (unsigned i = 0; i < depth.size(); ++i)
        depth[i] = (i % 64 == 11 || (i % 64 > 25 && i % 5 != 0)) ? .2f + .01f * (i % 33) : 1.f;
    D3D11_TEXTURE2D_DESC desc = { 64,
                                  64,
                                  1,
                                  1,
                                  DXGI_FORMAT_R32_FLOAT,
                                  { 1, 0 },
                                  D3D11_USAGE_IMMUTABLE,
                                  D3D11_BIND_SHADER_RESOURCE,
                                  0,
                                  0 };
    D3D11_SUBRESOURCE_DATA data = { depth.data(), 256, 0 };
    ComPtr<ID3D11Texture2D> texture;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)));
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = desc.Format;
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray = { 0, 1, 0, 1 };
    ComPtr<ID3D11ShaderResourceView> srv;
    CHECK(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), &view, &srv)));
    context->CSSetShaderResources(0, 1, srv.GetAddressOf());
    D3D11_SAMPLER_DESC sampler{};
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampler.MaxAnisotropy = 1;
    ComPtr<ID3D11SamplerState> state;
    CHECK(SUCCEEDED(device->CreateSamplerState(&sampler, &state)));
    context->CSSetSamplers(0, 1, state.GetAddressOf());
    D3D11_BUFFER_DESC buffer = {
        sizeof(depth), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0
    };
    ComPtr<ID3D11Buffer> output, staging;
    CHECK(SUCCEEDED(device->CreateBuffer(&buffer, nullptr, &output)));
    buffer.Usage = D3D11_USAGE_STAGING;
    buffer.BindFlags = 0;
    buffer.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    CHECK(SUCCEEDED(device->CreateBuffer(&buffer, nullptr, &staging)));
    D3D11_UNORDERED_ACCESS_VIEW_DESC target{};
    target.Format = desc.Format;
    target.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    target.Buffer.NumElements = 4096;
    ComPtr<ID3D11UnorderedAccessView> uav;
    CHECK(SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), &target, &uav)));
    context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
    const D3D_SHADER_MACRO variant[] = { { "NATIVE_MASK_PCSS_LOW", "1" }, { nullptr, nullptr } };
    float delta = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        ComPtr<ID3DBlob> code, errors;
        const HRESULT hr = D3DCompile(shader.data(), shader.size(), nullptr,
                                      pass ? variant : nullptr, nullptr, "main", "cs_5_0",
                                      D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (errors)
            std::puts(static_cast<const char *>(errors->GetBufferPointer()));
        CHECK(SUCCEEDED(hr));
        ComPtr<ID3D11ComputeShader> cs;
        CHECK(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(),
                                                    nullptr, &cs)));
        context->CSSetShader(cs.Get(), nullptr, 0);
        const float clear[] = { -1, -1, -1, -1 };
        context->ClearUnorderedAccessViewFloat(uav.Get(), clear);
        context->Dispatch(8, 8, 1);
        context->CopyResource(staging.Get(), output.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        CHECK(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
        for (unsigned i = 0; i < depth.size(); ++i)
        {
            const float value = static_cast<const float *>(mapped.pData)[i];
            CHECK(value >= 0 && value <= 1);
            if (!pass)
                baseline[i] = value;
            else
                delta = (std::max)(delta, std::abs(value - baseline[i]));
        }
        context->Unmap(staging.Get(), 0);
    }
    std::printf("4096 pixels, max absolute difference %.9g\n", delta);
    CHECK(baseline[0] > .9f && baseline[2048 + 42] < .5f && delta < .0001f);
}
