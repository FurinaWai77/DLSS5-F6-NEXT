#include "MiAuthorization.h"

namespace mi::auth
{
bool Authorized() noexcept
{
    return true;
}

Status Read() noexcept
{
    return Status::Active;
}

void Restore() noexcept
{
}

void Request(const char*) noexcept
{
}
}
