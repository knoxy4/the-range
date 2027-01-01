#pragma once

// Plain C++ (no engine types): the HUD's state controller, tested with g++ in tools/overwatch_hud/test_hud_state.cpp.

/**
 * What the screen is for right now, and what each state is allowed to draw. AOverwatchHUD::DrawHUD asks once a frame and
 * draws only what the answer allows, so the rules live in one table instead of in a dozen early returns:
 *  - Glass: the eye is on the scope. Tube, reticle, turrets, the device line, the dope card and the spotter's call. No
 *    score, no kill feed, no points on the pops: the picture is the job.
 *  - Naked: the wide view from the hide. Feed and score live here, with the device line and the dope card.
 *  - The key strip shows in Naked always and in Glass for the first minute, never in Cam or Hidden.
 *  - Cam: the bullet-cam or the kill-cam owns the screen. Only the skip hint.
 *  - Hidden: the loadout menu is up, or look-dev frames (ow.LookDev). Nothing.
 * The post-shot card (range, time of flight, impact speed, what it did, the points) fades in after the round lands in
 * Glass or Naked, and is the only place a shot's score appears behind the glass.
 */
namespace OverwatchHud
{
	enum class EState : unsigned char { Hidden, Cam, Glass, Naked };

	struct FInputs
	{
		bool bLookDev = false;
		bool bMenu = false;
		bool bCam = false;
		bool bGlassed = false;
		bool bSniper = false;      // this seat holds the rifle (turrets, dope card)
		bool bDopeFilled = false;  // the dope book in the loadout is the filled one
		bool bFirstMinute = false; // the first minute of the session: the key strip shows behind the glass too
		float CardAge = -1.f;      // seconds since the last round landed; < 0 = none yet
	};

	struct FShow
	{
		bool Tube = false, Reticle = false, Turrets = false, Device = false, Dope = false;
		bool Feed = false, Score = false, PopPoints = false, Pops = false, Marker = false;
		bool SpotterCall = false, SkipHint = false;
		bool Keys = false;         // the per-seat key strip along the bottom edge
		float CardAlpha = 0.f;     // the post-shot card, 0..1
	};

	constexpr float CardDelay = 0.15f, CardIn = 0.25f, CardHold = 4.0f, CardOut = 0.8f;

	inline EState Resolve(const FInputs& In)
	{
		if (In.bLookDev || In.bMenu) { return EState::Hidden; }
		if (In.bCam) { return EState::Cam; }
		return In.bGlassed ? EState::Glass : EState::Naked;
	}

	/** The card's fade: a beat after landing, in over CardIn, held, out over CardOut. */
	inline float CardAlpha(float Age)
	{
		if (Age < CardDelay) { return 0.f; }
		const float T = Age - CardDelay;
		if (T < CardIn) { return T / CardIn; }
		if (T < CardIn + CardHold) { return 1.f; }
		const float O = T - CardIn - CardHold;
		return O < CardOut ? 1.f - O / CardOut : 0.f;
	}

	inline FShow Show(const FInputs& In)
	{
		FShow S;
		switch (Resolve(In))
		{
		case EState::Hidden: break;
		case EState::Cam:
			S.SkipHint = true;
			break;
		case EState::Glass:
			S.Tube = S.Reticle = true;
			S.Turrets = In.bSniper;
			S.Device = true;
			S.Dope = In.bSniper && In.bDopeFilled;
			S.Pops = S.Marker = S.SpotterCall = true;
			S.Keys = In.bFirstMinute;
			S.CardAlpha = In.CardAge >= 0.f ? CardAlpha(In.CardAge) : 0.f;
			break;
		case EState::Naked:
			S.Turrets = In.bSniper;
			S.Device = true;
			S.Dope = In.bSniper && In.bDopeFilled;
			S.Feed = S.Score = S.PopPoints = S.Pops = S.Marker = S.SpotterCall = true;
			S.Keys = true;
			S.CardAlpha = In.CardAge >= 0.f ? CardAlpha(In.CardAge) : 0.f;
			break;
		}
		return S;
	}
}
