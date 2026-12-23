#pragma once
#include "../Media/LoadingProgress.h"
// The loading screen. Its picture is a layer with a thread of its own
// (Media/LoadingLayer.h). The former display, a movie the game thread draws
// between loading steps, remains for the LoadingLayer=0 setting, for
// --old-loading-screen and for a layer that could not be shown.
class C2DScreenWait {
    static bool bIgnoreSteps;
public:
    static const char* pszProgressName;
    static void Begin(Loading::Kind); // the player's click, pszProgressName is chosen
    static void Step(int nNumb);
    static void Clear();    // the client has loaded the zone
    static void ScreenOpened();
    static void Presented(bool worldHeld, unsigned long long worldDraws); // a frame of an opened screen
    static void PreparingGraphics(); // the renderer shows its own window over an empty menu
    static void Cancel();   // the load failed, or a full-screen movie begins
    static void Stop();     // the game closes
    static void Update(); // Host idle/message checkpoints, without starting a movie.
    static void Ignore(bool b) { bIgnoreSteps = b; }
};
