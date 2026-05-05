#include "console.h"
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace Console
{
	static std::vector<std::string> s_lines;
	static std::mutex s_mutex;
	static const size_t s_maxLines = 512;

	void Log(const char* fmt, ...)
	{
		char buf[1024];
		va_list args;
		va_start(args, fmt);
		vsnprintf(buf, sizeof(buf), fmt, args);
		va_end(args);
		std::lock_guard<std::mutex> lock(s_mutex);
		s_lines.push_back(buf);
		if (s_lines.size() > s_maxLines)
			s_lines.erase(s_lines.begin());
	}

	void Log(const std::string& line)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		s_lines.push_back(line);
		if (s_lines.size() > s_maxLines)
			s_lines.erase(s_lines.begin());
	}

	void Clear()
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		s_lines.clear();
	}

	std::vector<std::string> GetLines()
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		return s_lines;
	}
}
