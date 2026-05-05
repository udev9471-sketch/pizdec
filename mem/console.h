#pragma once

#include <string>
#include <vector>

namespace Console
{
	void Log(const char* fmt, ...);
	void Log(const std::string& line);
	void Clear();
	std::vector<std::string> GetLines();
}
