#ifndef PERMIT_H
#define PERMIT_H

#include <devctl.h>

#define PERMIT_PATH "/dev/permit"
#define PERMIT_RENEW __DION(_DCMD_MISC, 0x80)
#define PERMIT_STATUS __DIOF(_DCMD_MISC, 0x81, int)

enum { PERMIT_SECONDS = 5 };

#endif
