// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Formatting.h"

#include <cstdio>
#include <algorithm>
#include <ctime>

// qBittorrent's MAX_ETA: 100 days and more is shown as infinite
static const int64_t kMaxEta = 8640000;


std::string
FormatSize(int64_t bytes)
{
	if (bytes < 0)
		return "Unknown";
	static const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
	int unit = 0;
	double value = bytes;
	while (value >= 1024 && unit < 6) {
		value /= 1024;
		unit++;
	}
	// friendlyUnitPrecision: bytes whole, KiB/MiB one decimal, GiB two, more three
	int precision = unit == 0 ? 0 : unit <= 2 ? 1 : unit == 3 ? 2 : 3;
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%.*f %s", precision, value, units[unit]);
	return buffer;
}


std::string
FormatSpeed(int64_t bytesPerSecond)
{
	return FormatSize(bytesPerSecond) + "/s";
}


std::string
FormatDuration(int64_t seconds)
{
	if (seconds < 0 || seconds >= kMaxEta)
		return "∞";
	if (seconds < 60)
		return "< 1m";
	int64_t minutes = seconds / 60;
	int64_t hours = minutes / 60;
	int64_t days = hours / 24;
	int64_t years = days / 365;
	char buffer[32];
	if (minutes < 60)
		snprintf(buffer, sizeof(buffer), "%lldm", (long long)minutes);
	else if (hours < 24)
		snprintf(buffer, sizeof(buffer), "%lldh %lldm", (long long)hours,
			(long long)(minutes % 60));
	else if (days < 365)
		snprintf(buffer, sizeof(buffer), "%lldd %lldh", (long long)days,
			(long long)(hours % 24));
	else
		snprintf(buffer, sizeof(buffer), "%lldy %lldd", (long long)years,
			(long long)(days % 365));
	return buffer;
}


std::string
FormatRatio(double ratio)
{
	if (ratio < 0 || ratio > 9999)
		return "∞";
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%.2f", ratio);
	return buffer;
}


std::string
FormatProgress(double fraction)
{
	if (fraction >= 1.0)
		return "100%";
	char buffer[32];
	// never round 99.96% up to a "100.0%" that isn't finished
	snprintf(buffer, sizeof(buffer), "%.1f%%", (int)(fraction * 1000) / 10.0);
	return buffer;
}


std::string
FormatDate(int64_t unixTime)
{
	if (unixTime <= 0)
		return "";
	time_t t = (time_t)unixTime;
	struct tm local;
	localtime_r(&t, &local);
	char buffer[32];
	strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &local);
	return buffer;
}


std::vector<float>
ScalePieces(const std::vector<float>& pieces, int width)
{
	std::vector<float> pixels(std::max(width, 0), 0.0f);
	if (pieces.empty() || width <= 0)
		return pixels;
	double perPixel = (double)pieces.size() / width;
	for (int x = 0; x < width; x++) {
		double from = x * perPixel, to = (x + 1) * perPixel, sum = 0;
		for (size_t i = (size_t)from; i < pieces.size() && i < to; i++)
			sum += pieces[i] * (std::min<double>(i + 1, to) - std::max<double>(i, from));
		pixels[x] = (float)(sum / perPixel);
	}
	return pixels;
}
