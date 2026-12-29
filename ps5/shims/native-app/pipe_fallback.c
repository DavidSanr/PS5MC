/* pipe() for a PS5 title: the kernel exports pipe, but the call fails inside
 * the sandbox (curl's resolver wake-up, which is a pipe, could never start).
 * An AF_UNIX socketpair does everything a pipe is used for here: read, write,
 * poll, close - so it is the fallback whenever the real call fails.
 * Linked with --wrap=pipe (scripts/30-deploy.sh). */
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

int __real_pipe(int fds[2]);

int __wrap_pipe(int fds[2])
{
  if (__real_pipe(fds) == 0)
    return 0;
  return socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
}

/* fcntl() for a PS5 title: close-on-exec is meaningless here (a title cannot
 * exec), and the kernel may refuse F_SETFD/F_GETFD on some descriptors, which
 * would fail callers that only set FD_CLOEXEC after a pipe or socketpair
 * (curl's resolver wake-up). Those two commands are answered as success;
 * everything else goes to the real call. Linked with --wrap=fcntl.
 *
 * The kernel refuses O_NONBLOCK on a title's sockets (EACCES, FW 14.23) and
 * they stay blocking: curl then waits in recv() until the server closes the
 * connection. Sony's own option works, so F_SETFL sets it as well. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>

#define SCE_NET_SOL_SOCKET 0xffff
#define SCE_NET_SO_NBIO 0x1200

int sceNetSetsockopt(int s, int level, int optname, const void* optval, int optlen);
int __real_fcntl(int fd, int cmd, ...);

/* fails on anything that is not a socket */
static int set_nonblocking(int fd, int nonblocking)
{
  const int error = errno;
  const int result = sceNetSetsockopt(fd, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &nonblocking,
                                      sizeof(nonblocking));
  errno = error;
  return result;
}

int __wrap_fcntl(int fd, int cmd, ...)
{
  if (cmd == F_SETFD)
    return 0;
  if (cmd == F_GETFD)
    return 0;
  va_list ap;
  va_start(ap, cmd);
  long arg = va_arg(ap, long);
  va_end(ap);
  int result = __real_fcntl(fd, cmd, arg);
  if (cmd == F_SETFL && set_nonblocking(fd, (arg & O_NONBLOCK) != 0) == 0)
    result = 0;
  return result;
}

/* socket() for a PS5 title: SOCK_NONBLOCK sets the O_NONBLOCK flag, but the
 * socket blocks all the same (see above). curl creates its sockets this way
 * and, seeing the flag set, never calls F_SETFL. Linked with --wrap=socket. */
int __real_socket(int domain, int type, int protocol);
int sceKernelDebugOutText(int channel, const char* text);

static int receive_buffer(int fd)
{
  int size = -1;
  socklen_t length = sizeof(size);
  getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, &length);
  return size;
}

/* One connection can only have as much data on its way as this buffer holds,
 * so a small one caps the rate from a distant server: 64 KiB at 45 ms is
 * 12 Mbit/s, where a 4K remux needs up to 100. It counts from the TCP
 * handshake on, hence here. The first size the console accepts is used. */
static void enlarge_receive_buffer(int fd)
{
  static const int sizes[] = {4 << 20, 2 << 20, 1 << 20, 512 << 10, 256 << 10};
  static int logged;
  const int error = errno;
  const int before = receive_buffer(fd);
  for (size_t i = 0; i < sizeof(sizes) / sizeof(*sizes) && sizes[i] > before; ++i)
    if (setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &sizes[i], sizeof(sizes[i])) == 0)
      break;
  if (!logged)
  {
    logged = 1;
    char msg[128];
    snprintf(msg, sizeof(msg), "[kodi-ps5] sockets: receive buffer %d KiB, was %d KiB\n",
             receive_buffer(fd) / 1024, before / 1024);
    sceKernelDebugOutText(0, msg);
  }
  errno = error;
}

int __wrap_socket(int domain, int type, int protocol)
{
  const int fd = __real_socket(domain, type, protocol);
  if (fd >= 0 && (type & SOCK_NONBLOCK))
    set_nonblocking(fd, 1);
  if (fd >= 0 && domain == AF_INET && (type & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)) == SOCK_STREAM)
    enlarge_receive_buffer(fd);
  return fd;
}
