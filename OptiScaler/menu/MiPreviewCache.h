#pragma once

#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

// Cross-backend (DX11 / DX12 / DX11-w-DX12 / Vulkan) asynchronous MOD preview discovery
// and thumbnail GPU cache built on ImGui 1.92's ImTextureData / RegisterUserTexture API.
namespace MiPreviewCache
{
struct LookupResult
{
    enum class State : uint8_t { Loading, Ready, None };
    State state = State::Loading;
    ImTextureRef texture {};
    int width = 0;
    int height = 0;
    std::string sourceFilename;
};

namespace detail
{
namespace fs = std::filesystem;

inline std::wstring ToLowerW(std::wstring_view in)
{
    std::wstring out;
    out.reserve(in.size());
    for (wchar_t ch : in)
        out.push_back(static_cast<wchar_t>(::towlower(ch)));
    return out;
}

inline bool ContainsAny(std::wstring_view haystack, std::initializer_list<std::wstring_view> needles)
{
    for (const auto needle : needles)
        if (!needle.empty() && haystack.find(needle) != std::wstring_view::npos)
            return true;
    return false;
}

inline bool IsSupportedImageExt(std::wstring_view extLower)
{
    return extLower == L".png" || extLower == L".jpg" || extLower == L".jpeg" ||
           extLower == L".webp" || extLower == L".bmp" || extLower == L".gif";
}

inline int ScorePreviewCandidate(const fs::path& file, const std::wstring& modDirLower, bool inRoot, bool inPreviewSubdir)
{
    const std::wstring ext = ToLowerW(file.extension().wstring());
    if (!IsSupportedImageExt(ext))
        return -10000;

    std::error_code ec;
    const auto bytes = fs::file_size(file, ec);
    if (ec || bytes < 2048 || bytes > 32ull * 1024ull * 1024ull)
        return -10000;

    const std::wstring stem = ToLowerW(file.stem().wstring());
    const std::wstring filename = ToLowerW(file.filename().wstring());
    int score = 0;

    if (inRoot) score += 60;
    if (inPreviewSubdir) score += 90;

    if (ContainsAny(stem, { L"preview", L"cover", L"thumb", L"showcase", L"poster", L"banner", L"icon",
                            L"\x9884\x89c8", L"\x5c01\x9762", L"\x6548\x679c\x56fe", L"\x5c55\x793a", L"\x7f29\x7565" }))
        score += 220;

    if (!modDirLower.empty() && modDirLower.size() >= 2 && stem.find(modDirLower) != std::wstring::npos)
        score += 65;

    if (ext == L".jpg" || ext == L".jpeg" || ext == L".webp")
        score += 35;

    // Penalize raw 3D model texture maps so we avoid showing normal/lightmap/diffuse UVs as MOD covers.
    if (ContainsAny(stem, { L"diffuse", L"lightmap", L"normalmap", L"normal_map", L"shadowramp", L"metalmap",
                            L"materialmap", L"texcoord", L"alphamask", L"facehead", L"bodydiffuse", L"hairdiffuse",
                            L"dressdiffuse" }) ||
        ContainsAny(filename, { L"_d.", L"_n.", L"_l.", L"_m.", L"diffuse.", L"lightmap.", L"normalmap." }))
        score -= 220;

    // Mild preference for typical screenshot sizes (30 KB .. 10 MB)
    if (bytes >= 30ull * 1024ull && bytes <= 10ull * 1024ull * 1024ull)
        score += 20;

    return score;
}

inline fs::path FindBestPreviewImage(const std::string& selectionIni)
{
    if (selectionIni.empty())
        return {};

    // Selection may list multiple paths separated by '|'; inspect the first entry.
    const auto sep = selectionIni.find('|');
    const std::string first = sep == std::string::npos ? selectionIni : selectionIni.substr(0, sep);
    if (first.empty())
        return {};

    // Convert UTF-8 path to wide string safely on Windows.
    const int needed = MultiByteToWideChar(CP_UTF8, 0, first.data(), static_cast<int>(first.size()), nullptr, 0);
    if (needed <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, first.data(), static_cast<int>(first.size()), wide.data(), needed);

    std::error_code ec;
    fs::path root(wide);
    if (!fs::exists(root, ec))
        return {};
    if (fs::is_regular_file(root, ec))
        root = root.parent_path();
    if (!fs::is_directory(root, ec))
        return {};

    const std::wstring modDirLower = ToLowerW(root.filename().wstring());
    fs::path bestPath;
    int bestScore = -40; // Reject obvious raw texture maps when no actual preview exists.
    unsigned scanned = 0;
    constexpr unsigned kMaxEntries = 140;

    auto scanDir = [&](const fs::path& dir, bool inRoot, bool inPreviewSubdir, std::vector<fs::path>* subdirs) {
        std::error_code itEc;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, itEc), end;
             !itEc && it != end && scanned < kMaxEntries; it.increment(itEc))
        {
            ++scanned;
            std::error_code stEc;
            const auto status = it->symlink_status(stEc);
            if (stEc) continue;
            if (fs::is_regular_file(status))
            {
                const int score = ScorePreviewCandidate(it->path(), modDirLower, inRoot, inPreviewSubdir);
                if (score > bestScore)
                {
                    bestScore = score;
                    bestPath = it->path();
                }
            }
            else if (subdirs && fs::is_directory(status))
            {
                subdirs->push_back(it->path());
            }
        }
    };

