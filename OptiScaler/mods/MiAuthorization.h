#pragma once

namespace mi::auth
{
enum class Status
{
    Unavailable, Idle, Pending, Active, Expired, InvalidInput, Denied, NetworkError, InvalidResponse,
    DeviceUnavailable, DeviceMismatch, StorageError, Retrying
};

Status Read() noexcept;
bool Authorized() noexcept;
void Restore() noexcept;
void Request(const char* token) noexcept;
}

namespace gimi::runtime
{
void CheckAuthorizationAtPresent() noexcept;
}
