#pragma once
namespace ota {
void begin();
// ready() says whether a restart would interrupt nobody.
void check(bool (*ready)());
#ifdef MINI_TV_UI_TEST
void pretendPending(bool on);
#endif
bool testing();  // New firmware is still proving itself.
void tick(bool frameDisplayed);
}
