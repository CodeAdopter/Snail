// lib/net's operating-system layer: TCP sockets whose receives, sends and accepts finish as
// completions that worker threads wait for, as Windows I/O completion ports work. net_windows.h is
// that port; net_posix.h gives Linux the same calls over epoll. lib/net/os.snail binds to them.
//
// A completion port takes sockets, operations are posted on them with an io block each, and
// sn_net_wait gives back one finished operation: its io block, the bytes it moved, and whether it
// succeeded. Each io block has at most one operation in flight.
#pragma once
#include <stdlib.h>

#ifdef _WIN32
#include "net_windows.h"
#else
#include "net_posix.h"
#endif
