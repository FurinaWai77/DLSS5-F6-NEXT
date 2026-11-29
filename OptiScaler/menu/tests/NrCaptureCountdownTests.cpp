#include "../NrCaptureCountdown.h"

#define CHECK(expression) do { if (!(expression)) return __LINE__; } while (false)

int main()
{
    NrCaptureCountdown::OneShot capture;
    CHECK(!capture.Tick(0, false));
    capture.Arm();
    CHECK(capture.Armed());
    CHECK(!capture.Tick(10000, true));
    CHECK(!capture.CountingDown());
    CHECK(!capture.Tick(11000, false));
    CHECK(capture.SecondsLeft(11000) == 3);
    CHECK(capture.SecondsLeft(12000) == 2);
    CHECK(!capture.Tick(13999, false));
    CHECK(capture.SecondsLeft(13999) == 1);
    CHECK(!capture.Tick(14000, true));
    CHECK(!capture.CountingDown());
    CHECK(!capture.Tick(15000, false));
    CHECK(!capture.Tick(17999, false));
    CHECK(capture.Tick(18000, false));
    CHECK(!capture.Armed());
    CHECK(!capture.Tick(19000, false));
    capture.Arm();
    CHECK(!capture.Tick(20000, false));
    capture.Cancel();
    CHECK(!capture.Tick(24000, false));
    CHECK(capture.SecondsLeft(24000) == 0);
    return 0;
}
