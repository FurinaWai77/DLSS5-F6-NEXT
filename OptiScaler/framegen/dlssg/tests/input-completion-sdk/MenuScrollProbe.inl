// Included only by the standalone real SDK host.
enum class MenuMotion { None, Off, Zero, Exact, Flow };

struct MenuPattern {
    static constexpr int Left=48, Step=24, Frames=42;
    static constexpr int InkY=201, TrackY=197, TrackHeight=26;
    static constexpr int Phase(int frame) {return (frame-1)%19;}
    static constexpr int Position(int frame) {return Left+Step*Phase(frame);}
    static constexpr bool Jump(int frame) {return Phase(frame)==0;}
    static constexpr int Strokes[]{0,11,30,49,76,87,119,149,170,197};
    static constexpr int Widths[]{4,7,4,9,3,6,4,9,6,3};
};

struct MenuDisplayProbe {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<ID3D11Texture2D> strip;
    RECT bounds{};
    POINT origin{};
    unsigned accepted=0, source=0, midpoint=0, other=0, skippedDesktopFrames=0;

    explicit MenuDisplayProbe(HWND window) {
        const auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONULL);
        ComPtr<IDXGIFactory1> factory;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;
        for(UINT i=0;;++i) {
            ComPtr<IDXGIAdapter1> adapter;
            if(factory->EnumAdapters1(i,&adapter)!=S_OK) break;
            for(UINT j=0;;++j) {
                ComPtr<IDXGIOutput> output;
                if(adapter->EnumOutputs(j,&output)!=S_OK) break;
                DXGI_OUTPUT_DESC desc{};
                if(FAILED(output->GetDesc(&desc)) || desc.Monitor!=monitor ||
                   desc.Rotation!=DXGI_MODE_ROTATION_IDENTITY) continue;
                bounds=desc.DesktopCoordinates;
                if(!ClientToScreen(window,&origin)) return;
                origin.x-=bounds.left;origin.y-=bounds.top;
                ComPtr<IDXGIOutput1> source;
                if(FAILED(output.As(&source)) || FAILED(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,
                    nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context))) return;
                const auto hr=source->DuplicateOutput(device.Get(),&duplication);
                std::printf("MENU_CAPTURE duplicate=%08lx origin=%ld,%ld\n",static_cast<unsigned long>(hr),origin.x,origin.y);
                return;
            }
        }
    }

    void Poll(unsigned milliseconds, UINT width) {
        if(!duplication || origin.x<0 || origin.y<0 || origin.x+long(width)>bounds.right-bounds.left ||
           origin.y+MenuPattern::InkY>=bounds.bottom-bounds.top) return;
        const auto deadline=GetTickCount64()+milliseconds;
        do {
            const auto now=GetTickCount64();
            if(now>=deadline) break;
            DXGI_OUTDUPL_FRAME_INFO frame{};
            ComPtr<IDXGIResource> capture;
            const auto hr=duplication->AcquireNextFrame(static_cast<UINT>(deadline-now),&frame,&capture);
            if(hr!=S_OK) break;
            if(frame.LastPresentTime.QuadPart) {
                if(frame.AccumulatedFrames>1) skippedDesktopFrames+=frame.AccumulatedFrames-1;
                ComPtr<ID3D11Texture2D> tex;
                if(SUCCEEDED(capture.As(&tex))) {
                    if(!strip) {
                        D3D11_TEXTURE2D_DESC d{};tex->GetDesc(&d);
                        d.Width=width;d.Height=d.MipLevels=d.ArraySize=1;d.Usage=D3D11_USAGE_STAGING;
                        d.BindFlags=d.MiscFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
                        device->CreateTexture2D(&d,nullptr,&strip);
                    }
                    if(strip) {
                        // Only map one synthetic test scanline. No image is saved.
                        const auto x=static_cast<UINT>(origin.x),y=static_cast<UINT>(origin.y+MenuPattern::InkY);
                        const D3D11_BOX box{x,y,0,x+width,y+1,1};
                        context->CopySubresourceRegion(strip.Get(),0,0,0,0,tex.Get(),0,&box);
                        D3D11_MAPPED_SUBRESOURCE map{};
                        if(SUCCEEDED(context->Map(strip.Get(),0,D3D11_MAP_READ,0,&map))) {
                            Score(static_cast<const uint32_t*>(map.pData),width,frame.LastPresentTime.QuadPart);
                            context->Unmap(strip.Get(),0);
                        }
                    }
                }
            }
            capture.Reset();duplication->ReleaseFrame();
        } while(true);
    }

    void Score(const uint32_t* pixels, UINT width, LONGLONG qpc) {
        // Verify both static magenta window sentinels before reading the glyph ROI.
        const auto sentinel=[](uint32_t p) {return (p&0xff)>160 && ((p>>8)&0xff)<120 && ((p>>16)&0xff)>160;};
        if(!sentinel(pixels[10]) || !sentinel(pixels[width-12])) return;
        const auto ink=[](uint32_t p) {return ((p>>8)&255)>=128;};
        unsigned count=0;
        for(UINT x=30;x<width-30;++x) count+=ink(pixels[x]);
        int bestOffset=-1,best=INT_MAX;
        for(int x=MenuPattern::Left-4;x<=MenuPattern::Position(19)+4;++x) {
            unsigned overlap=0,expected=0;
            for(size_t k=0;k<std::size(MenuPattern::Strokes);++k) {
                expected+=MenuPattern::Widths[k];
                for(int p=0;p<MenuPattern::Widths[k];++p) overlap+=ink(pixels[x+MenuPattern::Strokes[k]+p]);
            }
            const int error=static_cast<int>(count+expected-2*overlap);
            if(error<best) {best=error;bestOffset=x;}
        }
        const int phase=(bestOffset-MenuPattern::Left)%MenuPattern::Step;
        const char* kind="other";
        if(best<=23 && phase==0) {++source;kind="source-grid";}
        else if(best<=23 && phase>=9 && phase<=15) {++midpoint;kind="midpoint-grid";}
        else ++other;
        ++accepted;
        std::printf("MENU_PIXEL qpc=%lld offset=%d xor=%d ink=%u class=%s\n",qpc,bestOffset,best,count,kind);
    }
};
