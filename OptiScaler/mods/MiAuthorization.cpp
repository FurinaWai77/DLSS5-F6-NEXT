#include "MiAuthorization.h"
#include "third_party/monocypher/monocypher-ed25519.h"

#include <Windows.h>
#include <bcrypt.h>
#include <ncrypt.h>
#include <wincred.h>
#include <winhttp.h>
#include <json.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <condition_variable>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <string_view>
#include <utility>

namespace mi::auth
{
namespace
{
using Json = nlohmann::json;
using Seconds = std::int64_t;
constexpr std::string_view Issuer = "https://maoniurs.site";
constexpr auto ServerHost = L"maoniurs.site";
constexpr std::string_view PackageVersion = "5.3";
constexpr std::string_view Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
constexpr Seconds GrantLifetime = 900;
constexpr size_t MaxResponse = 8192;
// Production Ed25519 JWK x exported by the maoniurs.site F6 service.
constexpr std::string_view PublicKey = "qFeNQjKJxHHYl86JtpVWy_ofHUgVs6ZtJTigm-PLbu8";
constexpr auto DeviceKeyName = L"HoYoShadeHub.F6.ModAuthorization.P256.v1";
constexpr auto LicenseCredential = L"HoYoShadeHub/F6/ModLicense/v1";
constexpr std::string_view LicenseScope = "f6:mod:all-games";
constexpr std::string_view TokenPrefix = "f6g_";
constexpr size_t TokenSize = TokenPrefix.size() + (32 * 8 + 5) / 6;
using P256Bytes = std::array<std::uint8_t, 64>;

template<size_t N> bool Decode(std::string_view text, std::array<std::uint8_t, N>& output)
{
    if (text.size() != (N * 8 + 5) / 6) return false;
    unsigned bits = 0, count = 0;
    size_t written = 0;
    for (char character : text)
    {
        const auto index = Alphabet.find(character);
        if (index == Alphabet.npos) return false;
        bits = (bits << 6) | static_cast<unsigned>(index);
        count += 6;
        if (count >= 8) output[written++] = static_cast<std::uint8_t>(bits >> (count -= 8));
    }
    return (bits & ((1u << count) - 1)) == 0;
}

template<size_t N> std::string Encode(const std::array<std::uint8_t, N>& bytes)
{
    std::string output;
    unsigned bits = 0, count = 0;
    for (auto byte : bytes)
    {
        bits = (bits << 8) | byte;
        count += 8;
        while (count >= 6) output += Alphabet[(bits >> (count -= 6)) & 63];
    }
    if (count) output += Alphabet[(bits << (6 - count)) & 63];
    return output;
}

Json DecodeJson(std::string_view text)
{
    std::string output;
    unsigned bits = 0, count = 0;
    for (char character : text)
    {
        const auto index = Alphabet.find(character);
        if (index == Alphabet.npos) return {};
        bits = (bits << 6) | static_cast<unsigned>(index);
        count += 6;
        if (count >= 8) output += static_cast<char>(bits >> (count -= 8));
    }
    if (count == 6 || (bits & ((1u << count) - 1))) return {};
    return Json::parse(output, nullptr, false);
}

std::string_view StringField(const Json& object, const char* name)
{
    if (!object.is_object()) return {};
    const auto field = object.find(name);
    if (field == object.end() || !field->is_string()) return {};
    return field->get_ref<const Json::string_t&>();
}

bool ReadSeconds(const Json& object, const char* name, Seconds& output)
{
    const auto field = object.find(name);
    if (field == object.end() || !field->is_number_integer()) return false;
    if (field->is_number_unsigned() &&
        field->get<std::uint64_t>() > static_cast<std::uint64_t>((std::numeric_limits<Seconds>::max)()))
        return false;
    output = field->get<Seconds>();
    return true;
}

std::string KeyId(std::array<std::uint8_t, 32>& key)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
    std::array<UCHAR, 32> digest{};
    const auto result = BCryptHash(algorithm, nullptr, 0, key.data(), static_cast<ULONG>(key.size()),
                                   digest.data(), static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (result < 0) return {};
    std::string id;
    for (auto byte : digest)
    {
        id += "0123456789abcdef"[byte >> 4];
        id += "0123456789abcdef"[byte & 15];
    }
    return id;
}

class DeviceKey
{
    NCRYPT_PROV_HANDLE provider = 0;
    NCRYPT_KEY_HANDLE key = 0;

public:
    DeviceKey() = default;
    DeviceKey(const DeviceKey&) = delete;
    DeviceKey& operator=(const DeviceKey&) = delete;
    ~DeviceKey()
    {
        if (key) NCryptFreeObject(key);
        if (provider) NCryptFreeObject(provider);
    }

