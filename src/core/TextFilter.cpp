// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "TextFilter.h"


TextFilter::TextFilter(const std::string& pattern, bool regex)
	:
	fEmpty(pattern.empty())
{
	if (fEmpty)
		return;
	std::string expression;
	if (regex)
		expression = pattern;
	else {
		// Utils::String::wildcardToRegexPattern: * and ? are the only specials
		for (char c : pattern) {
			if (c == '*')
				expression += ".*";
			else if (c == '?')
				expression += '.';
			else {
				if (std::string("\\^$.|+()[]{}").find(c) != std::string::npos)
					expression += '\\';
				expression += c;
			}
		}
	}
	try {
		fRegex = std::make_shared<std::regex>(expression,
			std::regex::ECMAScript | std::regex::icase);
	} catch (const std::regex_error&) {
		fValid = false;
	}
}


bool
TextFilter::Matches(const std::string& text) const
{
	if (fEmpty)
		return true;
	if (!fValid)
		return false;
	return std::regex_search(text, *fRegex);
}
