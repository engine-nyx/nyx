#ifndef NYX_EGTB_H
#define NYX_EGTB_H

#include <nyx/int.h>
#include <nyx/position.h>

void egtb_init(void);
u64 encode(const position *pos);
void egtable(const char *men);

#endif // NYX_EGTB_H
