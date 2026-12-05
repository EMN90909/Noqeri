#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "noqeri/rhi_platform.h"
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace {
struct Device {
    ComPtr<ID3D12Device> dev;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Fence> fence;
    HANDLE event=nullptr;
    uint64_t fenceValue=0;
    ComPtr<ID3D12DescriptorHeap> rtv,dsv;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso[2];
    ComPtr<ID3D12Resource> color,depth,vertex,readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT w=0,h=0,cap=0;
    bool failed=false;
    ~Device(){if(event)CloseHandle(event);}
    bool buffer(ComPtr<ID3D12Resource>& target,UINT64 bytes,D3D12_HEAP_TYPE heap,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES p{};p.Type=heap;p.CreationNodeMask=p.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=bytes;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return SUCCEEDED(dev->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&target)));
    }
    bool image(ComPtr<ID3D12Resource>& target,DXGI_FORMAT format,D3D12_RESOURCE_FLAGS flags,D3D12_RESOURCE_STATES state,const D3D12_CLEAR_VALUE& clear){
        D3D12_HEAP_PROPERTIES p{};p.Type=D3D12_HEAP_TYPE_DEFAULT;p.CreationNodeMask=p.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.DepthOrArraySize=1;d.MipLevels=1;d.Format=format;d.SampleDesc.Count=1;d.Flags=flags;
        return SUCCEEDED(dev->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,state,&clear,IID_PPV_ARGS(&target)));
    }
    static ComPtr<ID3DBlob> shader(const char* path,const char* profile){
        std::ifstream f(path,std::ios::binary|std::ios::ate);if(!f)return {};
        auto n=f.tellg();if(n<=0||n>4*1024*1024)return {};
        std::vector<char> s(static_cast<size_t>(n));f.seekg(0);if(!f.read(s.data(),n))return {};
        ComPtr<ID3DBlob> blob,error;
        if(FAILED(D3DCompile(s.data(),s.size(),path,nullptr,nullptr,"main",profile,D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error)))return {};
        return blob;
    }
    bool pipeline(ID3DBlob* vs,const char* fragment,ComPtr<ID3D12PipelineState>& out){
        auto ps=shader(fragment,"ps_5_0");if(!ps)return false;
        D3D12_INPUT_ELEMENT_DESC input{"TEXCOORD",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};p.pRootSignature=root.Get();p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};p.InputLayout={&input,1};
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;p.RasterizerState.DepthClipEnable=TRUE;
        auto& b=p.BlendState.RenderTarget[0];b.SrcBlend=D3D12_BLEND_ONE;b.DestBlend=D3D12_BLEND_ZERO;b.BlendOp=D3D12_BLEND_OP_ADD;b.SrcBlendAlpha=D3D12_BLEND_ONE;b.DestBlendAlpha=D3D12_BLEND_ZERO;b.BlendOpAlpha=D3D12_BLEND_OP_ADD;b.LogicOp=D3D12_LOGIC_OP_NOOP;b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        p.DepthStencilState.DepthEnable=TRUE;p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
        p.DepthStencilState.StencilReadMask=0xff;p.DepthStencilState.StencilWriteMask=0xff;
        p.DepthStencilState.FrontFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_COMPARISON_FUNC_ALWAYS};p.DepthStencilState.BackFace=p.DepthStencilState.FrontFace;
        p.SampleMask=UINT_MAX;p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;p.NumRenderTargets=1;p.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;p.DSVFormat=DXGI_FORMAT_D32_FLOAT;p.SampleDesc.Count=1;
        return SUCCEEDED(dev->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&out)));
    }
    bool open(UINT width,UINT height,UINT capacity,const char* vs,const char* fa,const char* fb){
        w=width;h=height;cap=capacity;
        ComPtr<IDXGIFactory4> factory;if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return false;
        // Prefer hardware. WARP is a genuine D3D12 software adapter, not proof of physical GPU execution.
        for(UINT i=0;;i++){ComPtr<IDXGIAdapter1> a;auto hr=factory->EnumAdapters1(i,&a);if(hr==DXGI_ERROR_NOT_FOUND)break;if(FAILED(hr))return false;DXGI_ADAPTER_DESC1 d{};if(FAILED(a->GetDesc1(&d))||(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;if(SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))))break;}
        if(!dev){ComPtr<IDXGIAdapter> warp;if(FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)))||FAILED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))))return false;}
        D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        if(FAILED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)))||FAILED(dev->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)))||FAILED(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)))||FAILED(cmd->Close())||FAILED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))))return false;
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!event)return false;
        D3D12_DESCRIPTOR_HEAP_DESC heap{};heap.NumDescriptors=1;heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;if(FAILED(dev->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&rtv))))return false;
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;if(FAILED(dev->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&dsv))))return false;
        D3D12_CLEAR_VALUE c{};c.Format=DXGI_FORMAT_R8G8B8A8_UNORM;c.Color[3]=1;
        D3D12_CLEAR_VALUE d{};d.Format=DXGI_FORMAT_D32_FLOAT;d.DepthStencil.Depth=1;
        if(!image(color,c.Format,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,D3D12_RESOURCE_STATE_RENDER_TARGET,c)||!image(depth,d.Format,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,D3D12_RESOURCE_STATE_DEPTH_WRITE,d))return false;
        dev->CreateRenderTargetView(color.Get(),nullptr,rtv->GetCPUDescriptorHandleForHeapStart());dev->CreateDepthStencilView(depth.Get(),nullptr,dsv->GetCPUDescriptorHandleForHeapStart());
        auto desc=color->GetDesc();UINT64 bytes=0;dev->GetCopyableFootprints(&desc,0,1,0,&footprint,nullptr,nullptr,&bytes);
        if(!buffer(vertex,UINT64(cap)*16,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ)||!buffer(readback,bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST))return false;
        D3D12_ROOT_SIGNATURE_DESC rd{};rd.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> sig,error;if(FAILED(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&sig,&error))||FAILED(dev->CreateRootSignature(0,sig->GetBufferPointer(),sig->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        auto v=shader(vs,"vs_5_0");return v&&pipeline(v.Get(),fa,pso[0])&&pipeline(v.Get(),fb,pso[1]);
    }
    bool wait(){
        if(fenceValue==UINT64_MAX)return false;
        auto v=++fenceValue;
        if(FAILED(queue->Signal(fence.Get(),v)))return false;
        if(fence->GetCompletedValue()<v&&(FAILED(fence->SetEventOnCompletion(v,event))||WaitForSingleObject(event,INFINITE)!=WAIT_OBJECT_0))return false;
        return SUCCEEDED(dev->GetDeviceRemovedReason());
    }
    int64_t draw(const double* data,UINT n,UINT split,uint32_t* pixels){
        if(failed)return -4;
        for(uint64_t i=0;i<uint64_t(n)*4;i++)if(!std::isfinite(data[i])||std::abs(data[i])>1e12)return -1;
        void* ptr=nullptr;D3D12_RANGE none{0,0};if(FAILED(vertex->Map(0,&none,&ptr)))return -3;
        auto* v=static_cast<float*>(ptr);for(uint64_t i=0;i<uint64_t(n)*4;i++)v[i]=float(data[i]);vertex->Unmap(0,nullptr);
        if(FAILED(alloc->Reset())||FAILED(cmd->Reset(alloc.Get(),nullptr))){failed=true;return -4;}
        auto rt=rtv->GetCPUDescriptorHandleForHeapStart();auto ds=dsv->GetCPUDescriptorHandleForHeapStart();
        const float black[4]={0,0,0,1};cmd->ClearRenderTargetView(rt,black,0,nullptr);cmd->ClearDepthStencilView(ds,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        cmd->OMSetRenderTargets(1,&rt,FALSE,&ds);cmd->SetGraphicsRootSignature(root.Get());
        D3D12_VIEWPORT vp{0,0,float(w),float(h),0,1};D3D12_RECT sc{0,0,LONG(w),LONG(h)};cmd->RSSetViewports(1,&vp);cmd->RSSetScissorRects(1,&sc);
        D3D12_VERTEX_BUFFER_VIEW vb{vertex->GetGPUVirtualAddress(),n*16,16};cmd->IASetVertexBuffers(0,1,&vb);cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if(split){cmd->SetPipelineState(pso[0].Get());cmd->DrawInstanced(split,1,0,0);}
        if(n>split){cmd->SetPipelineState(pso[1].Get());cmd->DrawInstanced(n-split,1,split,0);}
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={color.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};cmd->ResourceBarrier(1,&b);
        D3D12_TEXTURE_COPY_LOCATION src{};src.pResource=color.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION dst{};dst.pResource=readback.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=footprint;
        cmd->CopyTextureRegion(&dst,0,0,0,&src,nullptr);b.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;b.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;cmd->ResourceBarrier(1,&b);
        if(FAILED(cmd->Close())){failed=true;return -4;}ID3D12CommandList* lists[]={cmd.Get()};queue->ExecuteCommandLists(1,lists);
        if(!wait()){failed=true;return -4;}
        D3D12_RANGE range{SIZE_T(footprint.Offset),SIZE_T(footprint.Offset)+SIZE_T(footprint.Footprint.RowPitch)*(h-1)+SIZE_T(w)*4};ptr=nullptr;
        if(FAILED(readback->Map(0,&range,&ptr)))return -3;
        auto* rgba=static_cast<const uint8_t*>(ptr)+footprint.Offset;
        for(UINT y=0;y<h;y++)for(UINT x=0;x<w;x++){auto* p=rgba+uint64_t(y)*footprint.Footprint.RowPitch+4*x;pixels[uint64_t(y)*w+x]=(uint32_t(p[3])<<24)|(uint32_t(p[0])<<16)|(uint32_t(p[1])<<8)|p[2];}
        readback->Unmap(0,&none);return 0;
    }
};
std::mutex guard;std::unordered_map<int64_t,std::unique_ptr<Device>> devices;int64_t next=1;
}
extern "C" int64_t nq_rhi_open(uint64_t backend,uint64_t w,uint64_t h,uint64_t cap,uint64_t vs,uint64_t fa,uint64_t fb){
    if(backend!=3||!w||!h||w>4096||h>4096||cap<3||cap>1000000||!vs||!fa||!fb)return -1;
    try{auto r=std::make_unique<Device>();if(!r->open(UINT(w),UINT(h),UINT(cap),reinterpret_cast<const char*>(uintptr_t(vs)),reinterpret_cast<const char*>(uintptr_t(fa)),reinterpret_cast<const char*>(uintptr_t(fb))))return -2;
        std::lock_guard<std::mutex> lock(guard);if(next==INT64_MAX)return -3;auto id=next++;devices.emplace(id,std::move(r));return id;}catch(...){return -3;}
}
extern "C" int64_t nq_rhi_draw(int64_t id,const double* data,uint64_t n,uint64_t split,uint32_t* pixels,uint64_t capacity){
    std::lock_guard<std::mutex> lock(guard);auto it=devices.find(id);if(it==devices.end())return -1;auto& r=*it->second;
    if(!data||!pixels||n>r.cap||n%3||split>n||split%3||capacity<uint64_t(r.w)*r.h)return -1;return r.draw(data,UINT(n),UINT(split),pixels);
}
extern "C" int64_t nq_rhi_close(int64_t id){std::lock_guard<std::mutex> lock(guard);return devices.erase(id)?0:-1;}
