#include "memory.h"
#include "MinHook.h"
#include <thread>
#include <chrono>

namespace mem
{
	void* Memory::s_vm = nullptr;
	volatile long Memory::s_captured = 0;
	volatile long Memory::s_lock = 0;

	PGMPhysRead_t Memory::s_target_read = nullptr;
	PGMPhysSimpleWriteGCPhys_t Memory::s_target_write = nullptr;
	PGMPhysGCPtr2GCPhys_t Memory::s_target_convert = nullptr;
	VMMGetCpuById_t Memory::s_target_get_cpu = nullptr;

	PGMPhysRead_t Memory::s_orig_read = nullptr;
	PGMPhysSimpleWriteGCPhys_t Memory::s_orig_write = nullptr;
	std::unordered_map<size_t, size_t> Memory::s_pageCache;
	std::mutex Memory::s_cacheMutex;

	Memory::Memory() : m_init(false), m_module(nullptr)
	{
	}

	Memory::~Memory()
	{
		Dispose();
	}

	bool Memory::IsReady() const
	{
		return InterlockedCompareExchange((volatile long*)&s_captured, 0, 0) == 1;
	}

	bool Memory::Init()
	{
		if (m_init)
			return true;

		MH_STATUS status = MH_Initialize();
		if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED)
			return false;

		if (!LoadTargets())
			return false;

		if (!CreateHooks())
			return false;

