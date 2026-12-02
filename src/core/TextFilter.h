// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The filter boxes' matching, as qBittorrent's: case-insensitive, wildcards (* and ?)
// matched anywhere in the text, or a regular expression. An invalid expression
// matches nothing; an empty pattern matches everything.
#pragma once

#include <memory>
#include <regex>
#include <string>

class TextFilter {
public:
	TextFilter(const std::string& pattern = "", bool regex = false);
	bool Matches(const std::string& text) const;
	bool IsValid() const { return fValid; }
	bool IsEmpty() const { return fEmpty; }

private:
	std::shared_ptr<std::regex> fRegex;
	bool fValid = true;
	bool fEmpty = true;
};
