/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "StallTracer.h"

#include "utils/StringUtils.h"
#include "utils/log.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>

#include <pthread.h>

extern "C"
{
// The way games suspend their threads for garbage collection
int sceKernelInstallExceptionHandler(int signum, void (*handler)(int, void*));
int sceKernelRaiseException(pthread_t thread, int signum);

// Addresses are logged relative to this function, whose own is in the symbols
__attribute__((noinline, used)) void ps5_stall_reference()
{
  __asm__ volatile("");
}
}

namespace
{
using Clock = std::chrono::steady_clock;

constexpr int kSignal = 30; // SIGUSR1
constexpr int64_t kCodeRange = 64 * 1024 * 1024; // larger than Kodi's code
constexpr unsigned kMaxReports = 80;
constexpr std::ptrdiff_t kMaxStack = 2 * 1024 * 1024 / sizeof(int64_t);

std::atomic<int64_t> g_lastFrame{0}; // ms
std::atomic<uintptr_t> g_frameStack{0};
pthread_t g_guiThread{};

std::array<int32_t, 160> g_offsets;
std::atomic<unsigned> g_count{0};
std::atomic<bool> g_captured{false};

int64_t NowMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
      .count();
}

// On the GUI thread. Innermost first; also finds stale addresses and data that
// looks like one, which the symbols tell apart (a return address follows a call).
void Capture(int, void*)
{
  const auto reference = reinterpret_cast<int64_t>(&ps5_stall_reference);
  const auto* slot = static_cast<const int64_t*>(__builtin_frame_address(0));
  const auto* end = reinterpret_cast<const int64_t*>(g_frameStack.load());
  unsigned count = 0;
  if (end - slot > kMaxStack) // not on the thread's own stack
    end = slot;
  for (; slot < end && count < g_offsets.size(); ++slot)
  {
    const int64_t offset = *slot - reference;
    if (offset > -kCodeRange && offset < kCodeRange)
      g_offsets[count++] = static_cast<int32_t>(offset);
  }
  g_count = count;
  g_captured = true;
}

void Report(int64_t stalledMs)
{
  g_captured = false;
  const int rc = sceKernelRaiseException(g_guiThread, kSignal);
  for (int i = 0; rc == 0 && !g_captured && i < 100; ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  if (!g_captured)
  {
    CLog::Log(LOGWARNING, "StallTracer: GUI thread stopped for {} ms, no trace ({:#x})", stalledMs,
              static_cast<uint32_t>(rc));
    return;
  }
  std::string text;
  for (unsigned i = 0; i < g_count; ++i)
    text += StringUtils::Format(" {}", g_offsets[i]);
  CLog::Log(LOGWARNING, "StallTracer: GUI thread stopped for {} ms, stack:{}", stalledMs, text);
}

void Watch()
{
  constexpr std::array<int64_t, 5> kReportAt = {400, 1000, 2000, 4000, 8000};
  unsigned reports = 0;
  size_t next = 0;
  int64_t frame = g_lastFrame;
  while (reports < kMaxReports)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const int64_t last = g_lastFrame;
    if (last != frame)
    {
      if (next > 0)
        CLog::Log(LOGWARNING, "StallTracer: GUI thread back after {} ms", last - frame);
      frame = last;
      next = 0;
    }
    const int64_t stalled = NowMs() - frame;
    if (next < kReportAt.size() && stalled >= kReportAt[next])
    {
      Report(stalled);
      ++reports;
      while (next < kReportAt.size() && kReportAt[next] <= stalled)
        ++next;
    }
  }
}
} // namespace

void KODI::PLATFORM::PS5::StallTracerFrame()
{
  static const bool enabled = std::getenv("KODI_PS5_STALLS") != nullptr;
  if (!enabled)
    return;

  // plus the frames of the callers, up to the main loop
  g_frameStack = reinterpret_cast<uintptr_t>(__builtin_frame_address(0)) + 1024;
  g_lastFrame = NowMs();

  static bool started = false;
  if (started)
    return;
  started = true;
  g_guiThread = pthread_self();
  // a function the firmware lacks is at address 0
  int (*volatile install)(int, void (*)(int, void*)) = &sceKernelInstallExceptionHandler;
  int (*volatile raise)(pthread_t, int) = &sceKernelRaiseException;
  const int rc = install && raise ? install(kSignal, &Capture) : -1;
  CLog::Log(LOGINFO, "StallTracer: watching the GUI thread ({:#x})", static_cast<uint32_t>(rc));
  if (rc == 0)
    std::thread(Watch).detach();
}
