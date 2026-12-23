#pragma once

// Don't include: afxv_w32.h: #error WINDOWS.H already included.  MFC apps must not #include
// <Windows.h> #include <windows.h>

// Native time_t is 64-bit; asset timestamps retain their explicit __time32_t.
#include <cstddef>
#include <cstdint>

#include <afx.h>      // CFile, ...
#include <afxtempl.h> // CList, ...

#include <mmsystem.h>
#include "Game/Diagnostics/GameJournal.h"

#include "Game/Graphics/RenderFailure.h"

#define IfFailedThrowHR(expr, ...)                       \
    do                                                   \
    {                                                    \
        const HRESULT ifFailedThrowHr_ = (expr);         \
        if (ifFailedThrowHr_ == E_OUTOFMEMORY)           \
            GameJournal::AllocationFailure("HRESULT");   \
        if (FAILED(ifFailedThrowHr_))                    \
            EI_THROW_RENDER_HR(ifFailedThrowHr_, #expr); \
    } while (false)

#define D3D_OVERLOADS
#include <d3dtypes.h>
#include <ddraw.h>
#include <d3d.h>
#define D3DCOLORVALUE_DEFINED

#include <afxwin.h> // AfxBeginThread

#include <timeapi.h> // timeGetTime


#include <algorithm>

#include <ostream>
#include <iterator>
#include <list>
#include <map>
#include <string>
#include <unordered_map>
#include <iostream>
#include <fstream>
#include <functional>

// #include "json.hpp"

using std::list;
using std::ostream;
using std::string;
using std::unordered_map;

#define dbgnew new

// Common Game's headers
#include "Game/Core/ClassIDs.h"
#include "Game/Core/TypeIDs.h"
#include "Game/Core/BasicChunk.h"
#include "Game/Core/BasicFactory.h"
#include "Game/Core/SmartPtr.h"
#include "Game/Core/Tools.h"
// #include "Game/World/Object.h"
#include "Game/Graphics/GeometryInterfaces.h"
#include "Game/Graphics/AnimationSystem.h"
#include "Game/Graphics/AnimationSystem2.h"
#include "Game/Graphics/Figure.h"
#include "Game/Diagnostics/Notification.h"