    bool OpenOrCreate(const wchar_t* name)
    {
        if (NCryptOpenStorageProvider(&provider, MS_PLATFORM_CRYPTO_PROVIDER, 0) != ERROR_SUCCESS)
            return false;
        auto result = NCryptOpenKey(provider, &key, name, 0, NCRYPT_SILENT_FLAG);
        if (result != NTE_BAD_KEYSET) return result == ERROR_SUCCESS;

        result = NCryptCreatePersistedKey(provider, &key, NCRYPT_ECDSA_P256_ALGORITHM, name, 0, NCRYPT_SILENT_FLAG);
        if (result == ERROR_SUCCESS)
        {
            DWORD exportPolicy = 0;
            if (NCryptSetProperty(key, NCRYPT_EXPORT_POLICY_PROPERTY, reinterpret_cast<PBYTE>(&exportPolicy),
                                  sizeof(exportPolicy), 0) != ERROR_SUCCESS) return false;
            result = NCryptFinalizeKey(key, NCRYPT_SILENT_FLAG);
            if (result == ERROR_SUCCESS) return true;
            NCryptFreeObject(key);
            key = 0;
        }
        // A second process can create the same Windows user key while this one is opening it.
        return result == NTE_EXISTS && NCryptOpenKey(provider, &key, name, 0, NCRYPT_SILENT_FLAG) == ERROR_SUCCESS;
    }

    bool ExportPublic(P256Bytes& coordinates) const
    {
        struct PublicBlob
        {
            BCRYPT_ECCKEY_BLOB header;
            P256Bytes coordinates;
        } blob{};
        static_assert(sizeof(blob) == sizeof(blob.header) + sizeof(coordinates));
        DWORD written = 0;
        if (NCryptExportKey(key, 0, BCRYPT_ECCPUBLIC_BLOB, nullptr, reinterpret_cast<PBYTE>(&blob), sizeof(blob),
                            &written, NCRYPT_SILENT_FLAG) != ERROR_SUCCESS || written != sizeof(blob) ||
            blob.header.dwMagic != BCRYPT_ECDSA_PUBLIC_P256_MAGIC || blob.header.cbKey != 32) return false;
        coordinates = blob.coordinates;
        return true;
    }

    bool Sign(const std::string& challengeId, P256Bytes& signature) const
    {
        std::string proof = "F6 license proof v1\n" + challengeId;
        std::array<UCHAR, 32> digest{};
        if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                       reinterpret_cast<PUCHAR>(proof.data()), static_cast<ULONG>(proof.size()),
                       digest.data(), static_cast<ULONG>(digest.size())) < 0) return false;
        DWORD written = 0;
        return NCryptSignHash(key, nullptr, digest.data(), static_cast<DWORD>(digest.size()),
                              signature.data(), static_cast<DWORD>(signature.size()),
                              &written, NCRYPT_SILENT_FLAG) == ERROR_SUCCESS && written == signature.size();
    }
};

