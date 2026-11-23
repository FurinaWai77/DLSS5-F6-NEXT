#pragma once

template<class Inspect>
void RunBackbufferFixture(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain1* chain,
    ID3D11RenderTargetView* originalTarget, ID3D11ShaderResourceView* originalTexture,
    ID3D11VertexShader* vertex, ID3D11PixelShader* pixel, ID3D11InputLayout* layout, Inspect inspect,
    const gimi::runtime::CaptureDiagnostics& status)
{
    constexpr unsigned extent=512, size=341, offset=extent-size;
    std::array<std::vector<std::uint8_t>,2> images;
    for (unsigned index=0;index<images.size();++index) {
        images[index].resize(size*size*4);
        std::ifstream file(index?"res/Push.png.bgra":"res/Selected.png.bgra",std::ios::binary);
        Check(bool(file.read(reinterpret_cast<char*>(images[index].data()),images[index].size())),"read independent PNG reference");
    }
    ComPtr<ID3D11Texture2D> backbuffer,staging;
    ComPtr<ID3D11RenderTargetView> writable;
    Hr(chain->GetBuffer(0,IID_PPV_ARGS(&backbuffer))); Hr(device->CreateRenderTargetView(backbuffer.Get(),nullptr,&writable));
    D3D11_TEXTURE2D_DESC desc{}; backbuffer->GetDesc(&desc);
    Check(desc.Width==extent&&desc.Height==extent,"backbuffer dimensions");
    desc.Usage=D3D11_USAGE_STAGING; desc.BindFlags=desc.MiscFlags=0; desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    Hr(device->CreateTexture2D(&desc,nullptr,&staging));
    const auto blend=[](unsigned source,unsigned alpha,unsigned background){return (source*alpha+background*(255-alpha)+127)/255;};
    ComPtr<ID3D11RenderTargetView> afterOrdinaryPresent;
    constexpr unsigned drawCount = 4;
    const auto readinessDeadline = GetTickCount64() + 10000;
    unsigned verifiedDraws = 0;
    bool sawOrdinaryPresent = false, verifiedTestPresent = false;
    for (unsigned iteration = 0; verifiedDraws < drawCount; ++iteration) {
        const bool test = verifiedDraws == 1 && !verifiedTestPresent;
        constexpr float blue[]{0,0,1,1}; context->ClearRenderTargetView(writable.Get(),blue);
        context->OMSetRenderTargets(1,&originalTarget,nullptr); context->IASetInputLayout(layout);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        context->VSSetShader(vertex,nullptr,0); context->PSSetShader(pixel,nullptr,0);
        context->PSSetShaderResources(100,1,&originalTexture); context->VSSetShaderResources(120,1,&originalTexture);
        const D3D11_VIEWPORT viewport{3,5,40,47,0,1}; context->RSSetViewports(1,&viewport);
        Hr(chain->Present(0,test?DXGI_PRESENT_TEST:0)); inspect();
        ComPtr<ID3D11RenderTargetView> target; context->OMGetRenderTargets(1,&target,nullptr);
        ComPtr<ID3D11ShaderResourceView> texture,parameter; context->PSGetShaderResources(100,1,&texture); context->VSGetShaderResources(120,1,&parameter);
        ComPtr<ID3D11VertexShader> restoredVertex; context->VSGetShader(&restoredVertex,nullptr,nullptr);
        ComPtr<ID3D11PixelShader> restoredPixel; context->PSGetShader(&restoredPixel,nullptr,nullptr);
        ComPtr<ID3D11InputLayout> restoredLayout; context->IAGetInputLayout(&restoredLayout);
        D3D11_PRIMITIVE_TOPOLOGY topology{}; context->IAGetPrimitiveTopology(&topology);
        D3D11_VIEWPORT restoredViewport{}; UINT viewCount=1; context->RSGetViewports(&viewCount,&restoredViewport);
        if (!test && !sawOrdinaryPresent) {
            afterOrdinaryPresent = target;
            sawOrdinaryPresent = true;
        }
        const bool targetMatches=test?target.Get()==originalTarget:target==afterOrdinaryPresent;
        const bool restored=targetMatches&&texture.Get()==originalTexture&&parameter.Get()==originalTexture&&
            restoredVertex.Get()==vertex&&restoredPixel.Get()==pixel&&restoredLayout.Get()==layout&&topology==D3D11_PRIMITIVE_TOPOLOGY_LINELIST&&
            viewCount==1&&!std::memcmp(&viewport,&restoredViewport,sizeof(viewport));
        if (!restored) std::printf("Present entry comparison: rt=%d texture=%d params=%d vs=%d ps=%d layout=%d topology=%d viewport=%d\n",
            targetMatches,texture.Get()==originalTexture,parameter.Get()==originalTexture,restoredVertex.Get()==vertex,
            restoredPixel.Get()==pixel,restoredLayout.Get()==layout,topology==D3D11_PRIMITIVE_TOPOLOGY_LINELIST,
            viewCount==1&&!std::memcmp(&viewport,&restoredViewport,sizeof(viewport)));
        context->CopyResource(staging.Get(),backbuffer.Get()); D3D11_MAPPED_SUBRESOURCE mapped{};
        Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        unsigned errors=0,changed=0;
        for(unsigned row=0;row<extent;++row) for(unsigned column=0;column<extent;++column) {
            const auto* actual=static_cast<const std::uint8_t*>(mapped.pData)+row*mapped.RowPitch+column*4;
            std::array<unsigned,4> wanted{0,0,255,255}; bool inside=false;
            for(unsigned index=0;index<images.size();++index) {
                const auto start=index*offset;
                if(column<start||row<start||column>=start+size||row>=start+size) continue;
                inside=true;
                const auto* texel=images[index].data()+((row-start)*size+column-start)*4;
                for(unsigned channel=0;channel<3;++channel) wanted[channel]=blend(texel[2-channel],texel[3],wanted[channel]);
                wanted[3]=texel[3];
            }
            bool matches=true;
            for(unsigned channel=0;channel<4;++channel) matches &= std::abs(int(actual[channel])-int(wanted[channel]))<=(inside?2:0);
            errors+=!matches; changed+=actual[0]!=0||actual[1]!=0||actual[2]!=255||actual[3]!=255;
        }
        context->Unmap(staging.Get(),0);
        std::printf("backbuffer iteration=%u test=%u mismatches=%u changed=%u status=%s\n",
                    iteration, unsigned(test), changed ? errors : 0, changed, status.message);
        Check(restored, "Present restored original game bindings");
        if (test) {
            Check(!changed, "DXGI_PRESENT_TEST does not draw an admitted MI overlay");
            verifiedTestPresent = true;
        } else if (changed) {
            Check(!errors && changed > 1000, "backbuffer and unaffected area match independent straight-alpha PNG reference");
            ++verifiedDraws;
        } else {
            // Package preparation runs asynchronously. Once drawing starts,
            // each ordinary Present must paint and match the reference.
            Check(!verifiedDraws, "admitted MI overlay missed an ordinary Present");
            Check(GetTickCount64() < readinessDeadline, "MI overlay did not draw before the readiness deadline");
            Sleep(15);
        }
    }
    afterOrdinaryPresent.Reset();
    writable.Reset();
    backbuffer.Reset();
    context->ClearState();
    context->Flush();
    // Resize immediately after a real MI overlay, without another Present to
    // service its packet. The fixture has released every old swapchain view.
    const auto result = chain->ResizeBuffers(0, 256, 192, DXGI_FORMAT_UNKNOWN, 0);
    std::printf("backbuffer resize hr=%08X after %u verified draws\n", static_cast<unsigned>(result), verifiedDraws);
    Hr(result);
    DXGI_SWAP_CHAIN_DESC resized{};
    Hr(chain->GetDesc(&resized));
    Check(resized.BufferDesc.Width == 256 && resized.BufferDesc.Height == 192,
          "MI native overlay releases old buffers on resize");

    Hr(chain->GetBuffer(0, IID_PPV_ARGS(&backbuffer)));
    Check(chain->ResizeBuffers(0, 320, 240, DXGI_FORMAT_UNKNOWN, 0) == DXGI_ERROR_INVALID_CALL,
          "Resize preserves the application's outstanding buffer reference");
    Hr(chain->GetDesc(&resized));
    Check(resized.BufferDesc.Width == 256 && resized.BufferDesc.Height == 192,
          "Failed resize preserves the previous dimensions");
    backbuffer.Reset();
    context->Flush();
    Hr(chain->ResizeBuffers(0, 320, 240, DXGI_FORMAT_UNKNOWN, 0));
    Hr(chain->GetDesc(&resized));
    Check(resized.BufferDesc.Width == 320 && resized.BufferDesc.Height == 240,
          "Resize can be retried after releasing the application buffer");
}
