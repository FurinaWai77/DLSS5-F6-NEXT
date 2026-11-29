// SPDX-License-Identifier: GPL-3.0-or-later
// Real DX12 pixel and delayed-queue tests of the production presentation copies.
#define NOMINMAX
#include <runtime/NrPresentationOutput.h>
#include <dlssnr/DlssNrCurrentOutputCapture.h>
#include <shaders/dlssnr/EvaluateColourSnapshot.h>
#include <shaders/dlssnr/FinishedColourConstants.h>
#include <shaders/dlssnr/precompile/dlssnr_finished_color_Shader.h>
#include <cmath>
#include <fstream>
#include <shaders/dlssnr/DlssNr_RecordingLifetime.h>
#include <dxgi1_4.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
unsigned checks = 0;
void Check(bool ok, const char* why) { ++checks; if (!ok) throw std::runtime_error(why); }
void Hr(HRESULT hr) {
    if (FAILED(hr)) std::fprintf(stderr,"DX12 HRESULT: 0x%08lX\n",static_cast<unsigned long>(hr));
    Check(SUCCEEDED(hr), "DX12 operation failed");
}
constexpr UINT Width = 17, Height = 7;
using Pixel = std::array<float, 4>;
Pixel Pattern(unsigned frame, unsigned x, unsigned y)
{ return {float(frame), float(x) / Width, float(y) / Height, 1.0f}; }
void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    if (before == after) return;
    D3D12_RESOURCE_BARRIER b {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    list->ResourceBarrier(1, &b);
}
struct Capture {
    ComPtr<ID3D12Resource> readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
    void Expect(unsigned frame) const {
        void* data = nullptr;
        Hr(readback->Map(0, nullptr, &data));
        const auto* mapped = static_cast<const unsigned char*>(data);
        for (unsigned y=0; y<Height; ++y) for (unsigned x=0; x<Width; ++x) {
            Pixel p {};
            std::memcpy(p.data(), mapped+footprint.Offset+size_t(y)*footprint.Footprint.RowPitch+x*sizeof(Pixel), sizeof(p));
            Check(p == Pattern(frame,x,y), "actual pixel belongs to the expected source/model result");
        }
        D3D12_RANGE unchanged {0,0}; readback->Unmap(0, &unchanged);
    }
};
struct Fixture {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    std::vector<ComPtr<ID3D12Resource>> uploads;
    Fixture() {
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> warp;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory))); Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        Hr(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q {}; q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        Hr(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        Hr(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
        Hr(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    }
    ComPtr<ID3D12Resource> Buffer(UINT64 bytes, D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_STATES state) {
        D3D12_HEAP_PROPERTIES hp {}; hp.Type = heapType;
        D3D12_RESOURCE_DESC d {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=bytes; d.Height=1; d.DepthOrArraySize=d.MipLevels=1; d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> result;
        Hr(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&result)));
        return result;
    }
    ComPtr<ID3D12Resource> Texture(unsigned frame, D3D12_RESOURCE_STATES state, DXGI_FORMAT storage = DXGI_FORMAT_R32G32B32A32_FLOAT,
        Pixel (*pattern)(unsigned,unsigned,unsigned) = Pattern) {
        D3D12_HEAP_PROPERTIES hp {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d {}; d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=Width; d.Height=Height; d.DepthOrArraySize=d.MipLevels=1; d.SampleDesc.Count=1;
        d.Format=storage; d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> texture;
        Hr(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&texture)));
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {}; UINT64 bytes=0;
        device->GetCopyableFootprints(&d,0,1,0,&fp,nullptr,nullptr,&bytes);
        auto upload=Buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        unsigned char* mapped=nullptr; Hr(upload->Map(0,nullptr,reinterpret_cast<void**>(&mapped)));
        for (unsigned y=0;y<Height;++y) for (unsigned x=0;x<Width;++x) {
            const auto p=pattern(frame,x,y);
            std::memcpy(mapped+fp.Offset+size_t(y)*fp.Footprint.RowPitch+x*sizeof(Pixel),p.data(),sizeof(p));
        }
        upload->Unmap(0,nullptr); uploads.push_back(upload);
        D3D12_TEXTURE_COPY_LOCATION from {},to {};
        from.pResource=upload.Get(); from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; from.PlacedFootprint=fp;
        to.pResource=texture.Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        Transition(list.Get(),texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,state);
        return texture;
    }
    Capture Snapshot(ID3D12Resource* texture,D3D12_RESOURCE_STATES state) {
        Capture result; UINT64 bytes=0; const auto d=texture->GetDesc();
        device->GetCopyableFootprints(&d,0,1,0,&result.footprint,nullptr,nullptr,&bytes);
        result.readback=Buffer(bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        Transition(list.Get(),texture,state,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from {},to {};
        from.pResource=texture; from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource=result.readback.Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint=result.footprint;
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        Transition(list.Get(),texture,D3D12_RESOURCE_STATE_COPY_SOURCE,state);
        return result;
    }
    void Submit() {
        Hr(list->Close()); ID3D12CommandList* batch [] {list.Get()}; queue->ExecuteCommandLists(1,batch);
    }
    void Drain() {
        ComPtr<ID3D12Fence> fence; Hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        Hr(queue->Signal(fence.Get(),1));
        HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr); Check(event!=nullptr,"completion event");
        const auto hr=fence->SetEventOnCompletion(1,event);
        const auto waited=SUCCEEDED(hr)?WaitForSingleObject(event,10000):WAIT_FAILED;
        CloseHandle(event); Hr(hr); Check(waited==WAIT_OBJECT_0,"actual submission queue completed");
    }
    void Reset() { Hr(allocator->Reset()); Hr(list->Reset(allocator.Get(),nullptr)); }
};
void DirectInput();
void Pixels() {
    DirectInput();
    Fixture f;
    auto raw=f.Texture(1,D3D12_RESOURCE_STATE_PRESENT);
    auto work=f.Texture(9,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto model=f.Texture(2,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Check(!NrPresentation::RecordCopy(nullptr,raw.Get(),D3D12_RESOURCE_STATE_PRESENT,work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"missing recording rejected");
    Check(!NrPresentation::RecordCopy(f.list.Get(),raw.Get(),D3D12_RESOURCE_STATE_PRESENT,raw.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"raw cannot be its own work target");
    Check(!NrPresentation::RecordCopy(f.list.Get(),nullptr,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,raw.Get(),D3D12_RESOURCE_STATE_PRESENT),"missing result rejected");
    Check(NrPresentation::RecordCopy(f.list.Get(),raw.Get(),D3D12_RESOURCE_STATE_PRESENT,work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"copy current raw input");
    const auto input=f.Snapshot(work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    // Stand in for a completed model/Look/detail stage with an asymmetric answer.
    Check(NrPresentation::RecordCopy(f.list.Get(),model.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"private stages receive a fresh result");
    const auto untouched=f.Snapshot(raw.Get(),D3D12_RESOURCE_STATE_PRESENT);
    Check(NrPresentation::RecordCopy(f.list.Get(),work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,raw.Get(),D3D12_RESOURCE_STATE_PRESENT),"publish complete stages once");
    const auto final=f.Snapshot(raw.Get(),D3D12_RESOURCE_STATE_PRESENT);
    f.Submit(); f.Drain(); input.Expect(1); untouched.Expect(1); final.Expect(2); f.Reset();

    // Model failure/warmup may change private work, but must leave this new raw
    // source visible, without borrowing the preceding model's completed colour.
    auto next=f.Texture(3,D3D12_RESOURCE_STATE_PRESENT);
    Check(NrPresentation::RecordCopy(f.list.Get(),next.Get(),D3D12_RESOURCE_STATE_PRESENT,work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"next source refreshes private input");
    const auto fresh=f.Snapshot(work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const auto skipped=f.Snapshot(next.Get(),D3D12_RESOURCE_STATE_PRESENT);
    f.Submit(); f.Drain(); fresh.Expect(3); skipped.Expect(3); f.Reset();
    Check(NrPresentation::RecordCopy(f.list.Get(),model.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,next.Get(),D3D12_RESOURCE_STATE_PRESENT),"record unexecuted answer");
    Hr(f.list->Close()); f.Reset(); // actual discard; no Execute
    const auto discarded=f.Snapshot(next.Get(),D3D12_RESOURCE_STATE_PRESENT);
    f.Submit(); f.Drain(); discarded.Expect(3);
}
void DirectInput() {
    Fixture f;
    auto raw=f.Texture(3,D3D12_RESOURCE_STATE_PRESENT);
    auto work=f.Texture(9,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto model=f.Texture(4,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    using namespace NrPresentation;
    Check(!PrepareColourInput(nullptr,raw.Get(),D3D12_RESOURCE_STATE_PRESENT,work.Get(),
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,false).resource,"direct input still requires a real recording");
    Check(!CompatibleColourInput(raw.Get(),raw.Get()),"direct input may not alias private output");
    const auto input=PrepareColourInput(f.list.Get(),raw.Get(),D3D12_RESOURCE_STATE_PRESENT,work.Get(),
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,false);
    Check(input.resource==raw.Get() && input.state==D3D12_RESOURCE_STATE_PRESENT,
        "ordinary encode reads the actual current source");
    const auto current=f.Snapshot(input.resource,input.state);
    const auto uncopied=f.Snapshot(work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Check(RecordCopy(f.list.Get(),model.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,work.Get(),
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"private result is produced independently of input");
    const auto untouched=f.Snapshot(raw.Get(),D3D12_RESOURCE_STATE_PRESENT);
    Check(RecordCopy(f.list.Get(),work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,raw.Get(),D3D12_RESOURCE_STATE_PRESENT),"only final success publishes to source");
    const auto final=f.Snapshot(raw.Get(),D3D12_RESOURCE_STATE_PRESENT);
    f.Submit();f.Drain();current.Expect(3);uncopied.Expect(9);untouched.Expect(3);final.Expect(4);f.Reset();
    auto next=f.Texture(5,D3D12_RESOURCE_STATE_PRESENT);
    const auto writable=PrepareColourInput(f.list.Get(),next.Get(),D3D12_RESOURCE_STATE_PRESENT,work.Get(),
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);
    Check(writable.resource==work.Get() && writable.state==D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        "LUT/hold keep a private writable input");
    const auto copied=f.Snapshot(work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Check(RecordCopy(f.list.Get(),model.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,work.Get(),
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"LUT/hold writes only to private input");
    const auto failed=f.Snapshot(next.Get(),D3D12_RESOURCE_STATE_PRESENT);
    f.Submit();f.Drain();copied.Expect(5);failed.Expect(5);
}
void EvaluateSnapshot() {
    Fixture fixture;
    const auto source = fixture.Texture(7, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, DXGI_FORMAT_R32G32B32A32_TYPELESS);
    ComPtr<ID3D12Resource> snapshot;
    Check(DlssNr::EvaluateColour::Prepare(fixture.device.Get(), source->GetDesc(), snapshot), "allocate typed scene copy");
    Check(snapshot->GetDesc().Format == DXGI_FORMAT_R32G32B32A32_FLOAT, "scene copy has readable typed storage");
    Check(DlssNr::EvaluateColour::View(DXGI_FORMAT_R8G8B8A8_TYPELESS) == DXGI_FORMAT_R8G8B8A8_UNORM &&
          DlssNr::EvaluateColour::View(DXGI_FORMAT_R16G16B16A16_TYPELESS) == DXGI_FORMAT_R16G16B16A16_FLOAT &&
          DlssNr::EvaluateColour::View(DXGI_FORMAT_R8G8B8A8_UINT) == DXGI_FORMAT_UNKNOWN, "color view family admission");
    DlssNr::EvaluateColour::Record(fixture.list.Get(), source.Get(), snapshot.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const auto captured = fixture.Snapshot(snapshot.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    fixture.Submit(); fixture.Drain(); captured.Expect(7);
}
#include "NrSceneGainMarker.inl"
ComPtr<ID3D12Resource> EvidenceTexture(Fixture& fixture, UINT width, UINT height, DXGI_FORMAT format,
                                      unsigned bytesPerPixel, unsigned marker, D3D12_RESOURCE_STATES state, bool solidGrey = false)
{
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{}; desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width=width; desc.Height=height; desc.DepthOrArraySize=desc.MipLevels=1; desc.SampleDesc.Count=1;
    desc.Format=format; desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ComPtr<ID3D12Resource> texture;
    Hr(fixture.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&texture)));
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; UINT64 bytes=0;
    fixture.device->GetCopyableFootprints(&desc,0,1,0,&footprint,nullptr,nullptr,&bytes);
    auto upload=fixture.Buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    unsigned char* mapped=nullptr;
    Hr(upload->Map(0,nullptr,reinterpret_cast<void**>(&mapped)));
    for (unsigned row=0;row<height;++row) for (unsigned byte=0;byte<width*bytesPerPixel;++byte)
        mapped[footprint.Offset+size_t(row)*footprint.Footprint.RowPitch+byte]=static_cast<unsigned char>(
            solidGrey ? (byte % 4 == 3 ? 255 : marker) : marker+row+byte);
    upload->Unmap(0,nullptr); fixture.uploads.push_back(upload);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource=upload.Get(); from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; from.PlacedFootprint=footprint;
    to.pResource=texture.Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    fixture.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    Transition(fixture.list.Get(),texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,state);
    return texture;
}
void Mode101Bundle(UINT width, UINT height) {
    Fixture fixture;
    using namespace DlssNrCurrentOutput;
    auto& service=DlssNrCurrentOutput::Capture::Instance();
    Check(!service.Mode101Requested(),"mode 101 capture is opt in");
    wchar_t modulePath[32768]{};
    const auto moduleLength=GetModuleFileNameW(nullptr,modulePath,static_cast<DWORD>(std::size(modulePath)));
    Check(moduleLength && moduleLength<std::size(modulePath),"fixture output root resolved");
    const auto directory=std::filesystem::path(modulePath).parent_path()/"nr-mode101-warp-fixture";
    service.Request(directory,true);
    Check(service.Mode101Requested() && !service.Requested(),"ordinary capture cannot consume a mode 101 request");
    std::filesystem::path output(service.GetStatus().directory);
    DlssNrCurrentOutput::Capture::PresentScope scope;
    constexpr auto srv=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    auto raw=EvidenceTexture(fixture,width,height,DXGI_FORMAT_R8G8B8A8_UNORM,4,1,srv);
    auto fresh=EvidenceTexture(fixture,width,height,DXGI_FORMAT_R8G8B8A8_UNORM,4,2,srv);
    auto corrected=EvidenceTexture(fixture,width,height,DXGI_FORMAT_R8G8B8A8_UNORM,4,3,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto motion=EvidenceTexture(fixture,width,height,DXGI_FORMAT_R16G16B16A16_FLOAT,8,4,srv);
    auto mask=EvidenceTexture(fixture,width/2,height/2,DXGI_FORMAT_R8_UNORM,1,5,srv|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    auto previousRaw=EvidenceTexture(fixture,width,height,DXGI_FORMAT_R8G8B8A8_UNORM,4,6,srv);
    auto* list=fixture.list.Get(); DlssNrGpuLifetime::Registry registry;auto use=registry.Recording(fixture.device.Get(),list);
    const Mode101Evidence::Sources sources{raw.Get(),fresh.Get(),corrected.Get(),motion.Get(),mask.Get(),previousRaw.Get()};
    Mode101Evidence invalidLayout;
    Check(!invalidLayout.Prepare(fixture.device.Get(),{raw.Get(),fresh.Get(),corrected.Get(),motion.Get(),nullptr,previousRaw.Get()}),"no mask cannot supply complete pixels");
    Mode101Evidence aliasedLayout;
    Check(!aliasedLayout.Prepare(fixture.device.Get(),{raw.Get(),raw.Get(),corrected.Get(),motion.Get(),mask.Get(),previousRaw.Get()}),"aliased fresh and raw stages rejected");
    auto wrongMask=fixture.Texture(9,srv);
    Mode101Evidence wrongGuide;
    Check(!wrongGuide.Prepare(fixture.device.Get(),{raw.Get(),fresh.Get(),corrected.Get(),motion.Get(),wrongMask.Get(),previousRaw.Get()}),"full-size non-mask layout rejected");
    Mode101Evidence missingPrevious;
    Check(!missingPrevious.Prepare(fixture.device.Get(),{raw.Get(),fresh.Get(),corrected.Get(),motion.Get(),mask.Get()}),"missing history raw rejected");
    ComPtr<ID3D12Fence> producerFence;
    Hr(fixture.device->CreateFence(1,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&producerFence)));
    Hr(fixture.queue->Wait(producerFence.Get(),1));
    Mode101Stamp stamp{}; stamp.ordinal=71; stamp.previousOrdinal=69; stamp.attempt=74; stamp.generation=2;
    stamp.feature=3; stamp.context=4; stamp.guideEpoch=5; stamp.configuration=6; stamp.captureSerial=7;
    stamp.swapchain=8; stamp.backbuffer=reinterpret_cast<uintptr_t>(fresh.Get()); stamp.backbufferFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
    stamp.workingEncoding=stamp.sourceEncoding=2; stamp.producerQueue=reinterpret_cast<uintptr_t>(fixture.queue.Get());
    stamp.producerList=reinterpret_cast<uintptr_t>(list); stamp.producerFence=reinterpret_cast<uintptr_t>(producerFence.Get()); stamp.producerTarget=1;
    Check(!service.RecordMode101(list,fixture.device.Get(),fixture.queue.Get(),use,stamp,sources),"nonadjacent history cannot produce a bundle");
    Check(service.Mode101Requested() && !std::filesystem::exists(output),"rejected source has not published a bundle");
    stamp.previousOrdinal=70;
    Check(!service.RecordMode101(list,fixture.device.Get(),fixture.queue.Get(),{},stamp,sources),"missing recording ownership refused");
    Check(service.RecordMode101(list,fixture.device.Get(),fixture.queue.Get(),use,stamp,sources),"six actual stage planes admitted");
    Check(!service.Mode101Requested(),"one shot consumed");
    ComPtr<ID3D12Fence> gate;Hr(fixture.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate)));
    Hr(fixture.queue->Wait(gate.Get(),1));fixture.Submit();ID3D12CommandList* lists[]{list};service.Submitted(fixture.queue.Get(),1,lists);
    Check(!std::filesystem::exists(output),"uncompleted real queue cannot publish");
    Hr(gate->Signal(1));fixture.Drain();
    Check(!std::filesystem::exists(output),"unclosed recording cannot publish");
    fixture.Reset();service.Reset(list);
    for(unsigned index=0;index<1000 && service.GetStatus().busy;++index) Sleep(10);
    Check(!service.GetStatus().failed && std::filesystem::exists(output/"metadata.json"),"complete bundle published");
    std::ifstream metadata(output/"metadata.json");
    const std::string manifest((std::istreambuf_iterator<char>(metadata)),{});
    Check(manifest.find("f6.nr-mode101-stages.v2")!=std::string::npos &&
          manifest.find("before corrected writeback")!=std::string::npos &&
          manifest.find("\"previousHistoryOrdinal\":70")!=std::string::npos,"manifest records the stage and adjacent history binding");
    Check(manifest.find("\"srSceneCaptured\":false")!=std::string::npos &&
          manifest.find("\"nativeGuidesCaptured\":false")!=std::string::npos &&
          manifest.find("\"scanoutCaptured\":false")!=std::string::npos,"manifest excludes unsupported claims");
    const unsigned previousWidth=Mode101Evidence::PreviousExtent(width), previousHeight=Mode101Evidence::PreviousExtent(height);
    const unsigned previousX=(width-previousWidth)/2, previousY=(height-previousHeight)/2;
    Check(manifest.find("\"previousRawRegionCaptured\":true")!=std::string::npos &&
          manifest.find(width==previousWidth && height==previousHeight?"\"previousRawFullFrameCaptured\":true":
            "\"previousRawFullFrameCaptured\":false")!=std::string::npos &&
          manifest.find("\"previousFreshCaptured\":false")!=std::string::npos &&
          manifest.find("\"previousCorrectedCaptured\":false")!=std::string::npos,"prior raw region is explicit, not complete prior stages");
    const auto previousRect="\"copyRect\":["+std::to_string(previousX)+','+std::to_string(previousY)+','+
        std::to_string(previousWidth)+','+std::to_string(previousHeight)+']';
    Check(manifest.find(previousRect,manifest.find("\"name\":\"previousRaw\""))!=std::string::npos,"previous raw rectangle names source coordinates");
    for(unsigned plane=0;plane<Mode101Evidence::names.size();++plane){
        const auto path=output/(std::string(Mode101Evidence::names[plane])+".raw");
        const bool previous=plane==5;
        const auto rows=previous?previousHeight:plane==4?height/2:height;
        const auto rowBytes=previous?previousWidth*4:plane==4?width/2:width*(plane==3?8:4);
        std::ifstream bytes(path,std::ios::binary); Check(std::filesystem::file_size(path)==rows*rowBytes,"tight typed plane layout");
        for(unsigned row=0;row<rows;++row) for(unsigned byte=0;byte<rowBytes;++byte)
            Check(bytes.get()==static_cast<unsigned char>(plane+1+row+byte+(previous?previousY+previousX*4:0)),
                "actual bytes preserve plane, row order and source crop");
    }
    Hr(list->Close());std::printf("synthetic mode 101 stage fixture: %s\n",output.string().c_str());
}
enum class BurstCase { Complete, Unsubmitted, Replay, WindowExpired };
void Mode101Burst(BurstCase scenario)
{
    Fixture fixture;
    using namespace DlssNrCurrentOutput;
    auto& service = DlssNrCurrentOutput::Capture::Instance();
    wchar_t modulePath[32768] {};
    const auto length = GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(std::size(modulePath)));
    Check(length && length < std::size(modulePath), "burst output root resolved");
    const auto root = std::filesystem::path(modulePath).parent_path() / "nr-mode101-burst-warp-fixture";
    constexpr unsigned width = 264, height = 260;
    constexpr auto srv = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    auto raw = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 11, srv);
    constexpr auto uav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    auto fresh = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 60, srv, true);
    auto corrected = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 70, uav, true);
    ComPtr<ID3D12Resource> nextFresh, skippedFresh, nextCorrected, previousRaw;
    if (scenario == BurstCase::Complete)
    {
        nextFresh = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 100, srv, true);
        skippedFresh = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 100, srv, true);
        nextCorrected = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 80, uav, true);
        previousRaw = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 11, srv);
    }
    auto motion = EvidenceTexture(fixture, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, 44, srv);
    auto mask = EvidenceTexture(fixture, width/2, height/2, DXGI_FORMAT_R8_UNORM, 1, 55, srv|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    fixture.Submit(); fixture.Drain(); fixture.Reset();
    std::array<ComPtr<ID3D12GraphicsCommandList>, 3> lists;
    std::array<ComPtr<ID3D12CommandAllocator>, 3> allocators;
    lists[0] = fixture.list; allocators[0] = fixture.allocator;
    for (size_t index = 1; index < lists.size(); ++index)
    {
        Hr(fixture.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocators[index])));
        Hr(fixture.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[index].Get(), nullptr, IID_PPV_ARGS(&lists[index])));
    }
    ComPtr<ID3D12Fence> gate;
    Hr(fixture.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)));
    auto* queue = fixture.queue.Get();
    DlssNrCurrentOutput::Capture::PresentScope scope;
    DlssNrGpuLifetime::Registry registry;
    unsigned writebackInvocations = 0;
    const auto record = [&](size_t index, uint64_t ordinal) {
        auto* list = lists[index].Get();
        const bool alternate = scenario == BurstCase::Complete && ordinal % 2 == 0;
        auto* source = alternate ? (ordinal == 102 ? nextFresh.Get() : skippedFresh.Get()) : fresh.Get();
        Mode101Stamp stamp {};
        stamp.ordinal = ordinal; stamp.previousOrdinal = ordinal - 1; stamp.attempt = ordinal;
        stamp.captureSerial = ordinal; stamp.generation = 2; stamp.feature = 3; stamp.context = 4;
        stamp.guideEpoch = 5; stamp.configuration = 6; stamp.swapchain = 7;
        stamp.backbuffer = reinterpret_cast<uintptr_t>(static_cast<IUnknown*>(source));
        stamp.backbufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        stamp.workingEncoding = stamp.sourceEncoding = 2; stamp.producerQueue = reinterpret_cast<uintptr_t>(queue);
        stamp.producerList = reinterpret_cast<uintptr_t>(list); stamp.producerFence = reinterpret_cast<uintptr_t>(gate.Get());
        stamp.producerTarget = 1;
        const Mode101Evidence::Sources sources {raw.Get(), source,
            alternate ? nextCorrected.Get() : corrected.Get(), motion.Get(), mask.Get(), alternate ? previousRaw.Get() : nullptr};
        const bool recorded = service.RecordMode101(list, fixture.device.Get(), queue, registry.Recording(fixture.device.Get(), list),
            stamp, sources, alternate ? source : nullptr, [&] {
                ++writebackInvocations;
                if (ordinal != 102) return false;
                D3D12_RESOURCE_BARRIER transition {};
                transition.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                transition.Transition = {source, 0, srv, D3D12_RESOURCE_STATE_PRESENT};
                list->ResourceBarrier(1, &transition);
                return NrPresentation::RecordCopy(list, sources[2], uav, source, D3D12_RESOURCE_STATE_PRESENT);
            });
        if (recorded && ordinal == 102)
        {
            D3D12_RESOURCE_BARRIER transition {};
            transition.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            transition.Transition = {source, 0, D3D12_RESOURCE_STATE_PRESENT, srv};
            list->ResourceBarrier(1, &transition);
        }
        return recorded;
    };
    const auto admit = [&](size_t index, uint64_t ordinal) {
        for (unsigned step = 0; step < 100; ++step)
        {
            if (record(index, ordinal)) return true;
            Sleep(1);
        }
        return false;
    };
    const auto submit = [&](size_t index) {
        ID3D12CommandList* batch[] { lists[index].Get() };
        queue->ExecuteCommandLists(1, batch);
        registry.Submitted(queue, 1, batch);
        service.Submitted(queue, 1, batch);
    };
    const auto reset = [&](size_t index) {
        Hr(allocators[index]->Reset());
        Hr(lists[index]->Reset(allocators[index].Get(), nullptr));
        registry.ResetRecording(lists[index].Get());
        service.Reset(lists[index].Get());
    };
    if (scenario == BurstCase::Complete)
        Check(!record(1, 102) && !writebackInvocations, "post-copy capture does not run without a request");
    service.RequestMode101Burst(root);
    const auto output = std::filesystem::path(service.GetStatus().directory);
    const auto first = output / "frame-101-slot-0";
    Check(service.Mode101Requested() && !service.Requested(), "burst excludes ordinary F10 capture");
    if (scenario != BurstCase::WindowExpired)
    {
        Check(admit(0, 101), "first burst generation admitted");
        Check(!record(0, 102) && !record(1, 101), "duplicate open generation and duplicate source ordinal refused");
        Hr(lists[0]->Close());
        if (scenario == BurstCase::Unsubmitted)
            reset(0);
        else
        {
            Hr(queue->Wait(gate.Get(), 1));
            submit(0);
            if (scenario == BurstCase::Complete)
            {
                Check(admit(1, 102) && admit(2, 104), "adjacent and skipped ordinals use independent slots while GPU is delayed");
                for (size_t index = 1; index < lists.size(); ++index)
                {
                    Hr(lists[index]->Close());
                    submit(index);
                    Check(service.Watches(lists[index].Get()), "every in-flight generation is watched");
                }
            }
            Check(!std::filesystem::exists(first), "no ROI output while its real fence is blocked");
            Hr(gate->Signal(1)); fixture.Drain();
            Check(!std::filesystem::exists(first), "no ROI output before actual Reset");
            if (scenario == BurstCase::Replay)
            {
                submit(0);
                fixture.Drain();
            }
            reset(0);
            if (scenario == BurstCase::Complete)
            {
                Check(admit(0, 105), "same list identity can record a new slot after its actual reset");
                Hr(lists[0]->Close()); submit(0);
                Check(!service.Mode101Requested(), "bounded acquisition stops at four slots");
                fixture.Drain();
                for (size_t index = 0; index < lists.size(); ++index) reset(index);
            }
        }
    }
    for (unsigned step = 0; step < 400 && service.GetStatus().busy; ++step) Sleep(10);
    Check(!service.GetStatus().busy, "burst worker reaches terminal state after safe retirement");
    const auto readText = [](const std::filesystem::path& path) {
        std::ifstream raw(path, std::ios::binary);
        Check(bool(raw), "expected burst evidence file exists");
        return std::string(std::istreambuf_iterator<char>(raw), {});
    };
    const auto manifest = readText(output / "burst.json");
    if (scenario == BurstCase::Complete)
    {
        Check(writebackInvocations == 2, "writeback invoked once per admitted optional target, including failed writeback");
        Check(!service.GetStatus().failed && manifest.find("\"termination\":\"sample-limit\"") != std::string::npos &&
              manifest.find("\"ordinalGaps\":[{\"first\":103,\"last\":103}]") != std::string::npos, "observed source gap is explicit");
        for (const auto* name : { "frame-101-slot-0", "frame-102-slot-1", "frame-104-slot-2", "frame-105-slot-3" })
        {
            const auto sample = output / name;
            const auto metadata = readText(sample / "metadata.json");
            const bool alternate = sample.filename() == "frame-102-slot-1" || sample.filename() == "frame-104-slot-2";
            Check(metadata.find("f6.nr-mode101-roi.v1") != std::string::npos &&
                  metadata.find("\"copyRect\":[4,2,256,256]") != std::string::npos &&
                  metadata.find(alternate ? "\"previousRawRegionCaptured\":true" : "\"previousRawRegionCaptured\":false") != std::string::npos,
                  "metadata uses exact center ROI and disclaims unbound prior data");
            const auto bytes = readText(sample / "raw.raw");
            Check(readText(sample / "fresh.raw").front() == (alternate ? 100 : 60) &&
                readText(sample / "corrected.raw").front() == (alternate ? 80 : 70), "real readback preserves temporal stage differences");
            if (alternate) Check(readText(sample / "previousRaw.raw") == bytes, "bound previous raw matches the invariant raw texture");
            if (sample.filename() == "frame-102-slot-1")
            {
                const auto identity = std::to_string(reinterpret_cast<uintptr_t>(static_cast<IUnknown*>(nextFresh.Get())));
                Check(metadata.find("\"postCopyTargetCaptured\":true") != std::string::npos &&
                    metadata.find("\"name\":\"postCopyTarget\",\"resource\":" + identity) != std::string::npos &&
                    metadata.find("\"backbuffer\":" + identity + ",") != std::string::npos &&
                    metadata.find("\"scanoutCaptured\":false") != std::string::npos, "capture identifies the exact target, not scanout");
                Check(readText(sample / "postCopyTarget.raw") == readText(sample / "corrected.raw") &&
                    readText(sample / "postCopyTarget.raw") != readText(sample / "fresh.raw"),
                    "same-list ROI observes actual copy after fresh snapshot");
            }
            else Check(metadata.find("\"postCopyTargetCaptured\":false") != std::string::npos &&
                !std::filesystem::exists(sample / "postCopyTarget.raw"), "missing or rejected writeback does not publish a target");
            Check(bytes.size() == 256*256*4 && static_cast<unsigned char>(bytes.front()) == 11 + 2 + 4*4,
                "ROI store has tight real pixels at the recorded crop origin");
        }
    }
    else
    {
        Check(service.GetStatus().failed && !std::filesystem::exists(first), "rejected capture cannot publish pixels or claim success");
        if (scenario == BurstCase::WindowExpired)
            Check(manifest.find("\"termination\":\"window-expired\"") != std::string::npos &&
                  manifest.find("\"observedSamples\":[]") != std::string::npos, "window expiry reports zero observed samples");
        else
            Check(manifest.find("\"status\":\"recording-rejected\",\"directory\":null") != std::string::npos,
                "discarding or replaying a recording rejects its exact slot");
    }
    for (const auto& list : lists) Hr(list->Close());
}
void OrdinaryCapture()
{
    Fixture fixture;
    auto& service = DlssNrCurrentOutput::Capture::Instance();
    wchar_t modulePath[32768] {};
    const auto length = GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(std::size(modulePath)));
    Check(length && length < std::size(modulePath), "ordinary capture root resolved");
    service.Request(std::filesystem::path(modulePath).parent_path() / "nr-current-output-warp-fixture");
    const auto output = std::filesystem::path(service.GetStatus().directory);
    Check(service.Requested() && !service.Mode101Requested(), "ordinary F10 remains isolated");
    constexpr auto srv = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    auto raw = EvidenceTexture(fixture, 18, 8, DXGI_FORMAT_R8G8B8A8_UNORM, 4, 17, srv);
    DlssNrGpuLifetime::Registry registry;
    auto* list = fixture.list.Get();
    auto* queue = fixture.queue.Get();
    auto use = registry.Recording(fixture.device.Get(), list);
    DlssNrCurrentOutput::Metadata metadata; metadata.encoding = 2;
    Check(service.Record(list, fixture.device.Get(), raw.Get(), srv, 4, 2, 8, 4, metadata, use, queue),
        "ordinary endpoint still records its chosen subrect");
    fixture.Submit();
    ID3D12CommandList* batch[] { list };
    registry.Submitted(queue, 1, batch); service.Submitted(queue, 1, batch);
    fixture.Drain();
    Check(!std::filesystem::exists(output), "ordinary completed fence still needs generation closure");
    fixture.Reset(); registry.ResetRecording(list); service.Reset(list);
    for (unsigned step = 0; step < 400 && service.GetStatus().busy; ++step) Sleep(10);
    Check(!service.GetStatus().failed && !service.GetStatus().busy && std::filesystem::exists(output / "output.png") &&
        std::filesystem::exists(output / "metadata.json"), "ordinary single frame publishes its existing artifact types");
    const auto rawPath = output / "output.raw";
    std::ifstream bytes(rawPath, std::ios::binary);
    Check(std::filesystem::file_size(rawPath) == 8*4*4 && bytes.get() == 17 + 2 + 4*4,
        "ordinary single frame keeps exact cropped raw bytes");
    Hr(list->Close());
}
void DelayedQueue() {
    Fixture f; DlssNrGpuLifetime::Registry registry;
    auto raw=f.Texture(1,D3D12_RESOURCE_STATE_PRESENT);
    auto work=f.Texture(2,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    f.Submit(); f.Drain(); f.Reset();
    auto use=registry.Recording(f.device.Get(),f.list.Get());
    Check(DlssNrGpuLifetime::Retain(use,{raw.Get(),work.Get()}),"actual recording retains its resources");
    DlssNrGpuLifetime::Use production[2],inspector[3];unsigned pn=0,dn=0;
    for(unsigned n=0;n<3;++n)
        Check(DlssNrGpuLifetime::AcquireSlot(inspector,dn,use)>=0,"diagnostic slot belongs to the real recording");
    Check(DlssNrGpuLifetime::AcquireSlot(inspector,dn,use)<0,"full diagnostic ring skips instead of growing");
    Check(DlssNrGpuLifetime::AvailableSlots(production)==2,"diagnostic saturation leaves production capacity untouched");
    for(unsigned n=0;n<2;++n)
        Check(DlssNrGpuLifetime::AcquireSlot(production,pn,use)>=0,"production passes still acquire their independent slots");
    Check(NrPresentation::RecordCopy(f.list.Get(),raw.Get(),D3D12_RESOURCE_STATE_PRESENT,work.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS),"delayed source copy");
    ComPtr<ID3D12Fence> gate; Hr(f.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate)));
    Hr(f.queue->Wait(gate.Get(),1)); f.Submit();
    ID3D12CommandList* batch [] {f.list.Get()}; registry.Submitted(f.queue.Get(),1,batch);
    Check(!registry.CanResetRecording(f.list.Get()),"no Reset while real queue is delayed");
    Check(!use->Complete(),"CPU return is not resource completion");
    Check(DlssNrGpuLifetime::AvailableSlots(inspector)==0&&DlssNrGpuLifetime::AvailableSlots(production)==0,
          "delayed actual queue cannot free either descriptor ring");
    ComPtr<ID3D12Fence> unrelated;
    Hr(f.device->CreateFence(100,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&unrelated)));
    Check(unrelated->GetCompletedValue()==100 && !registry.CanResetRecording(f.list.Get()),"other fence grants no permission");
    Hr(gate->Signal(1)); f.Drain();
    Check(registry.CanResetRecording(f.list.Get()) && use->GpuComplete(),"real completion permits owner Reset");
    Check(!use->Complete(),"GPU completion still needs executable recording closure");
    Check(DlssNrGpuLifetime::AvailableSlots(inspector)==0,"diagnostic descriptors cannot reuse on completion alone");
    f.Reset(); registry.ResetRecording(f.list.Get());
    Check(use->Complete() && registry.Tracked()==0,"actual Reset retires completed generation");
    Check(DlssNrGpuLifetime::AvailableSlots(inspector)==3&&DlssNrGpuLifetime::AvailableSlots(production)==2,
          "actual owner completion plus Reset reopens both independent rings");
    Hr(f.list->Close());
}
}
int main() {
    try { Pixels(); EvaluateSnapshot(); SceneGainMarker(false); SceneGainMarker(true); Mode101Bundle(18,8); Mode101Bundle(528,8);
          Mode101Burst(BurstCase::Complete); Mode101Burst(BurstCase::Unsubmitted); Mode101Burst(BurstCase::Replay);
          Mode101Burst(BurstCase::WindowExpired); OrdinaryCapture(); DelayedQueue();
          std::printf("NR presentation output DX12 WARP: %u checks passed\n",checks); return 0; }
    catch (const std::exception& e) { std::fprintf(stderr,"FAIL %s\n",e.what()); return 1; }
}