Seconds Verify(std::string_view jws, std::array<std::uint8_t, 32> publicKey,
               const Json& request, const std::string& challengeId, Seconds now)
{
    const auto headerEnd = jws.find('.');
    if (headerEnd == jws.npos) return 0;
    const auto payloadEnd = jws.find('.', headerEnd + 1);
    if (payloadEnd == jws.npos) return 0;
    std::array<std::uint8_t, 64> signature{};
    if (!Decode(jws.substr(payloadEnd + 1), signature) ||
        crypto_ed25519_check(signature.data(), publicKey.data(),
                             reinterpret_cast<const std::uint8_t*>(jws.data()), payloadEnd) != 0) return 0;

    const auto header = DecodeJson(jws.substr(0, headerEnd));
    const auto payload = DecodeJson(jws.substr(headerEnd + 1, payloadEnd - headerEnd - 1));
    const auto kid = KeyId(publicKey);
    if (kid.empty() || !header.is_object() || header.size() != 3 || StringField(header, "alg") != "EdDSA" ||
        StringField(header, "typ") != "f6-auth+jws" || StringField(header, "kid") != kid ||
        !payload.is_object() || StringField(payload, "iss") != Issuer || StringField(payload, "aud") != "f6-mod" ||
        StringField(payload, "scope") != LicenseScope || StringField(payload, "challengeId") != challengeId) return 0;
    P256Bytes devicePublicKey{};
    if (!Decode(StringField(payload, "devicePublicKey"), devicePublicKey)) return 0;
    for (const auto* field : {"packageVersion", "nonce", "devicePublicKey"})
        if (!payload.contains(field) || !request.contains(field) || payload.at(field) != request.at(field)) return 0;
    Seconds issued = 0, expires = 0;
    if (!ReadSeconds(payload, "issuedAt", issued) || !ReadSeconds(payload, "expiresAt", expires)) return 0;
    if (issued < now - GrantLifetime || issued > now + 30 || expires <= now ||
        expires <= issued || expires > issued + GrantLifetime) return 0;
    return expires;
}

struct InternetHandle
{
    HINTERNET value;
    ~InternetHandle() { if (value) WinHttpCloseHandle(value); }
};

struct Reply
{
    DWORD code = 0;
    Json body;
    bool oversized = false;
};

Reply Send(HINTERNET connection, const wchar_t* method, const std::wstring& path,
           const std::wstring& authorization, const Json* json = nullptr)
{
    const InternetHandle request {WinHttpOpenRequest(connection, method, path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!request.value || !WinHttpSetOption(request.value, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)))
        return {};
    auto body = json ? json->dump() : std::string{};
    auto size = static_cast<DWORD>(body.size());
    if (!WinHttpSendRequest(request.value, authorization.c_str(), static_cast<DWORD>(authorization.size()),
                             body.data(), size, size, 0) || !WinHttpReceiveResponse(request.value, nullptr)) return {};
    Reply reply;
    DWORD codeSize = sizeof(reply.code);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                             &reply.code, &codeSize, WINHTTP_NO_HEADER_INDEX)) return {};
    if (reply.code != 200 && reply.code != 409) return reply;
    std::string response;
    std::array<char, 4096> buffer{};
    DWORD read = 0;
    do
    {
        if (!WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) return {};
        if (response.size() + read > MaxResponse)
        {
            reply.oversized = true;
            return reply;
        }
        response.append(buffer.data(), read);
    } while (read != 0);
    reply.body = Json::parse(response, nullptr, false);
    return reply;
}

bool ValidToken(std::string_view token)
{
    std::array<std::uint8_t, 32> bytes{};
    const bool valid = token.starts_with(TokenPrefix) && Decode(token.substr(TokenPrefix.size()), bytes);
    SecureZeroMemory(bytes.data(), bytes.size());
    return valid;
}

struct Secret
{
    std::array<char, TokenSize> value{};
    ~Secret() { SecureZeroMemory(value.data(), value.size()); }
};

struct SecretHeaders
{
    std::wstring value;
    explicit SecretHeaders(const Secret& secret)
    {
        value.reserve(128);
        value = L"Content-Type: application/json\r\nAuthorization: Bearer ";
        value.append(secret.value.begin(), secret.value.end());
        value += L"\r\n";
    }
    ~SecretHeaders() { SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t)); }
};

bool SaveKey(Secret& secret, const wchar_t* target)
{
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(target);
    credential.UserName = const_cast<LPWSTR>(L"F6");
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(secret.value.data());
    credential.CredentialBlobSize = static_cast<DWORD>(secret.value.size());
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&credential, 0) != FALSE;
}

Status LoadKey(Secret& secret, const wchar_t* target)
{
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &credential))
        return GetLastError() == ERROR_NOT_FOUND ? Status::Idle : Status::StorageError;
    const auto* bytes = reinterpret_cast<const char*>(credential->CredentialBlob);
    const bool valid = bytes && credential->CredentialBlobSize == TokenSize && ValidToken({bytes, TokenSize});
    if (valid) std::copy_n(bytes, TokenSize, secret.value.begin());
    if (bytes) SecureZeroMemory(credential->CredentialBlob, credential->CredentialBlobSize);
    CredFree(credential);
    return valid ? Status::Pending : Status::InvalidInput;
}

