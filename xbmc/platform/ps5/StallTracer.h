/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

namespace KODI::PLATFORM::PS5
{
/*!
 * \brief Reports what the GUI thread is doing when it stops rendering.
 *
 * Off unless a file "kodi-stalls" exists (see FindSwitch in main.cpp). Called
 * by the GUI thread for every frame; when the calls stop coming, a watcher
 * interrupts the thread and logs the return addresses on its stack.
 */
void StallTracerFrame();
} // namespace KODI::PLATFORM::PS5
