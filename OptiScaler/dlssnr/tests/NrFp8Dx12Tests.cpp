#include <dlssnr/NrFp8Dx12.h>
#include <dlssnr/NrModelSelection.h>

#include <dxgi1_4.h>
#include <nvapi.h>
#include <atomic>
#include <cstring>
#include <fstream>
#include <iostream>

namespace
{
using Microsoft::WRL::ComPtr;
using namespace DlssNr::Fp8;
constexpr auto First = ModelTwoDouble4k, Second = ModelTwoTriple4k;
unsigned checks = 0;
uint64_t forwardedRecord = 0, forwardedBlend = 0;
bool failLaunch = false;
NVDX_ObjectHandle nextHandle = nullptr;
ComPtr<ID3D12Fence> uploadGate;
HANDLE gateQueued = nullptr;
std::atomic<unsigned> uploads = 0;
std::atomic<HRESULT> gateResult = E_FAIL;

void GateUpload(ID3D12CommandQueue* queue, bool submitted) noexcept
{
    if (submitted) SetEvent(gateQueued);
    else
    {
        ++uploads;
        gateResult = queue->Wait(uploadGate.Get(), 1);
    }
}

void Require(bool pass, const char* why)
{
    ++checks;
    if (!pass) throw std::runtime_error(why);
}

NvAPI_Status __cdecl Create(ID3D12Device*, NVDX_ObjectHandle, const char*, NVDX_ObjectHandle* out)
{
    *out = nextHandle;
    return NVAPI_OK;
}

NvAPI_Status __cdecl Launch(ID3D12GraphicsCommandList*, const NVAPI_CU_KERNEL_LAUNCH_PARAMS* kernels, NvU32 count)
{
    if (count == 1 && kernels->paramSize == 32)
    {
        const auto* bytes = static_cast<const unsigned char*>(kernels->pParams);
        std::memcpy(&forwardedRecord, bytes + 8, sizeof(forwardedRecord));
        std::memcpy(&forwardedBlend, bytes + 16, sizeof(forwardedBlend));
    }
    return failLaunch ? NVAPI_ERROR : NVAPI_OK;
}

void WriteWeights(const std::filesystem::path& root, unsigned set, uint64_t offset)
{
    const auto stem = root / "fp8" / ("fp8_set" + std::to_string(set));
    std::ofstream blob(stem.string() + ".bin", std::ios::binary);
    const std::array<char, 1024> zeros {};
    blob.write(zeros.data(), zeros.size());
    std::ofstream manifest(stem.string() + ".txt");
    manifest << "evaluation 3\nlaunch 1 name model_kernel params 32 record 8 blend 16 offset " << offset << " bytes 512\n";
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Require(argc == 2, "test needs its own temporary directory");
        const std::filesystem::path root(argv[1]);
        std::filesystem::create_directory(root / "fp8");
        WriteWeights(root, 5, 0);
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D12Device> device;
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list, other;
        ComPtr<ID3D12GraphicsCommandList1> alias;
        Require(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
                SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))) &&
                SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "WARP device");
        Require(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) &&
                SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))) &&
                SUCCEEDED(list.As(&alias)), "test list and alias");
        ComPtr<ID3D12CommandAllocator> otherAllocator;
        Require(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&otherAllocator))) &&
                SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, otherAllocator.Get(), nullptr,
                                                   IID_PPV_ARGS(&other))), "unrelated list");
        auto token = std::make_shared<DlssNrGpuLifetime::Token>();
        token->listOwner = list;
        token->generation = 1;
        const auto create = reinterpret_cast<decltype(&NvAPI_D3D12_CreateCuFunction)>(
            WrapNvapi(0xe2436e22, reinterpret_cast<void*>(&Create)));
        const auto launch = reinterpret_cast<decltype(&NvAPI_D3D12_LaunchCuKernelChain)>(
            WrapNvapi(0x24973538, reinterpret_cast<void*>(&Launch)));
        NVDX_ObjectHandle clearHandle = nullptr, kernelHandle = nullptr;
        nextHandle = reinterpret_cast<NVDX_ObjectHandle>(uintptr_t(1));
        Require(create(device.Get(), nullptr, "cc_cb_clear", &clearHandle) == NVAPI_OK, "start function tracked");
        nextHandle = reinterpret_cast<NVDX_ObjectHandle>(uintptr_t(2));
        Require(create(device.Get(), nullptr, "model_kernel", &kernelHandle) == NVAPI_OK, "weighted function tracked");
        const auto begin = [&](unsigned preset) {
            const auto preparation = RequestDx12(preset, root, device.Get());
            const auto deadline = GetTickCount64() + 5000;
            do {
                const auto report = InspectDx12(preparation);
                if (report.state == PreparationState::Ready) return BeginDx12(preparation, list.Get(), token);
                if (report.state != PreparationState::Pending) return false;
                Sleep(1);
            } while (GetTickCount64() < deadline);
            return false;
        };
        NVAPI_CU_KERNEL_LAUNCH_PARAMS clear {}, weighted {};
        clear.hFunction = clearHandle;
        const uint64_t original[4] { 11, 22, 33, 44 };
        weighted.hFunction = kernelHandle;
        weighted.pParams = original;
        weighted.paramSize = sizeof(original);

        Require(!begin(Second) && token->owners.empty(), "set 6 missing: no fallback to set 5");
        const auto missing = RequestDx12(Second, root, device.Get());
        Require(InspectDx12(missing).state == PreparationState::Failed &&
                missing == RequestDx12(Second, root, device.Get()), "failed key stays latched instead of repeating worker work");
        ComPtr<ID3D12Fence> unrelated;
        gateQueued = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        Require(gateQueued && SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&uploadGate))) &&
                SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&unrelated))), "worker gate fences");
        SetUploadTest(GateUpload);
        const auto gated = RequestDx12(First, root, device.Get());
        Require(gated && gated == RequestDx12(First, root, device.Get()), "identical request uses one job");
        Require(WaitForSingleObject(gateQueued, 5000) == WAIT_OBJECT_0 && SUCCEEDED(gateResult.load()) && uploads == 1,
                "one gated COPY queue reached by worker without blocking caller");
        Require(SUCCEEDED(unrelated->Signal(1)) && InspectDx12(gated).state == PreparationState::Pending &&
                !BeginDx12(gated, list.Get(), token) && token->owners.empty(), "unrelated fence cannot admit Evaluate");
        Require(TakeReportDx12(gated, PreparationState::Pending) && !TakeReportDx12(gated, PreparationState::Pending),
                "pending report is emitted only once per preparation");
        ReleaseDx12(device.Get());
        Require(InspectDx12(gated).state == PreparationState::Cancelled && !BeginDx12(gated, list.Get(), token),
                "cancel while the owning queue still has pending work");
        SetUploadTest(nullptr);
        Require(SUCCEEDED(uploadGate->Signal(1)), "allow cancelled worker to retire its resources");
        CloseHandle(gateQueued);
        Require(RequestDx12(First, root, device.Get()) != gated, "cancelled generation is never reused");
        Require(begin(First) && token->owners.size() == 1, "set 5 upload and true recording ownership");
        Require(launch(other.Get(), &clear, 1) == NVAPI_OK && launch(other.Get(), &weighted, 1) == NVAPI_OK &&
                forwardedRecord == 22, "unrelated list is untouched");
        Require(launch(alias.Get(), &clear, 1) == NVAPI_OK && launch(alias.Get(), &weighted, 1) == NVAPI_OK &&
                forwardedRecord != 22 && forwardedBlend - forwardedRecord == 1024 && original[1] == 22,
                "exact record and optional blend changed on the original dispatch identity");
        Require(launch(list.Get(), &clear, 0) == NVAPI_ERROR && !EndDx12(First, token, true), "empty launch rejects frame");
        Require(begin(First) && launch(list.Get(), &weighted, 1) == NVAPI_OK && forwardedRecord == 22 &&
                !EndDx12(First, token, true), "no Model A start means no FP8 receipt");
        Require(begin(First) && launch(list.Get(), &clear, 1) == NVAPI_OK && !EndDx12(First, token, true), "incomplete sequence rejects");
        NVAPI_CU_KERNEL_LAUNCH_PARAMS chain[] { clear, weighted };
        Require(begin(First) && launch(list.Get(), chain, 2) == NVAPI_ERROR && !EndDx12(First, token, true),
                "unsupported chained Model A start rejects");
        Require(begin(First) && launch(list.Get(), &clear, 1) == NVAPI_OK && launch(list.Get(), &clear, 1) == NVAPI_ERROR &&
                !EndDx12(First, token, true), "second model start rejects the whole evaluation");
        Require(begin(First) && launch(list.Get(), &clear, 1) == NVAPI_OK, "begin driver failure case");
        failLaunch = true;
        Require(launch(list.Get(), &weighted, 1) == NVAPI_ERROR && !EndDx12(First, token, true), "driver rejection is not a receipt");
        failLaunch = false;
        const auto complete = [&] {
            NVAPI_CU_KERNEL_LAUNCH_PARAMS tail {};
            return launch(list.Get(), &clear, 1) == NVAPI_OK && launch(list.Get(), &weighted, 1) == NVAPI_OK &&
                   launch(list.Get(), &tail, 1) == NVAPI_OK;
        };
        Require(begin(First) && complete() && !EndDx12(Second, token, true), "another preset cannot claim receipt");
        Require(begin(First) && complete(), "record generation test sequence");
        ++token->generation;
        Require(!EndDx12(First, token, true), "another recording generation cannot claim receipt");
        Require(begin(First) && complete() && EndDx12(First, token, true), "full set 5 receipt accepted");
        Require(launch(list.Get(), &weighted, 1) == NVAPI_OK && forwardedRecord == 22, "normal model is untouched after FP8");
        const auto otherRoot = root / "other-root";
        Require(std::filesystem::create_directories(otherRoot / "fp8"), "separate configuration root");
        WriteWeights(otherRoot, 5, 512);
        const auto otherWeights = RequestDx12(First, otherRoot, device.Get());
        Require(otherWeights && otherWeights != RequestDx12(First, root, device.Get()), "root is part of the preparation key");
        Require(!begin(Second), "missing data in default root still fails closed");
        const auto preRetry = RequestDx12(Second, root, device.Get());
        WriteWeights(root, 6, 512);
        RetryFailedDx12(device.Get());
        Require(InspectDx12(preRetry).state == PreparationState::Cancelled && begin(Second) && complete() &&
                EndDx12(Second, token, true) && token->owners.size() == 2 && forwardedBlend - forwardedRecord == 512,
                "explicit retry after adding set 6 uses its own aligned record and buffer");
        ReleaseDx12(device.Get());
        Require(token->owners.size() == 2, "dropping weight cache cannot release either recording owner");
        Require(SUCCEEDED(list->Close()) && SUCCEEDED(other->Close()), "test lists close");
        std::cout << "PASS FP8 D3D12: " << checks << " WARP and mocked NVAPI checks\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL FP8 D3D12: " << error.what() << '\n';
        return 1;
    }
}
