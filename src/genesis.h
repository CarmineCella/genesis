// genesis.h -- the whole of Genesis: the core and its libraries
// (c) by Carmine-Emanuele Cella
//

#ifndef GENESIS_H
#define GENESIS_H

#include "core.h"
#include "system.h"
#include "dsp.h"

namespace genesis {
inline void init(Frame& env) {  // makes env the top level of a new interpreter: gives it its functions
    env.own = std::make_unique<Frame>();  // the functions: the primitives now, those made with def later
    env.up = env.own.get();
    add(env, prims);
    add(env, system_prims);
    add(env, dsp_prims);
}
}
#endif // GENESIS_H

// eof
