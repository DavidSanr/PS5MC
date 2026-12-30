/*
 *  Minimum thread stack size for the title.
 *
 *  Kodi (std::thread), FFmpeg and libc++ create threads with default
 *  attributes, and a title's default pthread stack is far smaller than on a
 *  desktop OS - the first thumbnail encode overflowed it. Every
 *  pthread_create() is routed here (lld --wrap=pthread_create, see
 *  scripts/30-deploy.sh) and gets at least PS5_MIN_THREAD_STACK, unless the
 *  caller chose a workable size itself (Python, dav1d): stacks come from the
 *  title's small flexible memory, and an add-on may start dozens of threads.
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>

/* 8 MiB, Kodi's usual size on Linux, used up the flexible memory with an add-on
 * running behind a film. 1 MiB was not enough: thumbnail extraction
 * (software HEVC decode plus JPEG encoding on a job worker) overflowed it,
 * crashing at once or - by corrupting neighbouring memory - when the worker
 * thread later terminated. */
#define PS5_MIN_THREAD_STACK (4u * 1024u * 1024u)
/* a caller's own size is kept from here on */
#define PS5_MIN_CHOSEN_STACK (1024u * 1024u)
/* if the system refuses a thread at that size, smaller ones are tried */
static const size_t fallback_stacks[] = {2u * 1024u * 1024u, 1024u * 1024u};

int __real_pthread_create(pthread_t* thread, const pthread_attr_t* attr,
                          void* (*start)(void*), void* arg);
int sceKernelDebugOutText(int channel, const char* text);
int sceKernelAvailableFlexibleMemorySize(size_t* size);

static void log_default_once(size_t system_default)
{
  static int logged;
  if (logged)
    return;
  logged = 1;
  char msg[160];
  snprintf(msg, sizeof(msg),
           "[kodi-ps5] threads: system default stack %zu KiB, raised to at least %u KiB\n",
           system_default / 1024, PS5_MIN_THREAD_STACK / 1024);
  sceKernelDebugOutText(0, msg);
}

static void log_refused_once(size_t refused, int error, size_t used)
{
  static int logged[2]; /* no thread at all, smaller stack */
  if (logged[used != 0])
    return;
  logged[used != 0] = 1;
  size_t available = 0;
  sceKernelAvailableFlexibleMemorySize(&available);
  char msg[200];
  snprintf(msg, sizeof(msg),
           "[kodi-ps5] threads: a %zu KiB stack was refused (error %d, %zu KiB flexible memory "
           "left), %s %zu KiB\n",
           refused / 1024, error, available / 1024, used ? "using" : "no thread, tried down to",
           (used ? used : PS5_MIN_CHOSEN_STACK) / 1024);
  sceKernelDebugOutText(0, msg);
}

int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr,
                          void* (*start)(void*), void* arg)
{
  pthread_attr_t local;
  /* callers hand us their own attr object; changing its stack size is harmless */
  pthread_attr_t* use = (pthread_attr_t*)attr;
  size_t size = 0;

  if (!attr)
  {
    if (pthread_attr_init(&local) != 0)
      return __real_pthread_create(thread, NULL, start, arg);
    use = &local;
  }
  if (pthread_attr_getstacksize(use, &size) == 0)
  {
    if (!attr)
      log_default_once(size);
    if (size < (attr ? PS5_MIN_CHOSEN_STACK : PS5_MIN_THREAD_STACK))
    {
      size = PS5_MIN_THREAD_STACK;
      pthread_attr_setstacksize(use, size);
    }
  }

  int result = __real_pthread_create(thread, use, start, arg);
  if (result != 0)
  {
    /* a resource limit on the requested size: retry smaller, and say so once */
    const int error = result;
    size_t used = 0;
    for (size_t i = 0; result != 0 && i < sizeof(fallback_stacks) / sizeof(*fallback_stacks); ++i)
    {
      if (fallback_stacks[i] >= size)
        continue;
      pthread_attr_setstacksize(use, fallback_stacks[i]);
      result = __real_pthread_create(thread, use, start, arg);
      if (result == 0)
        used = fallback_stacks[i];
    }
    log_refused_once(size, error, used);
  }
  if (!attr)
    pthread_attr_destroy(&local);
  return result;
}