		m_init = true;
		return true;
	}

	bool Memory::LoadTargets()
	{
		m_module = LoadLibraryA("BstkVMM.dll");
		if (!m_module)
			return false;

		void* ptr_read;
		if (!GetFunction(m_module, "PGMPhysRead", &ptr_read))
			return false;
		s_target_read = (PGMPhysRead_t)ptr_read;

		void* ptr_write;
		if (!GetFunction(m_module, "PGMPhysSimpleWriteGCPhys", &ptr_write))
			return false;
		s_target_write = (PGMPhysSimpleWriteGCPhys_t)ptr_write;

		void* ptr_conv;
		if (!GetFunction(m_module, "PGMPhysGCPtr2GCPhys", &ptr_conv))
			return false;
		s_target_convert = (PGMPhysGCPtr2GCPhys_t)ptr_conv;

		void* ptr_cpu;
		if (!GetFunction(m_module, "VMMGetCpuById", &ptr_cpu))
			return false;
		s_target_get_cpu = (VMMGetCpuById_t)ptr_cpu;

		return true;
	}

	bool Memory::GetFunction(HMODULE mod, const char* name, void** ptr)
	{
		if (!mod || !name || !ptr)
			return false;
		FARPROC addr = GetProcAddress(mod, name);
		if (addr)
		{
			*ptr = (void*)addr;
			return true;
		}
		return false;
	}

	bool Memory::CreateHooks()
	{
		void* org_read;
		if (MH_CreateHook(s_target_read, DetourRead, &org_read) != MH_OK)
			return false;
		s_orig_read = (PGMPhysRead_t)org_read;

		void* org_write;
		if (MH_CreateHook(s_target_write, DetourWrite, &org_write) != MH_OK)
			return false;
		s_orig_write = (PGMPhysSimpleWriteGCPhys_t)org_write;

		if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK)
			return false;
		return true;
	}

	int __cdecl Memory::DetourRead(void* vm, size_t addr, void* buf, size_t size)
	{
		Capture(vm);
		return s_orig_read(vm, addr, buf, size);
	}

	int __cdecl Memory::DetourWrite(void* vm, size_t addr, void* buf, size_t size)
	{
		Capture(vm);
		return s_orig_write(vm, addr, buf, size);
	}

	void Memory::Capture(void* vm)
	{
		if (InterlockedCompareExchange((volatile long*)&s_captured, 0, 0) == 1)
			return;
		while (InterlockedExchange(&s_lock, 1) != 0)
			std::this_thread::yield();
		if (s_captured == 0)
		{
			s_vm = vm;
			InterlockedExchange(&s_captured, 1);
		}
		InterlockedExchange(&s_lock, 0);
	}

	bool Memory::WaitCapture(int timeout)
	{
		auto start = std::chrono::steady_clock::now();
		while (!IsReady())
		{
			auto elapsed = std::chrono::steady_clock::now() - start;
			if (std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() > timeout)
				return false;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return true;
	}

	bool Memory::ToPhys(size_t virt, size_t* phys)
	{
		if (!phys || !s_vm)
			return false;
		*phys = 0;
		for (int i = 0; i < 4; i++)
		{
			void* cpu = s_target_get_cpu(s_vm, i);
			if (!cpu)
				continue;
			size_t tmp = 0;
			if (s_target_convert(cpu, virt, &tmp) == 0)
			{
				*phys = tmp;
				return true;
			}
		}
		return false;
	}

	bool Memory::Translate(size_t virtAddr, size_t* physAddr)
	{
		if (!physAddr || !s_vm || virtAddr == 0)
			return false;
		*physAddr = 0;
		size_t vpn = virtAddr >> 12;
		size_t offset = virtAddr & 0xFFF;
		{
			std::lock_guard<std::mutex> lock(s_cacheMutex);
			auto it = s_pageCache.find(vpn);
			if (it != s_pageCache.end())
			{
				*physAddr = it->second + offset;
				return true;
			}
		}
		for (int retry = 0; retry < 2; retry++)
		{
			for (int i = 0; i < 4; i++)
			{
				void* cpu = s_target_get_cpu(s_vm, i);
				if (!cpu)
					continue;
				size_t tempPhys = 0;
				if (s_target_convert(cpu, virtAddr, &tempPhys) == 0 && tempPhys != 0)
				{
					size_t physPageBase = tempPhys - offset;
					{
						std::lock_guard<std::mutex> lock(s_cacheMutex);
						s_pageCache[vpn] = physPageBase;
					}
					*physAddr = tempPhys;
					return true;
				}
			}
			if (retry == 0)
				std::this_thread::yield();
		}
		return false;
	}

	bool Memory::Read(size_t addr, void* buf, size_t size)
	{
		if (!buf || size == 0 || !IsReady() || addr < 0x10000)
			return false;
		unsigned char* currentBuf = (unsigned char*)buf;
		size_t currentAddr = addr;
		size_t bytesRemaining = size;
		while (bytesRemaining > 0)
		{
			size_t bytesUntilPageBoundary = 0x1000 - (currentAddr & 0xFFF);
			size_t bytesToRead = (bytesRemaining < bytesUntilPageBoundary) ? bytesRemaining : bytesUntilPageBoundary;
			size_t physAddr = 0;
			if (!Translate(currentAddr, &physAddr))
			{
				{
					std::lock_guard<std::mutex> lock(s_cacheMutex);
					s_pageCache.erase(currentAddr >> 12);
				}
				if (!Translate(currentAddr, &physAddr))
					return false;
			}
			if (s_orig_read(s_vm, physAddr, currentBuf, bytesToRead) != 0)
			{
				{
					std::lock_guard<std::mutex> lock(s_cacheMutex);
					s_pageCache.erase(currentAddr >> 12);
				}
				return false;
			}
			bytesRemaining -= bytesToRead;
			currentAddr += bytesToRead;
			currentBuf += bytesToRead;
		}
		return true;
	}

	bool Memory::Write(size_t addr, const void* data, size_t size)
	{
		if (!data || size == 0 || !IsReady() || addr < 0x10000)
			return false;
		const unsigned char* currentData = (const unsigned char*)data;
		size_t currentAddr = addr;
		size_t bytesRemaining = size;
		while (bytesRemaining > 0)
		{
			size_t bytesUntilPageBoundary = 0x1000 - (currentAddr & 0xFFF);
			size_t bytesToWrite = (bytesRemaining < bytesUntilPageBoundary) ? bytesRemaining : bytesUntilPageBoundary;
			size_t physAddr = 0;
			if (!Translate(currentAddr, &physAddr))
			{
				{
					std::lock_guard<std::mutex> lock(s_cacheMutex);
					s_pageCache.erase(currentAddr >> 12);
				}
				if (!Translate(currentAddr, &physAddr))
					return false;
			}
			if (s_orig_write(s_vm, physAddr, (void*)currentData, bytesToWrite) != 0)
			{
				{
					std::lock_guard<std::mutex> lock(s_cacheMutex);
					s_pageCache.erase(currentAddr >> 12);
				}
				return false;
			}
			bytesRemaining -= bytesToWrite;
			currentAddr += bytesToWrite;
			currentData += bytesToWrite;
		}
		return true;
	}

	void Memory::ClearCache()
	{
		std::lock_guard<std::mutex> lock(s_cacheMutex);
		s_pageCache.clear();
	}

	void Memory::Dispose()
	{
		if (!m_init)
			return;
		MH_DisableHook(MH_ALL_HOOKS);
		if (m_module)
		{
			FreeLibrary(m_module);
			m_module = nullptr;
		}
		m_init = false;
	}
}
