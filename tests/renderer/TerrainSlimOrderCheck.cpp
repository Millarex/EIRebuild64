#include "../../external/owned-renderer/Source/terrain_slim_order.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <string>
#include <iterator>
#include <cstdio>

using Microsoft::WRL::ComPtr;
using owned::TerrainSlimOrder;
#define CHECK(x)                                       \
    do                                                 \
    {                                                  \
        if (!(x))                                      \
        {                                              \
            std::printf("Failed line %d\n", __LINE__); \
            return 1;                                  \
        }                                              \
    } while (0)

int main()
{
    constexpr unsigned end = TerrainSlimOrder::limit;
    TerrainSlimOrder order;
    CHECK(order.reserve(0, end, 0, false) && !order.bias);
    CHECK(!order.reserve(end, 1, 0, false));
    CHECK(!order.reserve(0, UINT_MAX, UINT_MAX, true));
    CHECK(!order.reserve(end - 4, 2, 1, true) && !order.bias);
    CHECK(order.reserve(end - 5, 2, 1, true) && order.bias == 2);
    CHECK(!order.reserve(end - 2, 1, 0, false));
    CHECK(order.reserve(end - 3, 1, 0, false));
    order = {};
    CHECK(order.reserve(0, 3, 1, true));
    const unsigned nearA = TerrainSlimOrder::tail(1, order.bias);
    CHECK(nearA == 7 && order.reserve(4, 2, 1, true));
    const unsigned nearB = TerrainSlimOrder::tail(0, order.bias);
    CHECK(nearB == 10 && order.reserve(7, 1, 0, false));

    // Compile the actual winner function on WARP. The replay order below
    // deliberately differs from raster order, as with atomic list appends.
    std::ifstream file("external/owned-renderer/Source/native_shader.h");
    const std::string source(std::istreambuf_iterator<char>{ file }, {});
    const auto start = source.find("uint terrainSlimKey(");
    CHECK(start != std::string::npos);
    const std::string shader = "static uint nativeLiquidLayer, nativeContactTail;\n" +
                               source.substr(start, source.find('}', start) - start + 1) + R"(
RWBuffer<uint> results:register(u0);
uint key(uint slot,uint tail,bool miss){
 nativeContactTail=tail;
 return terrainSlimKey(slot,miss);
}
[numthreads(1,1,1)]void main(){
 nativeLiquidLayer=0;
 uint a=)" + std::to_string(nearA) +
                               ", b=" + std::to_string(nearB) + R"(;
 uint farMiss=key(2,1,true), nearHit=key(0,a,false), nearMiss=key(0,a,true);
 uint steep=key(3,a,true), next=key(4,a,false);
 results[0]=key(0,1,false);
 results[1]=max(farMiss,nearHit);
 results[2]=max(nearMiss,key(2,1,false));
 results[3]=max(steep,nearMiss);
 results[4]=max(next,steep);
 results[5]=max(key(5,a,true),key(4,b,false));
 results[6]=max(key(6,b,true),key(7,b,false));
 uint origin[2]={0,2};
 results[7]=0;
 [unroll]for(uint i=0;i<2;i++){
  if(key(origin[i],i==0?a:1,true)==max(farMiss,nearMiss))results[7]|=1u<<i;
 }
 nativeLiquidLayer=127u<<24;
 results[8]=key(0xffffffu,0,true);
 results[9]=key(0xfffffdu,4,false);
})";
    ComPtr<ID3DBlob> code, errors;
    HRESULT hr = D3DCompile(shader.data(), shader.size(), nullptr, nullptr, nullptr, "main",
                            "cs_5_0", 0, 0, &code, &errors);
    if (errors)
        std::puts(static_cast<const char *>(errors->GetBufferPointer()));
    CHECK(SUCCEEDED(hr));
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                      D3D11_SDK_VERSION, &device, nullptr, &context)));
    ComPtr<ID3D11ComputeShader> cs;
    CHECK(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(),
                                                nullptr, &cs)));
    const UINT expected[] = { 0, 6, 7, 13, 14, 18, 24, 1, UINT_MAX, UINT_MAX - 1 };
    D3D11_BUFFER_DESC desc = {
        sizeof(expected), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0
    };
    ComPtr<ID3D11Buffer> output, readback;
    CHECK(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &output)));
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    CHECK(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &readback)));
    D3D11_UNORDERED_ACCESS_VIEW_DESC view = {};
    view.Format = DXGI_FORMAT_R32_UINT;
    view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    view.Buffer.NumElements = 10;
    ComPtr<ID3D11UnorderedAccessView> uav;
    CHECK(SUCCEEDED(device->CreateUnorderedAccessView(output.Get(), &view, &uav)));
    context->CSSetShader(cs.Get(), nullptr, 0);
    context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
    context->Dispatch(1, 1, 1);
    context->CopyResource(readback.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    CHECK(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    for (unsigned i = 0; i < 10; ++i)
        CHECK(static_cast<const UINT *>(mapped.pData)[i] == expected[i]);
    context->Unmap(readback.Get(), 0);
    std::puts("Terrain slim order OK");
}
