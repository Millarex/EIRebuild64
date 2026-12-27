#pragma once

namespace MeleePursuit {
inline bool Keep(bool alive, bool visible, bool otherAttacker, bool failed)
{
    return alive && visible && !otherAttacker && !failed;
}
}