    std::vector<fs::path> subdirs;
    scanDir(root, true, false, &subdirs);

    // Prioritize likely preview folders first when scanning depth-1 subdirectories.
    auto isPreviewFolder = [](const fs::path& p) {
        const std::wstring n = ToLowerW(p.filename().wstring());
        return ContainsAny(n, { L"preview", L"image", L"screenshot", L"img", L"pic", L"cover",
                                L"\x9884\x89c8", L"\x56fe\x7247", L"\x6548\x679c\x56fe", L"\x5c01\x9762" });
    };
    std::stable_partition(subdirs.begin(), subdirs.end(), isPreviewFolder);

    for (const auto& sub : subdirs)
    {
        if (scanned >= kMaxEntries) break;
        scanDir(sub, false, isPreviewFolder(sub), nullptr);
    }

    return bestPath;
}

struct DecodedImage
{
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    std::string filename;
};

inline bool DecodeThumbnailWic(const fs::path& imagePath, DecodedImage& out, uint32_t maxDim = 320u)
{
    using Microsoft::WRL::ComPtr;
    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(comInit) && comInit != RPC_E_CHANGED_MODE)
        return false;
    struct ComGuard { HRESULT hr; ~ComGuard() { if (SUCCEEDED(hr)) CoUninitialize(); } } guard{ comInit };

    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(imagePath.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)))
        return false;

    UINT srcW = 0, srcH = 0;
    if (FAILED(frame->GetSize(&srcW, &srcH)) || srcW == 0 || srcH == 0 || srcW > 16384 || srcH > 16384)
        return false;

    UINT dstW = srcW, dstH = srcH;
    if (srcW > maxDim || srcH > maxDim)
    {
        if (srcW >= srcH)
        {
            dstW = maxDim;
            dstH = (std::max)(1u, static_cast<UINT>((static_cast<uint64_t>(srcH) * maxDim + srcW / 2) / srcW));
        }
        else
        {
            dstH = maxDim;
            dstW = (std::max)(1u, static_cast<UINT>((static_cast<uint64_t>(srcW) * maxDim + srcH / 2) / srcH));
        }
    }

    ComPtr<IWICBitmapSource> source = frame;
    if (dstW != srcW || dstH != srcH)
    {
        ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(frame.Get(), dstW, dstH, WICBitmapInterpolationModeFant)))
            source = scaler;
        else
        {
            dstW = srcW;
            dstH = srcH;
        }
    }

    const uint64_t byteCount = static_cast<uint64_t>(dstW) * dstH * 4ull;
    if (byteCount == 0 || byteCount > 4ull * 1024ull * 1024ull)
        return false;

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppRGBA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
        return false;

    out.rgba.resize(static_cast<size_t>(byteCount));
    if (FAILED(converter->CopyPixels(nullptr, dstW * 4u, static_cast<UINT>(byteCount), out.rgba.data())))
    {
        out.rgba.clear();
        return false;
    }

    out.width = static_cast<int>(dstW);
    out.height = static_cast<int>(dstH);

    // UTF-8 filename for tooltip display
    const std::wstring fname = imagePath.filename().wstring();
    const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, fname.data(), static_cast<int>(fname.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Len > 0)
    {
        out.filename.resize(static_cast<size_t>(utf8Len));
        WideCharToMultiByte(CP_UTF8, 0, fname.data(), static_cast<int>(fname.size()), out.filename.data(), utf8Len, nullptr, nullptr);
    }
    return true;
}

