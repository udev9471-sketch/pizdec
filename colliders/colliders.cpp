#include "colliders.h"
#include "map_service.h"
#include "console.h"
#include <cstddef>

#include "colliders_embedded.h"

namespace colliders {

	static bool LoadOne(int index, const unsigned char* data, size_t size, const char* name) {
		if (!data || size == 0) return false;
		if (!map_service::LoadMapFromMemory(data, size)) return false;
		Console::Log("[+] colliders: loaded %s from memory (embedded)", name);
		return true;
	}

	bool LoadEmbeddedByIndex(int index) {
		switch (index) {
		case 0: return LoadOne(0, embedded::sandstone_glb, embedded::sandstone_glb_size, "sandstone");
		case 1: return LoadOne(1, embedded::province_glb, embedded::province_glb_size, "province");
		case 2: return LoadOne(2, embedded::dune_glb, embedded::dune_glb_size, "dune");
		case 3: return LoadOne(3, embedded::rust_glb, embedded::rust_glb_size, "rust");
		case 4: return LoadOne(4, embedded::zone7_glb, embedded::zone7_glb_size, "zone7");
		case 5: return LoadOne(5, embedded::breeze_glb, embedded::breeze_glb_size, "breeze");
		case 6: return LoadOne(6, embedded::hanami_glb, embedded::hanami_glb_size, "hanami");
		case 7: return LoadOne(7, embedded::calypso_glb, embedded::calypso_glb_size, "calypso");
		case 8: return LoadOne(8, embedded::hanari_glb, embedded::hanari_glb_size, "hanari");
		case 9: return LoadOne(9, embedded::favelas_glb, embedded::favelas_glb_size, "favelas");
		case 10: return LoadOne(10, embedded::lakeside_glb, embedded::lakeside_glb_size, "lakeside");
		case 11: return LoadOne(11, embedded::arena_glb, embedded::arena_glb_size, "arena");
		default: return false;
		}
	}

}
