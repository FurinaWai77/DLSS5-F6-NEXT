#include <native/LowLatencyOutputPolicy.h>

using namespace native::lowlatency::output;

constexpr auto DefaultOutput = Select({}, false, {});
static_assert(DefaultOutput.shown == Choice::Auto && !DefaultOutput.Allows(Choice::Auto));
static_assert(!DefaultOutput.Allows(Choice::XeLL) && !DefaultOutput.Allows(Choice::LatencyFlex));
static_assert(!DefaultOutput.restartPending);
static_assert(!Select({ .standaloneXellSupported = true }, false, {}).Allows(Choice::XeLL));

constexpr Context Nvidia { .route = Route::DriverReflex, .standaloneXellSupported = true };
constexpr auto DriverOnly = Select(Nvidia, false, { .forceLatencyFlex = true });
static_assert(DriverOnly.shown == Choice::Auto && !DriverOnly.Allows(Choice::Auto));
static_assert(!DriverOnly.Allows(Choice::XeLL) && !DriverOnly.Allows(Choice::LatencyFlex));

constexpr Context Fake { .route = Route::FakenvapiReplacement };
constexpr auto FakeAuto = Select(Fake, false, {});
static_assert(FakeAuto.shown == Choice::Auto && FakeAuto.Allows(Choice::Auto));
static_assert(!FakeAuto.Allows(Choice::XeLL) && FakeAuto.Allows(Choice::LatencyFlex));
static_assert(Select(Fake, false, { .forceLatencyFlex = true }).shown == Choice::LatencyFlex);

constexpr auto PausedInput = Select({ .route = Route::FakenvapiReplacement, .inputOff = true }, false,
                                   { .forceLatencyFlex = true });
static_assert(PausedInput.shown == Choice::LatencyFlex && !PausedInput.Allows(Choice::Auto));
static_assert(!PausedInput.Allows(Choice::XeLL) && !PausedInput.Allows(Choice::LatencyFlex));

constexpr auto XeFG = Select({ .route = Route::FakenvapiReplacement, .xefg = true, .standaloneXellSupported = true },
                             false, { .forceLatencyFlex = true });
static_assert(XeFG.shown == Choice::XeLL && !XeFG.Allows(Choice::Auto));
static_assert(!XeFG.Allows(Choice::XeLL) && !XeFG.Allows(Choice::LatencyFlex));

constexpr Context IntelD3d12 { .route = Route::FakenvapiReplacement, .standaloneXellSupported = true };
constexpr auto RequestXell = PlanWrite(Choice::XeLL, false);
static_assert(RequestXell.flags.forceXell && !RequestXell.flags.forceLatencyFlex && RequestXell.stageLatencyFlex);
constexpr auto PendingXell = Select(IntelD3d12, false, RequestXell.flags);
static_assert(PendingXell.shown == Choice::XeLL && PendingXell.restartPending);
static_assert(PendingXell.Allows(Choice::Auto) && PendingXell.Allows(Choice::XeLL));
constexpr auto ActiveXell = Select({ .xefg = true }, true, { .forceXell = true, .forceLatencyFlex = true });
static_assert(ActiveXell.shown == Choice::XeLL && !ActiveXell.restartPending);
static_assert(ActiveXell.Allows(Choice::Auto) && !ActiveXell.Allows(Choice::LatencyFlex));

constexpr auto RequestAuto = PlanWrite(Choice::Auto, true);
static_assert(!RequestAuto.flags.forceXell && !RequestAuto.flags.forceLatencyFlex && RequestAuto.stageLatencyFlex);
constexpr auto PendingAuto = Select({ .xefg = true }, true, RequestAuto.flags);
static_assert(PendingAuto.shown == Choice::Auto && PendingAuto.restartPending && PendingAuto.Allows(Choice::XeLL));

constexpr auto RequestFlex = PlanWrite(Choice::LatencyFlex, false);
static_assert(!RequestFlex.flags.forceXell && RequestFlex.flags.forceLatencyFlex && !RequestFlex.stageLatencyFlex);
static_assert(!Select(IntelD3d12, false, RequestFlex.flags).restartPending);

int main() {}