class Cache
{
public:
    static constexpr size_t kMaxLiveTextures = 40;
    static constexpr unsigned kMaxUploadsPerFrame = 2;

    LookupResult Query(const std::string& key)
    {
        if (key.empty())
            return { LookupResult::State::None };

        ImGuiContext* ctx = ImGui::GetCurrentContext();
        if (!ctx)
            return { LookupResult::State::None };

        const bool hasBackendTextures = (ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures) != 0;
        if (!hasBackendTextures)
            return { LookupResult::State::None };

        if (ownerCtx_ != ctx)
            ResetForNewContext(ctx);

        const int frame = ImGui::GetFrameCount();
        if (lastMaintenanceFrame_ != frame)
        {
            lastMaintenanceFrame_ = frame;
            uploadsThisFrame_ = 0;
            ReapRetiredTextures();
        }

        auto& entry = entries_[key];
        entry.lastUsedFrame = frame;

        // 1. Start async discovery/decode once per key.
        if (entry.phase == EntryPhase::Idle)
        {
            entry.phase = EntryPhase::Pending;
            entry.job = std::make_shared<AsyncJob>();
            entry.job->key = key;
            struct Context { std::shared_ptr<AsyncJob> job; };
            auto* jobCtx = new Context{ entry.job };
            if (!TrySubmitThreadpoolCallback(
                    [](PTP_CALLBACK_INSTANCE, void* raw) noexcept {
                        const std::unique_ptr<Context> holder(static_cast<Context*>(raw));
                        auto& job = *holder->job;
                        try
                        {
                            const fs::path img = FindBestPreviewImage(job.key);
                            if (!img.empty())
                                job.ok = DecodeThumbnailWic(img, job.decoded);
                        }
                        catch (...)
                        {
                            job.ok = false;
                        }
                        job.done.store(true, std::memory_order_release);
                    },
                    jobCtx, nullptr))
            {
                delete jobCtx;
                entry.phase = EntryPhase::Missing;
                entry.job.reset();
            }
        }

        // 2. Consume completed async decode on UI thread (throttled per frame to keep 0 hitch).
        if (entry.phase == EntryPhase::Pending && entry.job && entry.job->done.load(std::memory_order_acquire))
        {
            if (!entry.job->ok || entry.job->decoded.rgba.empty())
            {
                entry.phase = EntryPhase::Missing;
                entry.job.reset();
            }
            else if (uploadsThisFrame_ < kMaxUploadsPerFrame)
            {
                EvictIfNeeded(frame);
                auto* tex = new ImTextureData();
                tex->Create(ImTextureFormat_RGBA32, entry.job->decoded.width, entry.job->decoded.height);
                std::memcpy(tex->GetPixels(), entry.job->decoded.rgba.data(), entry.job->decoded.rgba.size());
                tex->UseColors = true;
                tex->RefCount = 1;
                tex->SetStatus(ImTextureStatus_WantCreate);
                ImGui::RegisterUserTexture(tex);

                entry.texture = tex;
                entry.width = entry.job->decoded.width;
                entry.height = entry.job->decoded.height;
                entry.filename = std::move(entry.job->decoded.filename);
                entry.phase = EntryPhase::Uploaded;
                entry.job.reset();
                ++uploadsThisFrame_;
                ++liveTextureCount_;
            }
        }

        // 3. Free CPU staging pixels once GPU backend confirms upload complete.
        if (entry.phase == EntryPhase::Uploaded && entry.texture != nullptr)
        {
            if (entry.texture->Status == ImTextureStatus_OK)
            {
                if (entry.texture->Pixels != nullptr)
                    entry.texture->DestroyPixels();
                return { LookupResult::State::Ready, entry.texture->GetTexRef(), entry.width, entry.height, entry.filename };
            }
            if (entry.texture->Status == ImTextureStatus_WantCreate)
                return { LookupResult::State::Loading, {}, entry.width, entry.height, entry.filename };
            // Unexpected backend failure / destruction -> fall back gracefully.
            return { LookupResult::State::None };
        }

        if (entry.phase == EntryPhase::Missing)
            return { LookupResult::State::None };

        return { LookupResult::State::Loading };
    }

