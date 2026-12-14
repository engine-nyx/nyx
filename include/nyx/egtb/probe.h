#ifndef NYX_EGTB_PROBE_H
#define NYX_EGTB_PROBE_H

#include <nyx/position.h>
#include <nyx/types.h>

u64 encode(const position *pos);
position decode(u64 index);

#endif // NYX_EGTB_PROBE_H
