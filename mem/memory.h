#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstddef>
#include <unordered_map>
#include <mutex>

namespace mem
{
	// Function pointer types for BstkVMM.dll
	typedef int(__cdecl* PGMPhysRead_t)(void* vm, size_t addr, void* buf, size_t size);
	typedef int(__cdecl* PGMPhysSimpleWriteGCPhys_t)(void* vm, size_t addr, void* buf, size_t size);
	typedef int(__cdecl* PGMPhysGCPtr2GCPhys_t)(void* cpu, size_t virt, size_t* phys);
	typedef void*(__cdecl* VMMGetCpuById_t)(void* vm, int id);

	class Memory
	{
	private:
		static void* s_vm;
		static volatile long s_captured;
		static volatile long s_lock;
		bool m_init;

		static PGMPhysRead_t s_target_read;
		static PGMPhysSimpleWriteGCPhys_t s_target_write;
		static PGMPhysGCPtr2GCPhys_t s_target_convert;
		static VMMGetCpuById_t s_target_get_cpu;

		static PGMPhysRead_t s_orig_read;
		static PGMPhysSimpleWriteGCPhys_t s_orig_write;

		HMODULE m_module;

		static std::unordered_map<size_t, size_t> s_pageCache;
		static std::mutex s_cacheMutex;

		static int __cdecl DetourRead(void* vm, size_t addr, void* buf, size_t size);
		static int __cdecl DetourWrite(void* vm, size_t addr, void* buf, size_t size);
		static void Capture(void* vm);

		bool LoadTargets();
		bool GetFunction(HMODULE mod, const char* name, void** ptr);
		bool CreateHooks();
		bool ToPhys(size_t virt, size_t* phys);
		bool Translate(size_t virtAddr, size_t* physAddr);

	public:
		Memory();
		~Memory();

		bool IsReady() const;
		bool Init();
		bool WaitCapture(int timeout = 3000);
		bool Read(size_t addr, void* buf, size_t size);
		bool Write(size_t addr, const void* data, size_t size);
		void Dispose();
		void ClearCache();
	};
}
