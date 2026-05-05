#include "skinchanger.h"
#include "esp.h"
#include "Offset.h"
#include "memory.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <map>

std::vector<ScannedSkin> g_scanned_skins;
std::mutex g_scanned_skins_mutex;
std::vector<AllSkinEntry> g_all_skins;

static const char* SKINS_EMBEDDED =
#include "skins_embedded.inc"
;

static std::map<int, std::string> s_id_to_name;

static void parse_skin_line(const char* line, int& id, std::string& name) {
	id = 0;
	name.clear();
	const char* p = line;
	while (*p && *p >= '0' && *p <= '9') {
		id = id * 10 + (*p - '0');
		p++;
	}
	if (*p == ';') p++;
	while (*p && *p != '\n' && *p != '\r') {
		name += *p;
		p++;
	}
}

void skinchanger_init_all_skins() {
	if (!s_id_to_name.empty()) return;

	const char* p = SKINS_EMBEDDED;
	while (*p) {
		const char* line_start = p;
		while (*p && *p != '\n') p++;
		if (p > line_start) {
			int id = 0;
			std::string name;
			std::string lineStr(line_start, p - line_start);
			parse_skin_line(lineStr.c_str(), id, name);
			if (id > 0 && !name.empty()) {
				s_id_to_name[id] = name;
				g_all_skins.push_back({ id, name });
			}
		}
		if (*p == '\n') p++;
	}

	std::sort(g_all_skins.begin(), g_all_skins.end(), [](const AllSkinEntry& a, const AllSkinEntry& b) {
		return a.name < b.name;
	});
}

const char* skinchanger_get_name(int skin_id) {
	static std::string fallback;
	auto it = s_id_to_name.find(skin_id);
	if (it != s_id_to_name.end()) return it->second.c_str();
	fallback = "Unknown (" + std::to_string(skin_id) + ")";
	return fallback.c_str();
}

void skinchanger_scan_inventory(mem::Memory* mem, size_t unity_base) {
	skinchanger_init_all_skins();
	if (!mem || !mem->IsReady()) return;

	uint32_t bis = esp::get_bolt_inventory_instance(mem, unity_base);
	if (!bis) return;

	uint32_t dict = esp::get_bolt_skins_dict(mem, bis);
	if (!dict) return;

	uint32_t entries = 0;
	if (!mem->Read(dict + 0x0C, &entries, sizeof(entries)) || !entries) return;
	int count = 0;
	if (!mem->Read(dict + 0x10, &count, sizeof(count)) || count <= 0 || count > 10000) return;

	std::vector<ScannedSkin> temp;
	for (int i = 0; i < count; i++) {
		uint32_t entry_addr = entries + 0x10 + (uint32_t)(i * 16);
		uint32_t key = 0, skin_ptr = 0;
		if (!mem->Read(entry_addr + 0x08, &key, sizeof(key))) continue;
		if (!mem->Read(entry_addr + 0x0C, &skin_ptr, sizeof(skin_ptr)) || !skin_ptr) continue;

		int skin_id = 0;
		if (!mem->Read(skin_ptr + 0x8, &skin_id, sizeof(skin_id))) continue;

		ScannedSkin s;
		s.hash = (int)key;
		s.skin_ptr = skin_ptr;
		s.skin_id = skin_id;
		s.display_name = skinchanger_get_name(skin_id);
		temp.push_back(std::move(s));
	}

	std::lock_guard<std::mutex> lock(g_scanned_skins_mutex);
	g_scanned_skins = std::move(temp);
}

void skinchanger_replace_skin(mem::Memory* mem, uint32_t skin_ptr, int new_id) {
	if (!mem || !mem->IsReady() || !skin_ptr) return;
	mem->Write(skin_ptr + 0x8, &new_id, sizeof(new_id));
}
