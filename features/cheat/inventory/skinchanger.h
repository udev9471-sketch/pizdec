#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <mutex>

struct ScannedSkin {
	int hash;
	uint32_t skin_ptr;
	int skin_id;
	std::string display_name;
};

struct AllSkinEntry {
	int id;
	std::string name;
};

namespace mem { class Memory; }

extern std::vector<ScannedSkin> g_scanned_skins;
extern std::mutex g_scanned_skins_mutex;
extern std::vector<AllSkinEntry> g_all_skins;

void skinchanger_init_all_skins();
void skinchanger_scan_inventory(mem::Memory* mem, size_t unity_base);
void skinchanger_replace_skin(mem::Memory* mem, uint32_t skin_ptr, int new_id);
const char* skinchanger_get_name(int skin_id);
