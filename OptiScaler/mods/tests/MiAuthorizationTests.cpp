#include "../MiAuthorization.cpp"

#include <fstream>
#include <iostream>

namespace
{
std::atomic<unsigned> mockAttempts {0};
std::atomic<unsigned> storedToken {0};
std::atomic_bool releaseOld {false};

mi::auth::GrantResult MockAuthorize(const mi::auth::Secret& secret) noexcept
{
    using namespace mi::auth;
    ++mockAttempts;
    if (secret.value[TokenPrefix.size()] == 'A')
    {
        while (!releaseOld.load()) Sleep(1);
        return {Status::Active, GetTickCount64() + 60'000};
    }
    return {Status::Active, GetTickCount64() + 60'000};
}

bool MockStore(mi::auth::Secret& secret, const wchar_t*)
{
    storedToken = static_cast<unsigned char>(secret.value[mi::auth::TokenPrefix.size()]);
    return true;
}

mi::auth::Status MockLoad(mi::auth::Secret&, const wchar_t*) { return mi::auth::Status::Idle; }

int TestOfflineWorker()
{
    using namespace mi::auth;
    if (HttpFailure({200, {}, true}) != Status::InvalidResponse ||
        HttpFailure({409, {{"error", 123}}}) != Status::InvalidResponse ||
        !StringField(Json{{"status", nullptr}}, "status").empty()) return 2;
    Seconds parsed = 0;
    if (ReadSeconds(Json{{"expiresAt", (std::numeric_limits<std::uint64_t>::max)()}}, "expiresAt", parsed) ||
        !ReadSeconds(Json{{"expiresAt", 900u}}, "expiresAt", parsed) || parsed != 900) return 2;

    auto* worker = new GrantWorker(MockAuthorize, MockStore, MockLoad);
    std::array<std::uint8_t, 32> bytes{};
    const auto oldToken = std::string(TokenPrefix) + Encode(bytes);
    bytes.front() = 4;
    const auto replacement = std::string(TokenPrefix) + Encode(bytes);
    const auto wait = [](auto ready) {
        const auto until = GetTickCount64() + 2'000;
        while (!ready() && GetTickCount64() < until) Sleep(1);
        return ready();
    };
    worker->Submit(oldToken.c_str(), false);
    if (!wait([] { return mockAttempts.load() == 1; })) { releaseOld = true; return 2; }
    state = Status::Retrying;
    worker->Submit(replacement.c_str(), false);
    releaseOld = true;
    if (!wait([] { return Read() == Status::Active; }) || mockAttempts != 2 || storedToken != 'B') return 2;
    std::cout << "PASS offline grant supersession and malformed replies\n";
    return 0;
}

int ProbeCredential(std::string_view action, std::string_view suffix)
{
    using namespace mi::auth;
    if (suffix.size() != 32 || suffix.find_first_not_of("0123456789abcdef") != suffix.npos) return 2;
    const auto target = L"HoYoShadeHub/F6/ModLicense/test/" + std::wstring(suffix.begin(), suffix.end());
    Secret example;
    const auto synthetic = std::string(TokenPrefix) + Encode(std::array<std::uint8_t, 32>{});
    std::copy(synthetic.begin(), synthetic.end(), example.value.begin());
    if (action == "--store-test") return SaveKey(example, target.c_str()) ? 0 : 2;
    if (action == "--remove-test")
        return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND ? 0 : 2;
    Secret loaded;
    const auto status = LoadKey(loaded, target.c_str());
    if (action == "--read-test") return status == Status::Pending && loaded.value == example.value ? 0 : 2;
    if (action == "--missing-test") return status == Status::Idle ? 0 : 2;
    return 2;
}

int SignTpmChallenges(const wchar_t* name, NCRYPT_KEY_HANDLE cleanupKey)
{
    using namespace mi::auth;
    DWORD privateSize = 0;
    if (NCryptExportKey(cleanupKey, 0, BCRYPT_ECCPRIVATE_BLOB, nullptr, nullptr, 0, &privateSize,
                        NCRYPT_SILENT_FLAG) == ERROR_SUCCESS) return 2;
    DeviceKey reopened;
    P256Bytes coordinates{};
    if (!reopened.OpenOrCreate(name) || !reopened.ExportPublic(coordinates)) return 2;

    // The isolated service test supplies its challenge ids on stdin and verifies these proofs in Python.
    std::cout << Encode(coordinates) << std::endl;
    for (std::string id; std::getline(std::cin, id);)
    {
        std::array<std::uint8_t, 24> challenge{};
        P256Bytes signature{};
        if (!Decode(id, challenge) || !reopened.Sign(id, signature)) return 2;
        std::cout << Encode(signature) << std::endl;
    }
    return 0;
}

int ProbeTpm()
{
    using namespace mi::auth;
    std::array<std::uint8_t, 24> random{};
    if (BCryptGenRandom(nullptr, random.data(), static_cast<ULONG>(random.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return 2;
    const auto suffix = Encode(random);
    const auto name = L"F6.ModAuthorization.Test." + std::wstring(suffix.begin(), suffix.end());
    {
        DeviceKey created;
        if (!created.OpenOrCreate(name.c_str())) return 2;
    }

    NCRYPT_PROV_HANDLE provider = 0;
    NCRYPT_KEY_HANDLE key = 0;
    if (NCryptOpenStorageProvider(&provider, MS_PLATFORM_CRYPTO_PROVIDER, 0) != ERROR_SUCCESS) return 2;
    if (NCryptOpenKey(provider, &key, name.c_str(), 0, NCRYPT_SILENT_FLAG) != ERROR_SUCCESS)
    {
        NCryptFreeObject(provider);
        return 2;
    }
    const int outcome = SignTpmChallenges(name.c_str(), key);
    const auto deleted = NCryptDeleteKey(key, 0);
    if (deleted != ERROR_SUCCESS)
    {
        NCryptFreeObject(key);
        std::wcerr << L"Temporary TPM test key deletion failed (" << std::hex << deleted << L"): " << name << L'\n';
    }
    NCryptFreeObject(provider);
    return deleted == ERROR_SUCCESS ? outcome : 2;
}
}

int main(int argc, char** argv)
{
    using namespace mi::auth;
    if (argc == 2 && std::string_view(argv[1]) == "--offline-worker") return TestOfflineWorker();
    if (argc == 2 && std::string_view(argv[1]) == "--tpm-proof") return ProbeTpm();
    if (argc == 3 && std::string_view(argv[1]).ends_with("-test")) return ProbeCredential(argv[1], argv[2]);
    if (argc < 2 || argc > 3) return 2;
    std::ifstream vectorFile(argv[1]);
    const auto data = Json::parse(vectorFile);
    const auto jwk = data.at("testPublicJwk");
    std::array<std::uint8_t, 32> key{};
    if (!Decode(jwk.at("x").get<std::string>(), key) || KeyId(key) != jwk.at("kid").get<std::string>()) return 2;
    auto request = data.at("challengeRequest");
    const auto id = data.at("challengeResponse").at("challengeId").get<std::string>();
    const auto claim = data.at("claimResponse");
    const auto credential = claim.at("credential").get<std::string>();
    const auto expires = claim.at("expiresAt").get<Seconds>();
    const auto issued = expires - GrantLifetime;
    unsigned failures = 0;
    const auto check = [&](bool result, const char* description) {
        if (!result) { ++failures; std::cerr << "FAIL " << description << '\n'; }
    };
    check(Verify(credential, key, request, id, issued) == expires, "server fixture validates");
    check(!Verify(credential, key, request, id, expires), "expired token rejected");
    check(!Verify(credential, key, request, id, issued - 31), "future issued token rejected");
    check(!Verify(credential, key, request, id + "a", issued), "wrong challenge rejected");
    for (const auto* field : {"packageVersion", "nonce", "devicePublicKey"})
    {
        auto mismatched = request;
        mismatched[field] = "wrong";
        check(!Verify(credential, key, mismatched, id, issued), field);
    }
    auto tampered = credential;
    tampered[tampered.rfind('.') + 1] = tampered[tampered.rfind('.') + 1] == 'A' ? 'B' : 'A';
    check(!Verify(tampered, key, request, id, issued), "tampered signature rejected");
    check(!Verify(credential + "=", key, request, id, issued), "padded signature rejected");
    auto otherKey = key;
    otherKey.front() ^= 1;
    check(!Verify(credential, otherKey, request, id, issued), "untrusted key rejected");
    auto legacyRequest = request;
    legacyRequest.erase("devicePublicKey");
    check(!Verify(credential, key, legacyRequest, id, issued), "missing device key rejected");
    check(!request.contains("game") && !request.contains("uid"), "shared activation request has no game or UID");
    check(HttpFailure({409, Json{{"error", "device_mismatch"}}}) == Status::DeviceMismatch,
          "device mismatch maps to the transfer message");
    check(!Authorized() && Read() == Status::Idle, "no credential stays locked");
    std::array<std::uint8_t, 32> productionKey{};
    check(Decode(PublicKey, productionKey) &&
          KeyId(productionKey) == "52a3c42bfc825ba0291901fc757dfaca9a07d3bb9497a7a3ada7dd1119cd1575",
          "production JWK matches the deployed signer");
    if (failures == 0) std::cout << "PASS F6 device-bound service credential checks\n";
    if (argc == 3 && std::string_view(argv[2]) == "--probe-online")
    {
        const InternetHandle session {WinHttpOpen(L"F6Mod/5.3", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
        if (!session.value || !WinHttpSetTimeouts(session.value, 3000, 3000, 3000, 5000)) return 2;
        const InternetHandle connection {WinHttpConnect(session.value, ServerHost, INTERNET_DEFAULT_HTTPS_PORT, 0)};
        if (!connection.value) return 2;
        const Json empty = Json::object();
        const auto response = Send(connection.value, L"POST", L"/api/f6/authorize/license/challenge",
                                   L"Content-Type: application/json\r\n", &empty);
        check(response.code == 401, "production HTTPS rejects anonymous WinHTTP request");
        if (response.code == 401) std::cout << "PASS production HTTPS rejects anonymous WinHTTP request\n";
    }
    return failures ? 1 : 0;
}
