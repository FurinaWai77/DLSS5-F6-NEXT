#include "../MiAuthorization.cpp"

#include <iostream>

int main()
{
    using namespace mi::auth;
    if (!Authorized() || Read() != Status::Active) return 2;
    Restore();
    Request("invalid");
    Request("f6g_0000000000000000000000000000000000000000000");
    if (!Authorized() || Read() != Status::Active) return 2;
    std::cout << "PASS mod authorization is always active without a key\n";
    return 0;
}
