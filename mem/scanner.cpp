#include "scanner.h"
#include "memory.h"

namespace Scanner
{
	static mem::Memory* s_memory = nullptr;

	void SetMemoryInstance(mem::Memory* memory)
	{
		s_memory = memory;
	}

	static bool Check(size_t addr)
	{
		if (!s_memory || !s_memory->IsReady())
			return false;
		int header = 0;
		if (s_memory->Read(addr, &header, sizeof(header)))
			return header == 0x464C457F; // ELF magic
		return false;
	}

	size_t FindLibUnity()
	{
		const size_t preferred = 0x04000000;

		if (!s_memory || !s_memory->IsReady())
			return 0;

		if (Check(preferred))
			return preferred;

		for (size_t addr = 0x02000000; addr < 0xB0000000; addr += 0x100000)
		{
			if (Check(addr))
				return addr;
		}
		return 0;
	}
}
