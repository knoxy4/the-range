// g++ -std=c++17 -I Source/TheRange tools/overwatch_hud/test_hud_state.cpp -o /tmp/test_hud && /tmp/test_hud
#include "OverwatchHudState.h"
#include <cstdio>
using namespace OverwatchHud;
static int Fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++Fail; } } while (0)
int main()
{
	FInputs In; In.bSniper = true; In.bDopeFilled = true;
	In.bGlassed = true;
	FShow G = Show(In);
	CHECK(G.Tube && G.Reticle && G.Turrets && G.Dope);
	CHECK(!G.Score && !G.Feed && !G.PopPoints);            // the audit: no SCORE inside the glass
	In.bGlassed = false;
	FShow N = Show(In);
	CHECK(N.Score && N.Feed && !N.Tube && !N.Reticle);
	In.bCam = true;
	FShow C = Show(In);
	CHECK(C.SkipHint && !C.Tube && !C.Score && !C.Device && C.CardAlpha == 0.f);
	In.bCam = false; In.bMenu = true;
	FShow M = Show(In);
	CHECK(!M.Device && !M.Score && !M.SkipHint && !M.Turrets);
	In.bMenu = false; In.bLookDev = true;
	CHECK(Resolve(In) == EState::Hidden);
	In.bLookDev = false;
	In.bSniper = false;                                      // spotter seat: no turrets, no dope card
	FShow Sp = Show(In);
	CHECK(!Sp.Turrets && !Sp.Dope && Sp.Device);
	In.bSniper = true; In.bDopeFilled = false;               // a blank book shows nothing
	CHECK(!Show(In).Dope);
	CHECK(CardAlpha(0.f) == 0.f);
	CHECK(CardAlpha(CardDelay + CardIn * 0.5f) > 0.4f && CardAlpha(CardDelay + CardIn * 0.5f) < 0.6f);
	CHECK(CardAlpha(CardDelay + CardIn + 1.f) == 1.f);
	CHECK(CardAlpha(CardDelay + CardIn + CardHold + CardOut + 0.01f) == 0.f);
	// the key strip (onboarding audit): off the glass always, behind it for the first minute, never over a cam, the menu or look-dev
	FInputs Kx; CHECK(Show(Kx).Keys);
	Kx.bGlassed = true; CHECK(!Show(Kx).Keys);
	Kx.bFirstMinute = true; CHECK(Show(Kx).Keys);
	Kx.bCam = true; CHECK(!Show(Kx).Keys);
	Kx.bCam = false; Kx.bMenu = true; CHECK(!Show(Kx).Keys);
	Kx.bMenu = false; Kx.bLookDev = true; CHECK(!Show(Kx).Keys);
	In.CardAge = -1.f;
	CHECK(Show(In).CardAlpha == 0.f);
	std::printf(Fail ? "FAILED (%d)\n" : "OK\n", Fail);
	return Fail;
}