std::atomic<Status> state {Status::Idle};
std::atomic<ULONGLONG> deadline {0};

Status HttpFailure(const Reply& reply)
{
    if (reply.oversized) return Status::InvalidResponse;
    if (reply.code == 401 || reply.code == 403) return Status::Denied;
    if (reply.code == 409 && StringField(reply.body, "error") == "device_mismatch")
        return Status::DeviceMismatch;
    if (reply.code == 0 || reply.code == 410 || reply.code == 429 || reply.code >= 500) return Status::NetworkError;
    return Status::InvalidResponse;
}

struct GrantResult
{
    Status status;
    ULONGLONG deadline = 0;
};

GrantResult Authorize(const Secret& secret)
{
    DeviceKey device;
    P256Bytes coordinates{};
    if (!device.OpenOrCreate(DeviceKeyName) || !device.ExportPublic(coordinates)) return {Status::DeviceUnavailable};

    std::array<std::uint8_t, 32> publicKey{}, nonce{};
    if (!Decode(PublicKey, publicKey)) return {Status::Unavailable};
    if (BCryptGenRandom(nullptr, nonce.data(), static_cast<ULONG>(nonce.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        return {Status::NetworkError};
    const InternetHandle session {WinHttpOpen(L"F6Mod/5.3", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 3000, 3000, 3000, 5000)) return {Status::NetworkError};
    const InternetHandle connection {WinHttpConnect(session.value, ServerHost, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) return {Status::NetworkError};
    const SecretHeaders headers(secret);
    const Json request = {{"packageVersion", PackageVersion},
                          {"nonce", Encode(nonce)}, {"devicePublicKey", Encode(coordinates)}};
    const auto challenge = Send(connection.value, L"POST", L"/api/f6/authorize/license/challenge", headers.value, &request);
    if (challenge.oversized || challenge.code != 200) return {HttpFailure(challenge)};
    if (!challenge.body.is_object()) return {Status::InvalidResponse};
    const std::string id(StringField(challenge.body, "challengeId"));
    std::array<std::uint8_t, 24> challengeBytes{};
    if (!Decode(id, challengeBytes)) return {Status::InvalidResponse};
    P256Bytes signature{};
    if (!device.Sign(id, signature)) return {Status::DeviceUnavailable};
    const Json claimBody = {{"challengeId", id}, {"deviceSignature", Encode(signature)}};
    const auto claim = Send(connection.value, L"POST", L"/api/f6/authorize/license/claim", headers.value, &claimBody);
    if (claim.oversized || claim.code != 200) return {HttpFailure(claim)};
    if (StringField(claim.body, "status") != "active") return {Status::InvalidResponse};

    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const auto expires = Verify(StringField(claim.body, "credential"), publicKey, request, id, now);
    if (!expires) return {Status::InvalidResponse};
    return {Status::Active, GetTickCount64() + static_cast<ULONGLONG>(expires - now) * 1000};
}

GrantResult TryAuthorize(const Secret& secret) noexcept
{
    try { return Authorize(secret); }
    catch (...) { return {Status::InvalidResponse}; }
}

struct Attempt
{
    std::uint64_t generation = 0;
    std::shared_ptr<Secret> entered;
};

class GrantWorker
{
    GrantResult (*authorize)(const Secret&) noexcept;
    bool (*store)(Secret&, const wchar_t*);
    Status (*load)(Secret&, const wchar_t*);
    std::mutex mutex;
    std::condition_variable wake;
    Attempt next;
    std::uint64_t generation = 0;
    bool running = false;

    struct Start { GrantWorker* worker; HMODULE module; };

    static DWORD WINAPI Run(void* opaque) noexcept
    {
        const auto start = *static_cast<Start*>(opaque);
        delete static_cast<Start*>(opaque);
        start.worker->Loop();
        FreeLibraryAndExitThread(start.module, 0);
    }

    void Loop() noexcept
    {
        std::unique_lock lock(mutex);
        while (next.generation != 0)
        {
            auto attempt = std::exchange(next, {});
            Secret restored;
            bool save = bool(attempt.entered);
            auto& secret = save ? *attempt.entered : restored;
            lock.unlock();
            const auto initial = save ? Status::Pending : load(restored, LicenseCredential);
            lock.lock();
            if (attempt.generation != generation) continue;
            if (initial != Status::Pending)
            {
                Publish({initial});
                continue;
            }
            unsigned consecutiveFailures = 0;
            while (attempt.generation == generation)
            {
                lock.unlock();
                const auto grant = authorize(secret);
                lock.lock();
                if (attempt.generation != generation) break;
                if (grant.status == Status::Active)
                {
                    if (grant.deadline <= GetTickCount64())
                    {
                        Publish({Status::Expired});
                        break;
                    }
                    if (save && !store(secret, LicenseCredential))
                    {
                        Publish({Status::StorageError});
                        break;
                    }
                    save = false;
                    consecutiveFailures = 0;
                    Publish(grant);
                    const auto now = GetTickCount64();
                    constexpr ULONGLONG renewAheadMs = 120000;
                    const auto delay = grant.deadline > now + renewAheadMs ? grant.deadline - now - renewAheadMs : 1000;
                    wake.wait_for(lock, std::chrono::milliseconds(delay), [&] { return attempt.generation != generation; });
                }
                else if (grant.status == Status::NetworkError && !save && ++consecutiveFailures <= 4)
                {
                    if (!Authorized()) Publish({Status::Retrying});
                    wake.wait_for(lock, std::chrono::seconds(30), [&] { return attempt.generation != generation; });
                }
                else
                {
                    Publish(grant);
                    break;
                }
            }
        }
        running = false;
    }

    static void Publish(GrantResult grant) noexcept
    {
        deadline.store(grant.deadline, std::memory_order_release);
        state.store(grant.status, std::memory_order_release);
    }

public:
    GrantWorker(decltype(authorize) authorizeGrant = TryAuthorize, decltype(store) storeKey = SaveKey,
                decltype(load) loadKey = LoadKey) : authorize(authorizeGrant), store(storeKey), load(loadKey) {}

    void Submit(const char* token, bool restore)
    {
        std::unique_lock lock(mutex);
        const auto status = Read();
        if (restore ? status != Status::Idle : (status == Status::Pending || status == Status::Active)) return;
        std::shared_ptr<Secret> secret;
        if (!restore)
        {
            if (!token || !ValidToken(token))
            {
                if (status != Status::Retrying) Publish({Status::InvalidInput});
                return;
            }
            secret = std::make_shared<Secret>();
            std::copy_n(token, secret->value.size(), secret->value.begin());
        }
        next = {++generation, std::move(secret)};
        Publish({Status::Pending});
        if (!running)
        {
            auto start = std::unique_ptr<Start>(new (std::nothrow) Start{this, nullptr});
            if (!start || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                              reinterpret_cast<LPCWSTR>(&Run), &start->module))
            {
                next = {};
                Publish({Status::Unavailable});
                return;
            }
            const auto module = start->module;
            auto* argument = start.release();
            const auto worker = CreateThread(nullptr, 0, Run, argument, 0, nullptr);
            if (!worker)
            {
                delete argument;
                FreeLibrary(module);
                next = {};
                Publish({Status::Unavailable});
                return;
            }
            CloseHandle(worker);
            running = true;
        }
        lock.unlock();
        wake.notify_one();
    }
};

void Submit(const char* token, bool restore) noexcept
{
    try
    {
        static auto* worker = new GrantWorker;
        worker->Submit(token, restore);
    }
    catch (...) {}
}
}

bool Authorized() noexcept
{
    const auto expires = deadline.load(std::memory_order_acquire);
    return expires != 0 && GetTickCount64() < expires;
}

Status Read() noexcept
{
    const auto status = state.load(std::memory_order_acquire);
    return status == Status::Active && !Authorized() ? Status::Expired : status;
}

void Restore() noexcept
{
    Submit(nullptr, true);
}

void Request(const char* tokenText) noexcept
{
    Submit(tokenText, false);
}
}
