#pragma once

// --------------------------------------------------------------------------------------------
//
// --------------------------------------------------------------------------------------------
class CDebugInfoSystemInterface
{
public:
    virtual void Set(LPCSTR pszKey, LPCSTR val) = 0;
    virtual void Remove(LPCSTR key) = 0;

};
// --------------------------------------------------------------------------------------------
CDebugInfoSystemInterface *GetDebugInfoSystem();
