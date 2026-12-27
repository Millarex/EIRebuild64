#pragma once

class FakeD3D7State
{
    typedef std::map<int, DWORD> RenderStateMap;

public:
    RenderStateMap render_state;
    void SetRenderState(int key, DWORD value);
    // Reading a state must not add it: see ScopedRenderStates.h.
    void GetRenderState(int key, DWORD *value) const
    {
        const auto it = render_state.find(key);
        *value = it == render_state.end() ? 0 : it->second;
    }
};
