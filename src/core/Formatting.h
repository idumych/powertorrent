// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Numbers as qBittorrent shows them (Utils::Misc::friendlyUnit, userFriendlyDuration).
#pragma once

#include <cstdint>
#include <string>

std::string FormatSize(int64_t bytes);          // "1.7 MiB"; negative = "Unknown"
std::string FormatSpeed(int64_t bytesPerSecond); // "12.3 KiB/s"
std::string FormatDuration(int64_t seconds);    // "< 1m", "3h 20m", "∞"
std::string FormatRatio(double ratio);          // "0.53", "∞"
std::string FormatProgress(double fraction);    // "45.2%", "100%"
std::string FormatDate(int64_t unixTime);       // "2026-12-01 19:40", "" for 0