    void Clear()
    {
        for (auto& [k, e] : entries_)
        {
            if (e.texture != nullptr)
                QueueRetire(e.texture);
            e.texture = nullptr;
        }
        entries_.clear();
        liveTextureCount_ = 0;
    }

private:
    enum class EntryPhase : uint8_t { Idle, Pending, Uploaded, Missing };

    struct AsyncJob
    {
        std::string key;
        DecodedImage decoded;
        bool ok = false;
        std::atomic<bool> done = false;
    };

    struct Entry
    {
        EntryPhase phase = EntryPhase::Idle;
        std::shared_ptr<AsyncJob> job;
        ImTextureData* texture = nullptr;
        int width = 0;
        int height = 0;
        int lastUsedFrame = 0;
        std::string filename;
    };

    void ResetForNewContext(ImGuiContext* nextCtx)
    {
        // Prior ImGui context's renderer shutdown already freed GPU handles; release CPU wrappers only.
        for (auto& [k, e] : entries_)
            delete e.texture;
        for (ImTextureData* tex : retiring_)
            delete tex;
        entries_.clear();
        retiring_.clear();
        liveTextureCount_ = 0;
        ownerCtx_ = nextCtx;
        lastMaintenanceFrame_ = -1;
        uploadsThisFrame_ = 0;
    }

    void QueueRetire(ImTextureData* tex)
    {
        if (!tex) return;
        tex->SetStatus(ImTextureStatus_WantDestroy);
        tex->UnusedFrames = 0;
        retiring_.push_back(tex);
    }

    void ReapRetiredTextures()
    {
        for (auto it = retiring_.begin(); it != retiring_.end();)
        {
            ImTextureData* tex = *it;
            if (tex->Status == ImTextureStatus_Destroyed)
            {
                ImGui::UnregisterUserTexture(tex);
                delete tex;
                it = retiring_.erase(it);
            }
            else
            {
                tex->UnusedFrames++;
                ++it;
            }
        }
    }

    void EvictIfNeeded(int currentFrame)
    {
        while (liveTextureCount_ >= kMaxLiveTextures)
        {
            auto victim = entries_.end();
            for (auto it = entries_.begin(); it != entries_.end(); ++it)
            {
                if (it->second.phase != EntryPhase::Uploaded || it->second.texture == nullptr)
                    continue;
                if (it->second.lastUsedFrame == currentFrame)
                    continue;
                if (victim == entries_.end() || it->second.lastUsedFrame < victim->second.lastUsedFrame)
                    victim = it;
            }
            if (victim == entries_.end())
                break;
            QueueRetire(victim->second.texture);
            victim->second.texture = nullptr;
            victim->second.phase = EntryPhase::Idle;
            if (liveTextureCount_ > 0) --liveTextureCount_;
        }
    }

    ImGuiContext* ownerCtx_ = nullptr;
    int lastMaintenanceFrame_ = -1;
    unsigned uploadsThisFrame_ = 0;
    size_t liveTextureCount_ = 0;
    std::unordered_map<std::string, Entry> entries_;
    std::vector<ImTextureData*> retiring_;
};

inline Cache& Instance()
{
    static Cache cache;
    return cache;
}
} // namespace detail

inline LookupResult Get(const std::string& selectionIni)
{
    return detail::Instance().Query(selectionIni);
}

inline void Clear()
{
    detail::Instance().Clear();
}
} // namespace MiPreviewCache
