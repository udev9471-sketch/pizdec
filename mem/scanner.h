#pragma once

#include <cstddef>

namespace mem
{
	class Memory;
}

namespace Scanner
{
	void SetMemoryInstance(mem::Memory* memory);
	size_t FindLibUnity();
}
