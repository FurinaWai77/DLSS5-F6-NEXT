// SPDX-License-Identifier: GPL-3.0-or-later
// Executes the production late HUDless copy on WARP; no game or FG SDK.
#include "../GameHudlessCopy.h"
#include <inputs/FG/GameHudlessInput.h>
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace {
unsigned checks=0;
void Check(bool v,const char* label) { ++checks; if(!v)throw std::runtime_error(label); }
void Hr(HRESULT v) { Check(SUCCEEDED(v),"graphics API succeeds"); }
struct Parameters final : NVSDK_NGX_Parameter {
    using Value=std::variant<unsigned long long,float,double,unsigned,int,ID3D11Resource*,ID3D12Resource*,void*>;
    std::unordered_map<std::string,Value> values;
    template<class T> NVSDK_NGX_Result Read(const char* key,T* out)const {
        const auto it=values.find(key);
        if(it!=values.end())if(const auto* v=std::get_if<T>(&it->second)){*out=*v;return NVSDK_NGX_Result_Success;}
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    }
#define PARAM(T) void Set(const char* key,T v)override{values.insert_or_assign(key,v);} NVSDK_NGX_Result Get(const char* key,T* v)const override{return Read(key,v);}
    PARAM(unsigned long long) PARAM(float) PARAM(double) PARAM(unsigned) PARAM(int)
    PARAM(ID3D11Resource*) PARAM(ID3D12Resource*) PARAM(void*)
#undef PARAM
    void Reset()override{values.clear();}
};
D3D12_RESOURCE_DESC Buffer(UINT64 bytes) {
    D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=bytes;
    d.Height=1;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;return d;
}
void Transition(ID3D12GraphicsCommandList* list,ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};list->ResourceBarrier(1,&b);
}
struct Fixture {
    ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;ComPtr<ID3D12InfoQueue> info;
    HANDLE event=nullptr;UINT64 serial=0;
    Fixture() {
        ComPtr<ID3D12Debug> debug;if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))debug->EnableDebugLayer();
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> adapter;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
        Hr(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        device.As(&info);D3D12_COMMAND_QUEUE_DESC q{};Hr(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)));
        Hr(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
        Hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));event=CreateEventW(nullptr,FALSE,FALSE,nullptr);Check(event!=nullptr,"fence event");
    }
    ~Fixture(){if(event)CloseHandle(event);}
    ComPtr<ID3D12Resource> Resource(D3D12_RESOURCE_DESC d,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state) {
        D3D12_HEAP_PROPERTIES heap{};heap.Type=type;ComPtr<ID3D12Resource> r;
        Hr(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r)));return r;
    }
    void Submit() {
        Hr(list->Close());ID3D12CommandList* commands[]{list.Get()};queue->ExecuteCommandLists(1,commands);
        Hr(queue->Signal(fence.Get(),++serial));Hr(fence->SetEventOnCompletion(serial,event));
        Check(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"actual submitted copy completes");
        Hr(allocator->Reset());Hr(list->Reset(allocator.Get(),nullptr));
    }
    void Clean() {
        if(!info)return;
        for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T bytes=0;Hr(info->GetMessage(i,nullptr,&bytes));
            std::vector<unsigned char> data(bytes);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());Hr(info->GetMessage(i,m,&bytes));
            if(m->Severity<=D3D12_MESSAGE_SEVERITY_WARNING){std::fprintf(stderr,"D3D12: %s\n",m->pDescription);Check(false,"production copy has no debug-layer warning/error");}}
    }
};
void CopyPixels(Fixture& f,bool flip) {
    D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=3;
    d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    auto source=f.Resource(d,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
    auto target=f.Resource(d,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};UINT64 bytes=0;f.device->GetCopyableFootprints(&d,0,1,0,&layout,nullptr,nullptr,&bytes);
    auto upload=f.Resource(Buffer(bytes),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto readback=f.Resource(Buffer(bytes),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
    Parameters p;p.Set("Opti.Hudless",source.Get());
    Check(!fg_inputs::ReadGameHudless<ID3D12Resource>(p,true),"missing DX12 state is refused");
    p.Set("Opti.Hudless.State",0u);
    Check(fg_inputs::ReadGameHudless<ID3D12Resource>(p,true)->state==0,"explicit COMMON zero is valid");
    p.Set("Opti.Hudless.State",unsigned(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE));
    p.Set("Opti.Hudless.Flip",unsigned(flip));
    auto staged=fg_inputs::ReadGameHudless<ID3D12Resource>(p,true);
    Check(staged&&staged->resource.Get()==source.Get()&&staged->flip==flip,"typed game resource is retained");
    p.Set("Opti.Hudless",static_cast<void*>(source.Get()));
    auto untyped=fg_inputs::ReadGameHudless<ID3D12Resource>(p,true);
    Check(untyped&&untyped->resource.Get()==source.Get(),"void game resource is retained");
    p.Reset();Check(!fg_inputs::ReadGameHudless<ID3D12Resource>(p,true),"missing current resource is refused");
    void* mapped=nullptr;const D3D12_RANGE noRead{0,0};Hr(upload->Map(0,&noRead,&mapped));std::memset(mapped,0,static_cast<size_t>(bytes));upload->Unmap(0,nullptr);
    D3D12_TEXTURE_COPY_LOCATION src{},dst{};src.pResource=upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=layout;
    dst.pResource=source.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    f.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);Transition(f.list.Get(),source.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);f.Submit();
    // The resource has already been supplied to ReadGameHudless. Write the
    // asymmetric content later, immediately before the actual capture point.
    std::array<std::array<unsigned char,4>,9> expected{};
    Hr(upload->Map(0,&noRead,&mapped));
    for(unsigned y=0;y<3;++y)for(unsigned x=0;x<3;++x){auto& pixel=expected[y*3+x];pixel={static_cast<unsigned char>(31+y*67+x*3),static_cast<unsigned char>(14+x*53),static_cast<unsigned char>(7+y*11),static_cast<unsigned char>(17+y*71+x*5)};std::memcpy(static_cast<unsigned char*>(mapped)+layout.Offset+y*layout.Footprint.RowPitch+x*4,pixel.data(),4);}
    upload->Unmap(0,nullptr);Transition(f.list.Get(),source.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
    f.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);Transition(f.list.Get(),source.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Check(!dlssg::hudless::Record(f.list.Get(),source.Get(),source.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,flip),"in-place read/write alias is refused");
    Check(dlssg::hudless::Record(f.list.Get(),staged->resource.Get(),target.Get(),static_cast<D3D12_RESOURCE_STATES>(staged->state),staged->flip),"actual production copy is recorded");
    Transition(f.list.Get(),target.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION read{},written{};read.pResource=readback.Get();read.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;read.PlacedFootprint=layout;
    written.pResource=target.Get();written.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;f.list->CopyTextureRegion(&read,0,0,0,&written,nullptr);
    // Verifies that Record restored the caller's actual source state.
    Transition(f.list.Get(),source.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);f.Submit();
    const D3D12_RANGE readRange{0,static_cast<SIZE_T>(bytes)};Hr(readback->Map(0,&readRange,&mapped));
    for(unsigned y=0;y<3;++y)for(unsigned x=0;x<3;++x)for(unsigned c=0;c<4;++c)
        Check(static_cast<unsigned char*>(mapped)[layout.Offset+y*layout.Footprint.RowPitch+x*4+c]==expected[(flip?2-y:y)*3+x][c],"late capture preserves channels, alpha and exact row orientation");
    readback->Unmap(0,nullptr);f.Clean();
}
}
int main(){try{Fixture f;CopyPixels(f,false);CopyPixels(f,true);Check(!dlssg::hudless::RowColour(DXGI_FORMAT_BC1_UNORM),"compressed rows cannot be flipped");std::printf("Game HUDless production WARP: %u checks passed; late writes and RGBA/flip verified\n",checks);return 0;}catch(const std::exception& e){std::fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
