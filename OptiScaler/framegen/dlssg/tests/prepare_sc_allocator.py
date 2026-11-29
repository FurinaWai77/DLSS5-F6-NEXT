from pathlib import Path

root = Path(__file__).resolve().parents[4]
provider = root / 'OptiScaler/framegen/dlssg'
header = (provider / 'DLSSG_Dx12.h').read_text(encoding='utf-8-sig')
source = (provider / 'DLSSG_Dx12.cpp').read_text(encoding='utf-8-sig')
members = header[header.index('    struct SCWork'):header.index('    // Admission is under the existing Inputs guard')]
body = source[source.index('bool DLSSG_Dx12::HasSCWork()'):source.index('bool DLSSG_Dx12::Present()')]
capture = '''    Microsoft::WRL::ComPtr<IDXGISwapChain3> swapchain;
    if (FAILED(_swapChain->QueryInterface(IID_PPV_ARGS(&swapchain))) ||
        FAILED(swapchain->GetBuffer(swapchain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&work.backbuffer))))'''
signal = 'work.queue->Signal(work.fence.Get(), _scAllocatorFenceValues[index])'
if body.count(capture) != 1 or body.count(signal) != 1:
    raise SystemExit('cannot bind the two SC fixture seams')
body = body.replace(capture, '    if (!CaptureTestBackbuffer(work.backbuffer))')
body = body.replace(signal, '(failSignal ? E_FAIL : ' + signal + ')')
out = root / 'build/common-core-tests'
out.mkdir(parents=True, exist_ok=True)
(out / 'FgScAllocatorMembers.inl').write_text(members, encoding='utf-8')
(out / 'FgScAllocatorProduction.inl').write_text(body, encoding='utf-8')
