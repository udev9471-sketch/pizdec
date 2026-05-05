#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "esp.h"
#include "Offset.h"
#include "memory.h"
#include "console.h"
#include "map_service.h"
#include "triggerbot.h"
#include "misc.h"
#include "imgui.h"
#include "clipper2/clipper.h"
#include "clipper2/clipper.triangulation.h"
#include "glow_shader.h"
#include "overlay.h"
#include "menu.h"
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cfloat>
#include <chrono>
#include <algorithm>
#include <vector>
#include <string>
#include <map>
#include <unordered_set>
#include <cctype>
#include <cstring>

using namespace Clipper2Lib;

namespace esp
{
	static std::map<uint32_t, void*> s_avatar_cache;
	static std::vector<glow_vertex> s_glow_triangles;
	static std::unordered_set<uint32_t> s_avatar_failed;
	static std::map<uint32_t, int> s_prev_health;
	static std::map<uint32_t, float> s_display_hp;
	static std::map<uint32_t, float> s_display_armor;
	static const float s_bar_anim_speed = 8.f; // скорость анимации баров при изменении HP/armor

	static void utf16_to_utf8(uint16_t c, std::string& out)
	{
		if (c < 0x80)
			out += (char)c;
		else if (c < 0x800)
		{
			out += (char)(0xC0 | (c >> 6));
			out += (char)(0x80 | (c & 0x3F));
		}
		else if (c < 0xD800 || c > 0xDFFF)
		{
			out += (char)(0xE0 | (c >> 12));
			out += (char)(0x80 | ((c >> 6) & 0x3F));
			out += (char)(0x80 | (c & 0x3F));
		}
	}

	static bool read_unity_string(mem::Memory* mem, uint32_t string_ptr, std::string& out)
	{
		if (!string_ptr || !mem) return false;
		int32_t length = 0;
		if (!mem->Read(string_ptr + 0x8, &length, sizeof(length))) return false;
		if (length <= 0 || length > 64) return false;
		std::vector<char16_t> buf((size_t)length);
		if (!mem->Read(string_ptr + 0xC, buf.data(), (size_t)length * sizeof(char16_t))) return false;
		out.clear();
		for (int i = 0; i < length; i++)
			utf16_to_utf8(buf[i], out);
		return true;
	}

	static const char* get_weapon_icon_by_id(int id)
	{
		switch (id) {
		case 11: return "D";
		case 12: return "G";
		case 13: return "E";
		case 15: return "A";
		case 16: return "H";
		case 17: return "C";
		case 18: return "B";
		case 32: return "L";
		case 33: return "I";
		case 34: return "N";
		case 35: return "P";
		case 36: return "M";
		case 37: return "K";
		case 42: return "Q";
		case 43: return "T";
		case 44: return "W";
		case 45: return "V";
		case 46: return "S";
		case 47: return "U";
		case 48: return "R";
		case 49: return "Q";
		case 51: return "Z";
		case 52: return "a";
		case 53: return "X";
		case 54: return "a";
		case 62: return "b";
		case 63: return "c";
		case 64: return "g";
		case 65: return "e";
		case 70: return "[";
		case 71: return "1";
		case 72: return "4";
		case 73: return "7";
		case 75: return "8";
		case 77: return "2";
		case 78: return "3";
		case 79: return "0";
		case 80: return "7";
		case 81: return "9";
		case 82: return "6";
		case 83: return "]";
		case 85: return "4";
		case 86: return "4";
		case 88: return "7";
		case 91: return "j";
		case 92: return "k";
		case 93: return "i";
		case 94: return "n";
		case 95: return "n";
		case 100: return "o";
		default: return nullptr;
		}
	}

	// Смок: id 92 (иконка "k") — по логу; плюс id 70 с иконкой "["
	static const char* get_weapon_icon_by_name(const char* weapon_name)
	{
		if (!weapon_name || weapon_name[0] == '\0') return nullptr;
		std::string name(weapon_name);
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		if (name.find("g22") != std::string::npos) return get_weapon_icon_by_id(11);
		if (name.find("usp") != std::string::npos) return get_weapon_icon_by_id(12);
		if (name.find("p350") != std::string::npos) return get_weapon_icon_by_id(13);
		if (name.find("desert") != std::string::npos || name.find("eagle") != std::string::npos || name.find("deagle") != std::string::npos) return get_weapon_icon_by_id(15);
		if (name.find("tec") != std::string::npos) return get_weapon_icon_by_id(16);
		if (name.find("f/s") != std::string::npos || name.find("fs") != std::string::npos) return get_weapon_icon_by_id(17);
		if (name.find("beretta") != std::string::npos) return get_weapon_icon_by_id(18);
		if (name.find("ump") != std::string::npos) return get_weapon_icon_by_id(32);
		if (name.find("akimbo") != std::string::npos && name.find("uzi") != std::string::npos) return get_weapon_icon_by_id(33);
		if (name.find("mp7") != std::string::npos) return get_weapon_icon_by_id(34);
		if (name.find("p90") != std::string::npos) return get_weapon_icon_by_id(35);
		if (name.find("mp5") != std::string::npos) return get_weapon_icon_by_id(36);
		if (name.find("mac10") != std::string::npos || name.find("mac-10") != std::string::npos) return get_weapon_icon_by_id(37);
		if (name.find("val") != std::string::npos) return get_weapon_icon_by_id(42);
		if (name.find("m4a1") != std::string::npos) return get_weapon_icon_by_id(43);
		if (name.find("akr") != std::string::npos && name.find("12") == std::string::npos) return get_weapon_icon_by_id(44);
		if (name.find("akr12") != std::string::npos || (name.find("akr") != std::string::npos && name.find("12") != std::string::npos)) return get_weapon_icon_by_id(45);
		if (name.find("m40") != std::string::npos) return get_weapon_icon_by_id(52);
		if (name.find("m110") != std::string::npos) return get_weapon_icon_by_id(53);
		if (name.find("m4") != std::string::npos || name == "m4") return get_weapon_icon_by_id(46);
		if (name.find("m16") != std::string::npos) return get_weapon_icon_by_id(47);
		if (name.find("famas") != std::string::npos) return get_weapon_icon_by_id(48);
		if (name.find("fn fal") != std::string::npos || name.find("fal") != std::string::npos) return get_weapon_icon_by_id(49);
		if (name.find("awm") != std::string::npos) return get_weapon_icon_by_id(51);
		if (name.find("mallard") != std::string::npos) return get_weapon_icon_by_id(54);
		if (name.find("sm1014") != std::string::npos || name.find("m1014") != std::string::npos) return get_weapon_icon_by_id(62);
		if (name.find("fabm") != std::string::npos) return get_weapon_icon_by_id(63);
		if (name.find("m60") != std::string::npos) return get_weapon_icon_by_id(64);
		if (name.find("spas") != std::string::npos) return get_weapon_icon_by_id(65);
		if (name.find("knife") != std::string::npos && name.find("bayonet") == std::string::npos &&
			name.find("karambit") == std::string::npos && name.find("butterfly") == std::string::npos &&
			name.find("flip") == std::string::npos && name.find("kunai") == std::string::npos &&
			name.find("scorpion") == std::string::npos && name.find("tanto") == std::string::npos &&
			name.find("dual") == std::string::npos && name.find("kukri") == std::string::npos &&
			name.find("stiletto") == std::string::npos && name.find("mantis") == std::string::npos &&
			name.find("fang") == std::string::npos && name.find("sting") == std::string::npos) return get_weapon_icon_by_id(70);
		if (name.find("bayonet") != std::string::npos) return get_weapon_icon_by_id(71);
		if (name.find("karambit") != std::string::npos) return get_weapon_icon_by_id(72);
		if (name.find("kommando") != std::string::npos) return get_weapon_icon_by_id(73);
		if (name.find("butterfly") != std::string::npos) return get_weapon_icon_by_id(75);
		if (name.find("flip") != std::string::npos) return get_weapon_icon_by_id(77);
		if (name.find("kunai") != std::string::npos) return get_weapon_icon_by_id(78);
		if (name.find("scorpion") != std::string::npos) return get_weapon_icon_by_id(79);
		if (name.find("tanto") != std::string::npos) return get_weapon_icon_by_id(80);
		if (name.find("dual") != std::string::npos && name.find("dagger") != std::string::npos) return get_weapon_icon_by_id(81);
		if (name.find("kukri") != std::string::npos) return get_weapon_icon_by_id(82);
		if (name.find("stiletto") != std::string::npos) return get_weapon_icon_by_id(83);
		if (name.find("mantis") != std::string::npos) return get_weapon_icon_by_id(85);
		if (name.find("fang") != std::string::npos) return get_weapon_icon_by_id(86);
		if (name.find("sting") != std::string::npos) return get_weapon_icon_by_id(88);
		if (name.find("he") != std::string::npos || name.find("grenade") != std::string::npos) {
			if (name.find("smoke") == std::string::npos && name.find("flash") == std::string::npos &&
				name.find("molotov") == std::string::npos && name.find("thermite") == std::string::npos &&
				name.find("incendiary") == std::string::npos) return get_weapon_icon_by_id(91);
		}
		if (name.find("smoke") != std::string::npos) return get_weapon_icon_by_id(92);
		if (name.find("flash") != std::string::npos) return get_weapon_icon_by_id(93);
		if (name.find("molotov") != std::string::npos) return get_weapon_icon_by_id(94);
		if (name.find("thermite") != std::string::npos || name.find("incendiary") != std::string::npos) return get_weapon_icon_by_id(95);
		if (name.find("bomb") != std::string::npos || name.find("c4") != std::string::npos) return get_weapon_icon_by_id(100);
		return nullptr;
	}

	uint32_t g_player_manager = 0;
	uint32_t g_local_player   = 0;
	uint32_t g_cached_dict    = 0;
	float g_view_matrix[16] = { 0 };
	bool g_matrix_valid = false;
	std::vector<PlayerData> g_players;
	bool g_esp_enabled = true;
	bool g_esp_box = true;
	bool g_esp_hp = false;
	bool g_esp_name = false;
	bool g_esp_skeleton = false;
	float g_esp_color_skeleton[4] = { 1.f, 1.f, 1.f, 1.f };
	static const float g_skeleton_thickness = 1.5f;
	bool g_esp_weapon = false;
	bool g_esp_armor = false;
	bool g_esp_avatar = false;
	float g_esp_color_box[4] = { 1.f, 1.f, 1.f, 1.f };
	float g_esp_color_name[4] = { 1.f, 1.f, 1.f, 1.f };
	float g_esp_color_hp_full[4] = { 0.69f, 1.f, 0.31f, 1.f };
	float g_esp_color_hp_low[4] = { 1.f, 0.2f, 0.31f, 1.f };
	float g_esp_color_armor[4] = { 0.4f, 0.55f, 0.9f, 1.f };
	float g_esp_color_armor_low[4] = { 0.2f, 0.35f, 0.7f, 1.f };
	float g_esp_color_weapon[4] = { 1.f, 1.f, 1.f, 1.f };

	bool g_esp_hitbox_outline_fill = false;
	float g_esp_color_hitbox_fill[4] = { 1.f, 1.f, 1.f, 1.f };
	float g_esp_color_hitbox_fill_bottom[4] = { 1.f, 1.f, 1.f, 1.f };
	bool g_esp_hitbox_glow = false;
	float g_esp_glow_color[4] = { 1.f, 1.f, 1.f, 1.f };
	float g_esp_glow_radius = 30.f;

	bool g_aimbot_enabled = false;
	float g_aimbot_fov = 90.f;
	bool g_aimbot_fov_enabled = true;
	bool g_aimbot_fov_display = true;
	int g_aimbot_key = VK_XBUTTON2;  // M5
	int g_aimbot_mode = 0;            // 0 = Hold, 1 = Toggle
	int g_aimbot_target = 0;          // 0 = Head, 1 = Body, 2 = Legs
	// Визибл-чек по коллайдерам для аимбота (по умолчанию выключен, включается чекбоксом в меню)
	bool g_aimbot_visible_check = false;
	// Return aim длительность наведения (мс). 0 = выкл (постоянное наведение).
	float g_aimbot_return_ms = 0.0f;
	// Anti-aim включён/выключен.
	bool g_antiaim_enabled = false;
	// Амплитуда дёргания камеры по pitch (в градусах).
	float g_antiaim_pitch_amp = 1.5f;
	// Амплитуда дёргания камеры по yaw (в градусах).
	float g_antiaim_yaw_amp = 1.5f;
	float g_aimbot_smooth = 0.5f;    // 0..1 smooth (ттп)
	ImFont* g_esp_font_name = nullptr;
	ImFont* g_esp_font_hp = nullptr;
	ImFont* g_esp_font_weapons = nullptr;

	bool world_to_screen(const float* pos, float* out, const float* matrix, float width, float height)
	{
		float x = pos[0] * matrix[0] + pos[1] * matrix[4] + pos[2] * matrix[8] + matrix[12];
		float y = pos[0] * matrix[1] + pos[1] * matrix[5] + pos[2] * matrix[9] + matrix[13];
		float w = pos[0] * matrix[3] + pos[1] * matrix[7] + pos[2] * matrix[11] + matrix[15];
		if (w < 0.01f) return false;
		float inv_w = 1.0f / w;
		x *= inv_w;
		y *= inv_w;
		out[0] = (width * 0.5f) + (x * width * 0.5f);
		out[1] = (height * 0.5f) - (y * height * 0.5f);
		return true;
	}

	// Как в ааа: коррекция скелета по бедрам — если таз далеко от игрока, сдвигаем весь скелет к (p.x, p.y, p.z)
	static void skeleton_correct_by_hip(PlayerData& p_draw)
	{
		Skeleton& skel = p_draw.skeleton;
		if (skel.Hip.position[0] == 0 && skel.Hip.position[1] == 0 && skel.Hip.position[2] == 0) return;
		float dx = (std::abs)(skel.Hip.position[0] - p_draw.x);
		float dy = (std::abs)(skel.Hip.position[1] - p_draw.y);
		float dz = (std::abs)(skel.Hip.position[2] - p_draw.z);
		if (dx <= 0.23f && dz <= 0.23f && dy <= 1.1f) return;
		float offset_x = p_draw.x - skel.Hip.position[0];
		float offset_y = p_draw.y - skel.Hip.position[1] + 0.9f;
		float offset_z = p_draw.z - skel.Hip.position[2];
		Transform* bones[] = {
			&skel.Head, &skel.Neck, &skel.Spine, &skel.LeftShoulder, &skel.LeftUpperarm,
			&skel.LeftForearm, &skel.LeftHand, &skel.RightShoulder, &skel.RightUpperarm,
			&skel.RightForearm, &skel.RightHand, &skel.Hip, &skel.LeftUpLeg, &skel.LeftLeg,
			&skel.LeftFoot, &skel.LeftToeBase, &skel.RightUpLeg, &skel.RightLeg,
			&skel.RightFoot, &skel.RightToeBase
		};
		for (int i = 0; i < 20; i++)
		{
			if (bones[i]->position[0] != 0 || bones[i]->position[1] != 0 || bones[i]->position[2] != 0)
			{
				bones[i]->position[0] += offset_x;
				bones[i]->position[1] += offset_y;
				bones[i]->position[2] += offset_z;
			}
		}
		for (int i = 0; i < ESP_MAX_BONE_COUNT; i++)
		{
			if (p_draw.skeleton_data.valid[i])
			{
				p_draw.skeleton_data.bones[i][0] += offset_x;
				p_draw.skeleton_data.bones[i][1] += offset_y;
				p_draw.skeleton_data.bones[i][2] += offset_z;
			}
		}
	}

	// --- Hitbox (перенос из ааа): каркас OBB и капсул ---
	static inline Vec3 vec3(float x, float y, float z) { Vec3 v = { x, y, z }; return v; }
	static inline Vec3 quat_mul_vec3(const Quat& q, Vec3 v) {
		float x = q.x * 2.f, y = q.y * 2.f, z = q.z * 2.f;
		float xx = q.x * x, yy = q.y * y, zz = q.z * z, xy = q.x * y, xz = q.x * z, yz = q.y * z;
		float wx = q.w * x, wy = q.w * y, wz = q.w * z;
		return vec3(
			(1.f - (yy + zz)) * v.x + (xy - wz) * v.y + (xz + wy) * v.z,
			(xy + wz) * v.x + (1.f - (xx + zz)) * v.y + (yz - wx) * v.z,
			(xz - wy) * v.x + (yz + wx) * v.y + (1.f - (xx + yy)) * v.z
		);
	}
	static bool world_to_screen_vec3(const float* matrix, float width, float height, Vec3 pos, ImVec2& out) {
		float s[2];
		float p[3] = { pos.x, pos.y, pos.z };
		if (!world_to_screen(p, s, matrix, width, height)) return false;
		out.x = s[0]; out.y = s[1]; return true;
	}

	// Как в ааа: голова — капсула с двумя кружками и закруглениями
	static const float g_head_radius = 0.100f;
	static const float g_head_height = 0.300f;
	static const float g_head_offset_y = 0.100f;

	struct HitboxDef { int bone; int type; Vec3 center; Vec3 size; int direction; };
	static const HitboxDef g_hitboxDefs[] = {
		{0, 1, {0.0000f, 0.1000f, 0.0000f}, {0.115f, 0.23f, 0.115f}, 1},
		{1, 1, {0.0000f, 0.0560f, -0.0230f}, {0.0776f, 0.1934f, 0.0776f}, 1},
		{3, 0, {0.0000f, -0.0100f, 0.0014f}, {0.3254f, 0.1884f, 0.2497f}, 0},
		{4, 0, {0.0000f, 0.1167f, 0.0013f}, {0.3654f, 0.2567f, 0.2315f}, 0},
		{5, 1, {-0.0933f, -0.0125f, 0.0000f}, {0.0926f, 0.2486f, 0.0926f}, 0},
		{6, 1, {-0.1420f, 0.0000f, 0.0000f}, {0.0700f, 0.3124f, 0.0700f}, 0},
		{7, 1, {-0.1141f, 0.0000f, -0.0000f}, {0.0600f, 0.3460f, 0.0600f}, 0},
		{8, 0, {-0.0466f, -0.0140f, -0.0090f}, {0.1511f, 0.0798f, 0.0994f}, 0},
		{9, 1, {0.0933f, 0.0162f, -0.0000f}, {0.0926f, 0.2486f, 0.0926f}, 0},
		{10, 1, {0.1141f, -0.0000f, -0.0001f}, {0.0600f, 0.3460f, 0.0600f}, 0},
		{11, 1, {0.1420f, -0.0000f, -0.0000f}, {0.0700f, 0.3124f, 0.0700f}, 0},
		{12, 0, {0.0466f, 0.0186f, 0.0090f}, {0.1511f, 0.0798f, 0.0994f}, 0},
		{13, 0, {0.0000f, 0.0000f, 0.0002f}, {0.3390f, 0.1367f, 0.2543f}, 0},
		{14, 1, {-0.2156f, 0.0067f, 0.0103f}, {0.0980f, 0.5744f, 0.0980f}, 0},
		{15, 1, {-0.2059f, -0.0079f, 0.0000f}, {0.0830f, 0.5760f, 0.0830f}, 0},
		{17, 0, {0.0419f, 0.0227f, -0.0019f}, {0.2887f, 0.0876f, 0.1218f}, 0},
		{18, 1, {0.2156f, 0.0067f, -0.0103f}, {0.0980f, 0.5744f, 0.0980f}, 0},
		{19, 1, {0.2059f, -0.0079f, 0.0000f}, {0.0830f, 0.5760f, 0.0830f}, 0},
		{21, 0, {-0.0374f, -0.0299f, 0.0025f}, {0.2887f, 0.0876f, 0.1218f}, 0},
	};

	HitboxData get_real_hitboxes(const SkeletonData& skeleton) {
		HitboxData data = {};
		if (!skeleton.has_data) return data;
		const int numDefs = (int)(sizeof(g_hitboxDefs) / sizeof(g_hitboxDefs[0]));
		for (int i = 0; i < numDefs && data.count < ESP_MAX_HITBOX_COUNT; i++) {
			const HitboxDef& def = g_hitboxDefs[i];
			if (def.bone < 0 || def.bone >= ESP_MAX_BONE_COUNT || !skeleton.valid[def.bone]) continue;
			Hitbox& hb = data.hitboxes[data.count];
			hb.bone = def.bone;
			hb.type = def.type;
			hb.center = def.center;
			hb.size = def.size;
			hb.direction = def.direction;
			if (def.bone == 0) {
				hb.size.x = g_head_radius;
				hb.size.z = g_head_radius;
				hb.size.y = g_head_height;
				hb.center.y = g_head_offset_y;
			}
			hb.valid = true;
			data.count++;
		}
		data.has_data = (data.count > 0);
		return data;
	}

	// --- Triggerbot: ray vs hitboxes + map visibility (1:1 chams) ---
	static bool IntersectRayCapsule(Vec3 o, Vec3 d, Vec3 a, Vec3 b, float r, float& t) {
		t = -1.f;
		Vec3 ba = b - a, oa = o - a;
		float baba = vec3_dot(ba, ba);
		float bard = vec3_dot(ba, d);
		float baoa = vec3_dot(ba, oa);
		float rdoa = vec3_dot(d, oa);
		float oaoa = vec3_dot(oa, oa);
		float aa = baba - bard * bard;
		float bb = baba * rdoa - baoa * bard;
		float cc = baba * oaoa - baoa * baoa - r * r * baba;
		float h = bb * bb - aa * cc;
		if (h >= 0.0f) {
			float tempT = (-bb - std::sqrt(h)) / aa;
			float y = baoa + tempT * bard;
			if (y > 0.0f && y < baba) {
				t = tempT;
				return true;
			}
			Vec3 oc = (y <= 0.0f) ? oa : (o - b);
			float b2 = vec3_dot(d, oc);
			float c2 = vec3_dot(oc, oc) - r * r;
			float discr = b2 * b2 - c2;
			if (discr >= 0.0f) {
				t = -b2 - std::sqrt(discr);
				return t > 0.0f;
			}
		}
		return false;
	}
	static bool IntersectRayOBB(Vec3 rayOrigin, Vec3 rayDir, Vec3 boxCenter, const Quat& boxRot, Vec3 halfExtents, float& t) {
		Quat invRot = { -boxRot.x, -boxRot.y, -boxRot.z, boxRot.w };
		Vec3 localO = quat_mul_vec3(invRot, rayOrigin - boxCenter);
		Vec3 localD = quat_mul_vec3(invRot, rayDir);
		float tmin = -1e9f, tmax = 1e9f;
		const float* o = &localO.x;
		const float* d = &localD.x;
		const float* h = &halfExtents.x;
		for (int i = 0; i < 3; i++) {
			if (std::fabs(d[i]) < 1e-7f) {
				if (o[i] < -h[i] || o[i] > h[i]) return false;
				continue;
			}
			float t1 = (-h[i] - o[i]) / d[i], t2 = (h[i] - o[i]) / d[i];
			if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
			if (t1 > tmin) tmin = t1;
			if (t2 < tmax) tmax = t2;
			if (tmin > tmax || tmax < 0.0f) return false;
		}
		t = (tmin > 0.0f) ? tmin : tmax;
		return t > 0.0f;
	}
	static const int s_triggerbot_exclude_bones[] = { 7, 8, 11, 12 };
	static const int s_triggerbot_exclude_count = (int)(sizeof(s_triggerbot_exclude_bones) / sizeof(s_triggerbot_exclude_bones[0]));

	static float GetHitboxIntersectionDistance(Vec3 rayOrigin, Vec3 rayDir, const HitboxData& hitboxes, const SkeletonData& skel, const int* excludeBones, int excludeCount) {
		auto is_excluded = [excludeBones, excludeCount](int bone) {
			for (int k = 0; k < excludeCount; k++) if (excludeBones[k] == bone) return true;
			return false;
		};
		float minHit = FLT_MAX;
		bool hitAny = false;
		for (int i = 0; i < hitboxes.count; i++) {
			const Hitbox& hb = hitboxes.hitboxes[i];
			if (!hb.valid) continue;
			if (hb.bone < 0 || hb.bone >= ESP_MAX_BONE_COUNT || !skel.valid[hb.bone]) continue;
			if (excludeBones && is_excluded(hb.bone)) continue;
			Vec3 bonePos = { skel.bones[hb.bone][0], skel.bones[hb.bone][1], skel.bones[hb.bone][2] };
			Quat boneRot = skel.boneRotations[hb.bone];
			Vec3 worldCenter = bonePos + quat_mul_vec3(boneRot, hb.center);
			float hitT = -1.f;
			if (hb.type == 0) {
				Vec3 half = vec3(hb.size.x * 0.5f, hb.size.y * 0.5f, hb.size.z * 0.5f);
				if (IntersectRayOBB(rayOrigin, rayDir, worldCenter, boneRot, half, hitT)) {}
			} else {
				Vec3 localUp = (hb.direction == 0) ? vec3(1, 0, 0) : ((hb.direction == 1) ? vec3(0, 1, 0) : vec3(0, 0, 1));
				Vec3 up = quat_mul_vec3(boneRot, localUp);
				float cylinderLen = (hb.size.y - (hb.size.x * 2.0f)) > 0.0f ? (hb.size.y - (hb.size.x * 2.0f)) : 0.0f;
				float halfLen = cylinderLen * 0.5f;
				Vec3 p1 = worldCenter - (up * halfLen);
				Vec3 p2 = worldCenter + (up * halfLen);
				if (IntersectRayCapsule(rayOrigin, rayDir, p1, p2, hb.size.x, hitT)) {}
			}
			if (hitT > 0.0f && hitT < minHit) {
				minHit = hitT;
				hitAny = true;
			}
		}
		return hitAny ? minHit : -1.0f;
	}
	static const std::vector<std::string>& GetPenetrableMaterialSubstrings() {
		static const std::vector<std::string> sandstone = { };
		static const std::vector<std::string> province = sandstone;
		static const std::vector<std::string> dune = {
			"mesh_963", "mesh_805", "mesh_961", "mesh_796", "mesh_962", "mesh_811", "mesh_802", "mesh_964"
		};
		static const std::vector<std::string> breeze = { "mesh_1510", "mesh_1619", "mesh_1601" };
		static const std::vector<std::string> hanami = { "mesh_824 atlas_2", "mesh_825 atlas_6" };
		static const std::vector<std::string> rust = { "Mesh_732.004 13_atlas.001", "Mesh_735.004 13_atlas.001" };
		int idx = (map_service::g_collider_map_index >= 0 && map_service::g_collider_map_index < map_service::g_collider_map_count) ? map_service::g_collider_map_index : 0;
		if (idx == 6) return hanami;
		if (idx == 5) return breeze;
		if (idx == 3) return rust;
		if (idx == 2) return dune;
		if (idx == 1) return province;
		return sandstone;
	}
	static void matrix4_inv(const float* m, float* out) {
		float inv[16];
		inv[0]  =  m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
		inv[1]  = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
		inv[2]  =  m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
		inv[3]  = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
		inv[4]  = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
		inv[5]  =  m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
		inv[6]  = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
		inv[7]  =  m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
		inv[8]  =  m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
		inv[9]  = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
		inv[10] =  m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
		inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
		inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
		inv[13] =  m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
		inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
		inv[15] =  m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];
		float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
		if (std::fabs(det) < 1e-10f) { for (int i = 0; i < 16; i++) out[i] = (i % 5 == 0) ? 1.0f : 0.0f; return; }
		float invDet = 1.0f / det;
		for (int i = 0; i < 16; i++) out[i] = inv[i] * invDet;
	}

	bool GetRayFromScreenCenter(const float* viewProj, Vec3& origin, Vec3& dir) {
		float inv[16];
		matrix4_inv(viewProj, inv);
		float cn[4] = { 0, 0, 0, 1 };
		float cf[4] = { 0, 0, 1, 1 };
		float wn[4], wf[4];
		for (int i = 0; i < 4; i++) {
			wn[i] = inv[i]*cn[0] + inv[4+i]*cn[1] + inv[8+i]*cn[2] + inv[12+i]*cn[3];
			wf[i] = inv[i]*cf[0] + inv[4+i]*cf[1] + inv[8+i]*cf[2] + inv[12+i]*cf[3];
		}
		if (std::fabs(wn[3]) < 1e-8f || std::fabs(wf[3]) < 1e-8f) return false;
		float invWn = 1.0f / wn[3], invWf = 1.0f / wf[3];
		origin.x = wn[0] * invWn; origin.y = wn[1] * invWn; origin.z = wn[2] * invWn;
		Vec3 farPt = { wf[0] * invWf, wf[1] * invWf, wf[2] * invWf };
		dir.x = farPt.x - origin.x; dir.y = farPt.y - origin.y; dir.z = farPt.z - origin.z;
		float len = std::sqrt(dir.x*dir.x + dir.y*dir.y + dir.z*dir.z);
		if (len < 1e-6f) return false;
		dir.x /= len; dir.y /= len; dir.z /= len;
		return true;
	}

	const PlayerData* GetEntityInCrosshairWithMapCheck(const Vec3& rayOrigin, const Vec3& rayDir, float maxWallDist,
		const std::vector<PlayerData>& players, uint8_t local_team) {
		(void)maxWallDist;
		if (!map_service::g_loaded) return nullptr;
		// Стоим в упор к стене — не стрелять через неё (иначе при t стены < 0.4 м её не видят RaycastWall* и триггер стреляет)
		MapVector3 o(rayOrigin.x, rayOrigin.y, rayOrigin.z);
		MapVector3 d(rayDir.x, rayDir.y, rayDir.z);
		float wallInFace = map_service::RaycastWallClosest(o, d, 0.5f);
		if (wallInFace < FLT_MAX && wallInFace <= 0.5f)
			return nullptr;
		const std::vector<std::string>& penetrable = GetPenetrableMaterialSubstrings();
		static const char* boxNames[] = { "Mesh_1573", "Mesh_1576", "Mesh_1451", "Mesh_1574" };
		const float box_margin = 0.45f;
		// Кэш AABB коробок, чтобы не дергать GetColliderAABB каждый кадр (из-за этого плавал ESP при прицеле через коробку)
		static MapVector3 s_boxMin[4], s_boxMax[4];
		static int s_boxCacheMapIndex = -1;
		if (s_boxCacheMapIndex != map_service::g_collider_map_index) {
			s_boxCacheMapIndex = map_service::g_collider_map_index;
			for (int b = 0; b < 4; b++)
				map_service::GetColliderAABB(boxNames[b], &s_boxMin[b], &s_boxMax[b]);
		}
		float closestEnemyDist = FLT_MAX;
		const PlayerData* bestTarget = nullptr;
		for (const auto& p : players) {
			if (!p.is_valid || !p.has_skeleton) continue;
			if (p.base == g_local_player) continue;
			if (p.team != 0 && p.team == local_team) continue;
			if (p.health < 1) continue;
			HitboxData hitboxes = get_real_hitboxes(p.skeleton_data);
			if (!hitboxes.has_data) continue;
			float hitDist = GetHitboxIntersectionDistance(rayOrigin, rayDir, hitboxes, p.skeleton_data, s_triggerbot_exclude_bones, s_triggerbot_exclude_count);
			if (hitDist <= 0.0f || hitDist >= closestEnemyDist) continue;
			MapVector3 o2(rayOrigin.x, rayOrigin.y, rayOrigin.z);
			MapVector3 d2(rayDir.x, rayDir.y, rayDir.z);
			float wallT = map_service::RaycastWallExcluding(o2, d2, hitDist - 0.02f, penetrable);
			if (wallT < FLT_MAX && wallT < hitDist - 0.05f) {
				// Между нами и противником что-то есть. Исключение: если это коробка (Mesh_1573/1576/1451/1574) и противник в упор к ней
				std::string hitName;
				float closestT = map_service::RaycastClosestWithName(o2, d2, hitDist - 0.02f, &hitName);
				if (closestT >= hitDist - 0.05f) continue;
				std::string nameLower = hitName;
				for (char& c : nameLower) c = (char)std::tolower((unsigned char)c);
				int boxIdx = -1;
				if (nameLower.find("mesh_1573") != std::string::npos) boxIdx = 0;
				else if (nameLower.find("mesh_1576") != std::string::npos) boxIdx = 1;
				else if (nameLower.find("mesh_1451") != std::string::npos) boxIdx = 2;
				else if (nameLower.find("mesh_1574") != std::string::npos) boxIdx = 3;
				if (boxIdx < 0) continue;
				const MapVector3& boxMin = s_boxMin[boxIdx], &boxMax = s_boxMax[boxIdx];
				float px = p.x, py = p.y, pz = p.z;
				if (px < boxMin.x - box_margin || px > boxMax.x + box_margin ||
				    py < boxMin.y - box_margin || py > boxMax.y + box_margin ||
				    pz < boxMin.z - box_margin || pz > boxMax.z + box_margin)
					continue;
			}
			closestEnemyDist = hitDist;
			bestTarget = &p;
		}
		return bestTarget;
	}

	static void draw_hitbox_obbs(ImDrawList* draw, const float* matrix, float screen_w, float screen_h, Vec3 pos, const Quat& rot, Vec3 center, Vec3 size, ImU32 col) {
		Vec3 halfSize = vec3(size.x * 0.5f, size.y * 0.5f, size.z * 0.5f);
		Vec3 corners[8] = {
			vec3(-halfSize.x, -halfSize.y, -halfSize.z), vec3(halfSize.x, -halfSize.y, -halfSize.z),
			vec3(halfSize.x, halfSize.y, -halfSize.z), vec3(-halfSize.x, halfSize.y, -halfSize.z),
			vec3(-halfSize.x, -halfSize.y, halfSize.z), vec3(halfSize.x, -halfSize.y, halfSize.z),
			vec3(halfSize.x, halfSize.y, halfSize.z), vec3(-halfSize.x, halfSize.y, halfSize.z)
		};
		ImVec2 screenCorners[8];
		bool visible[8];
		for (int i = 0; i < 8; i++) {
			Vec3 worldCorner = pos + quat_mul_vec3(rot, center + corners[i]);
			visible[i] = world_to_screen_vec3(matrix, screen_w, screen_h, worldCorner, screenCorners[i]);
		}
		auto draw_line = [&](int i, int j) {
			if (visible[i] && visible[j]) draw->AddLine(screenCorners[i], screenCorners[j], col, 1.0f);
		};
		draw_line(0, 1); draw_line(1, 2); draw_line(2, 3); draw_line(3, 0);
		draw_line(4, 5); draw_line(5, 6); draw_line(6, 7); draw_line(7, 4);
		draw_line(0, 4); draw_line(1, 5); draw_line(2, 6); draw_line(3, 7);
	}

	// Объёмная голова: сфера из широтных колец + меридианов (не один плоский круг)
	static void draw_sphere_wireframe(ImDrawList* draw, const float* matrix, float screen_w, float screen_h, Vec3 center, float radius, const Quat& orient, ImU32 color, int segments = 16) {
		Vec3 up = quat_mul_vec3(orient, vec3(0, 1, 0));
		float up_len = vec3_mag(up);
		if (up_len < 0.0001f) up = vec3(0, 1, 0); else up = up * (1.f / up_len);
		Vec3 right = vec3_cross(up, vec3(0, 0, 1));
		float r_len = vec3_mag(right);
		if (r_len < 0.0001f) right = vec3_cross(up, vec3(1, 0, 0));
		right = vec3_normalize(right);
		Vec3 fwd = vec3_normalize(vec3_cross(right, up));
		const float two_pi = 6.283185307f;
		// Широтные кольца (параллели)
		float lat_angles[] = { 0.52f, 1.05f, 1.57f, 2.09f, 2.62f };
		for (float lat : lat_angles) {
			float cy = radius * std::cos(lat);
			float r = radius * std::sin(lat);
			if (r < 0.001f) continue;
			Vec3 ring_center = center + (up * cy);
			ImVec2 prev_scr;
			bool prev_ok = false;
			for (int i = 0; i <= segments; i++) {
				float a = (float)i / (float)segments * two_pi;
				Vec3 pt = ring_center + (right * (std::cos(a) * r)) + (fwd * (std::sin(a) * r));
				ImVec2 scr;
				if (world_to_screen_vec3(matrix, screen_w, screen_h, pt, scr)) {
					if (prev_ok) draw->AddLine(prev_scr, scr, color, 1.0f);
					prev_scr = scr; prev_ok = true;
				} else prev_ok = false;
			}
		}
		// Меридианы (полукруги от полюса к полюсу)
		int meridians = 6;
		for (int m = 0; m < meridians; m++) {
			float phi = (float)m / (float)meridians * two_pi;
			Vec3 axis = (right * std::cos(phi)) + (fwd * std::sin(phi));
			ImVec2 prev_scr;
			bool prev_ok = false;
			for (int i = 0; i <= segments; i++) {
				float theta = (float)i / (float)segments * 3.14159265f;
				Vec3 pt = center + (axis * (radius * std::sin(theta))) + (up * (radius * std::cos(theta)));
				ImVec2 scr;
				if (world_to_screen_vec3(matrix, screen_w, screen_h, pt, scr)) {
					if (prev_ok) draw->AddLine(prev_scr, scr, color, 1.0f);
					prev_scr = scr; prev_ok = true;
				} else prev_ok = false;
			}
		}
	}

	// Капсула 1 в 1 как в ааа: два основных кружка + доп. круги для закругления концов + 4 продольные линии
	static void draw_capsule_segment_wireframe(ImDrawList* draw, const float* matrix, float screen_w, float screen_h, Vec3 from, Vec3 to, float r1, float r2, ImU32 color, int segments = 24) {
		Vec3 d = to - from;
		float len = vec3_mag(d);
		Vec3 dir = (len < 0.0001f) ? vec3(0, 1, 0) : vec3(d.x / len, d.y / len, d.z / len);
		Vec3 right = vec3_normalize(vec3_cross(dir, (std::abs(dir.y) < 0.99f) ? vec3(0, 1, 0) : vec3(1, 0, 0)));
		Vec3 forward = vec3_normalize(vec3_cross(right, dir));
		const float two_pi = 6.283185307f;
		auto draw_circle = [&](Vec3 center, Vec3 u, Vec3 v, float r) {
			ImVec2 prev_scr;
			bool prev_ok = false;
			for (int i = 0; i <= segments; i++) {
				float a = (float)i / (float)segments * two_pi;
				Vec3 pt = center + vec3(u.x * (std::cos(a) * r) + v.x * (std::sin(a) * r), u.y * (std::cos(a) * r) + v.y * (std::sin(a) * r), u.z * (std::cos(a) * r) + v.z * (std::sin(a) * r));
				ImVec2 scr;
				if (world_to_screen_vec3(matrix, screen_w, screen_h, pt, scr)) {
					if (prev_ok) draw->AddLine(prev_scr, scr, color, 1.0f);
					prev_scr = scr; prev_ok = true;
				} else prev_ok = false;
			}
		};
		// Два основных кружка (торцы капсулы)
		draw_circle(from, right, forward, r1);
		draw_circle(to, right, forward, r2);
		// Доп. круги для закругления концов (плоскость u,v = 4 аргумента)
		draw_circle(from, dir, forward, r1);
		draw_circle(from, dir, right, r1);
		draw_circle(to, dir, forward, r2);
		draw_circle(to, dir, right, r2);
		// Ещё круги по диагоналям
		Vec3 diag1 = vec3_normalize(vec3(right.x + forward.x, right.y + forward.y, right.z + forward.z));
		Vec3 diag2 = vec3_normalize(vec3(right.x - forward.x, right.y - forward.y, right.z - forward.z));
		draw_circle(from, dir, diag2, r1);
		draw_circle(from, dir, diag1, r1);
		draw_circle(to, dir, diag2, r2);
		draw_circle(to, dir, diag1, r2);
		// 4 продольные линии
		if (len >= 0.01f) {
			for (int i = 0; i < 4; i++) {
				float a = (float)i / 4.0f * two_pi;
				Vec3 off = vec3(right.x * std::cos(a) + forward.x * std::sin(a), right.y * std::cos(a) + forward.y * std::sin(a), right.z * std::cos(a) + forward.z * std::sin(a));
				ImVec2 p1, p2;
				if (world_to_screen_vec3(matrix, screen_w, screen_h, vec3(from.x + off.x * r1, from.y + off.y * r1, from.z + off.z * r1), p1) &&
					world_to_screen_vec3(matrix, screen_w, screen_h, vec3(to.x + off.x * r2, to.y + off.y * r2, to.z + off.z * r2), p2))
					draw->AddLine(p1, p2, color, 1.0f);
			}
		}
	}

		static void draw_hitboxes(ImDrawList* draw, const float* matrix, float screen_w, float screen_h, const SkeletonData& skel, const HitboxData& hitboxes, ImU32 color) {
		if (!skel.has_data || !hitboxes.has_data) return;
		for (int i = 0; i < hitboxes.count; i++) {
			const Hitbox& hb = hitboxes.hitboxes[i];
			if (!hb.valid || hb.bone < 0 || hb.bone >= ESP_MAX_BONE_COUNT || !skel.valid[hb.bone]) continue;
			Vec3 bonePos = { skel.bones[hb.bone][0], skel.bones[hb.bone][1], skel.bones[hb.bone][2] };
			const Quat& boneRot = skel.boneRotations[hb.bone];
			if (hb.type == 0) {
				draw_hitbox_obbs(draw, matrix, screen_w, screen_h, bonePos, boneRot, hb.center, hb.size, color);
			} else {
				// type 1: капсула (голова и конечности) — два кружка + закругления + соединения, как в ааа
				float radius = hb.size.x;
				float height = hb.size.y;
				float halfH = (height - (radius * 2.0f)) * 0.5f;
				if (halfH < 0.001f) halfH = 0.001f;
				Vec3 halfAxis = (hb.direction == 0) ? vec3(halfH, 0, 0) : ((hb.direction == 1) ? vec3(0, halfH, 0) : vec3(0, 0, halfH));
				Vec3 from = bonePos + quat_mul_vec3(boneRot, hb.center - halfAxis);
				Vec3 to = bonePos + quat_mul_vec3(boneRot, hb.center + halfAxis);
				draw_capsule_segment_wireframe(draw, matrix, screen_w, screen_h, from, to, radius, radius, color, 24);
			}
		}
	}

	// --- Clipper outline: convex hull of screen points, scale x100 for Path64
	static Path64 get_convex_hull_path(const std::vector<ImVec2>& points) {
		if (points.size() < 3) return Path64();
		std::vector<ImVec2> hull = points;
		std::sort(hull.begin(), hull.end(), [](const ImVec2& a, const ImVec2& b) {
			return a.x < b.x || (a.x == b.x && a.y < b.y);
		});
		auto cross = [](ImVec2 a, ImVec2 b, ImVec2 c) {
			return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
		};
		std::vector<ImVec2> res;
		for (size_t i = 0; i < hull.size(); ++i) {
			while (res.size() >= 2 && cross(res[res.size() - 2], res.back(), hull[i]) <= 0) res.pop_back();
			res.push_back(hull[i]);
		}
		for (int i = (int)hull.size() - 2, t = (int)res.size() + 1; i >= 0; i--) {
			while (res.size() >= (size_t)t && cross(res[res.size() - 2], res.back(), hull[i]) <= 0) res.pop_back();
			res.push_back(hull[i]);
		}
		if (!res.empty()) res.pop_back();
		Path64 path;
		for (const auto& p : res) path.push_back(Point64((int64_t)(p.x * 100.0), (int64_t)(p.y * 100.0)));
		return path;
	}

	static void get_hitbox_screen_points(const float* matrix, float screen_w, float screen_h, const Hitbox& hb, const SkeletonData& skel, std::vector<ImVec2>& out) {
		if (hb.bone < 0 || hb.bone >= ESP_MAX_BONE_COUNT || !skel.valid[hb.bone]) return;
		Vec3 bonePos = { skel.bones[hb.bone][0], skel.bones[hb.bone][1], skel.bones[hb.bone][2] };
		const Quat& boneRot = skel.boneRotations[hb.bone];
		if (hb.type == 0) {
			Vec3 halfSize = vec3(hb.size.x * 0.5f, hb.size.y * 0.5f, hb.size.z * 0.5f);
			Vec3 corners[8] = {
				vec3(-halfSize.x, -halfSize.y, -halfSize.z), vec3(halfSize.x, -halfSize.y, -halfSize.z),
				vec3(halfSize.x, halfSize.y, -halfSize.z), vec3(-halfSize.x, halfSize.y, -halfSize.z),
				vec3(-halfSize.x, -halfSize.y, halfSize.z), vec3(halfSize.x, -halfSize.y, halfSize.z),
				vec3(halfSize.x, halfSize.y, halfSize.z), vec3(-halfSize.x, halfSize.y, halfSize.z)
			};
			for (int i = 0; i < 8; i++) {
				Vec3 worldCorner = bonePos + quat_mul_vec3(boneRot, hb.center + corners[i]);
				ImVec2 scr;
				if (world_to_screen_vec3(matrix, screen_w, screen_h, worldCorner, scr)) out.push_back(scr);
			}
			return;
		}
		// type 1: капсула (голова и конечности) — те же точки, что и в chams exxx
		float radius = hb.size.x;
		float height = hb.size.y;
		float halfH = (height - (radius * 2.0f)) * 0.5f;
		if (halfH < 0.001f) halfH = 0.001f;
		Vec3 halfAxis = (hb.direction == 0) ? vec3(halfH, 0, 0) : ((hb.direction == 1) ? vec3(0, halfH, 0) : vec3(0, 0, halfH));
		Vec3 from = bonePos + quat_mul_vec3(boneRot, hb.center - halfAxis);
		Vec3 to = bonePos + quat_mul_vec3(boneRot, hb.center + halfAxis);
		Vec3 d = to - from;
		float len = vec3_mag(d);
		Vec3 dir = (len < 0.0001f) ? vec3(0, 1, 0) : vec3(d.x / len, d.y / len, d.z / len);
		Vec3 right = vec3_normalize(vec3_cross(dir, (std::abs(dir.y) < 0.99f) ? vec3(0, 1, 0) : vec3(1, 0, 0)));
		Vec3 forward = vec3_normalize(vec3_cross(right, dir));
		const float two_pi = 6.283185307f;
		auto add_hemisphere = [&](Vec3 capCenter, Vec3 poleDir) {
			Vec3 pole = capCenter + vec3(poleDir.x * radius, poleDir.y * radius, poleDir.z * radius);
			ImVec2 scr;
			if (world_to_screen_vec3(matrix, screen_w, screen_h, pole, scr)) out.push_back(scr);
			float angles[] = { 0.523599f, 1.0472f, 1.5708f };
			for (float phi : angles) {
				float ringR = radius * std::sin(phi);
				float along = radius * std::cos(phi);
				Vec3 center_ring = capCenter + vec3(poleDir.x * along, poleDir.y * along, poleDir.z * along);
				for (int i = 0; i < 24; i++) {
					float a = (float)i / 24.f * two_pi;
					Vec3 pt = center_ring + vec3(right.x * (std::cos(a) * ringR) + forward.x * (std::sin(a) * ringR), right.y * (std::cos(a) * ringR) + forward.y * (std::sin(a) * ringR), right.z * (std::cos(a) * ringR) + forward.z * (std::sin(a) * ringR));
					if (world_to_screen_vec3(matrix, screen_w, screen_h, pt, scr)) out.push_back(scr);
				}
			}
		};
		add_hemisphere(from, vec3(-dir.x, -dir.y, -dir.z));
		add_hemisphere(to, dir);
	}

	static void triangle_filled_gradient(ImDrawList* draw_list, const ImVec2& a, const ImVec2& b, const ImVec2& c,
		float y_min, float y_max, const float top[4], const float bottom[4], float alpha_scale = 1.f) {
		float inv_range = (y_max > y_min) ? (1.f / (y_max - y_min)) : 0.f;
		auto vert_color = [y_min, inv_range, top, bottom, alpha_scale](float y) {
			float t = (y - y_min) * inv_range;
			if (t < 0.f) t = 0.f; else if (t > 1.f) t = 1.f;
			float r = top[0] + (bottom[0] - top[0]) * t;
			float g = top[1] + (bottom[1] - top[1]) * t;
			float b_ = top[2] + (bottom[2] - top[2]) * t;
			float a_ = (top[3] + (bottom[3] - top[3]) * t) * alpha_scale;
			return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b_, a_));
		};
		const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
		draw_list->PrimReserve(3, 3);
		draw_list->PrimWriteIdx((ImDrawIdx)draw_list->_VtxCurrentIdx);
		draw_list->PrimWriteIdx((ImDrawIdx)(draw_list->_VtxCurrentIdx + 1));
		draw_list->PrimWriteIdx((ImDrawIdx)(draw_list->_VtxCurrentIdx + 2));
		draw_list->PrimWriteVtx(a, uv, vert_color(a.y));
		draw_list->PrimWriteVtx(b, uv, vert_color(b.y));
		draw_list->PrimWriteVtx(c, uv, vert_color(c.y));
	}

	static void draw_hitbox_outline_clipper(ImDrawList* draw, const float* matrix, float screen_w, float screen_h, const PlayerData& p, std::vector<glow_vertex>* out_glow, float alpha_scale = 1.f, const float* color_top_override = nullptr, const float* color_bottom_override = nullptr) {
		if (!p.has_skeleton || !p.skeleton_data.has_data || !draw) return;
		HitboxData hitboxes = get_real_hitboxes(p.skeleton_data);
		if (!hitboxes.has_data) return;
		Paths64 hitbox_hulls;
		std::vector<ImVec2> pts;
		for (int i = 0; i < hitboxes.count; i++) {
			const Hitbox& hb = hitboxes.hitboxes[i];
			if (!hb.valid) continue;
			pts.clear();
			get_hitbox_screen_points(matrix, screen_w, screen_h, hb, p.skeleton_data, pts);
			if (pts.size() < 3) continue;
			Path64 hull = get_convex_hull_path(pts);
			if (hull.size() >= 3) hitbox_hulls.push_back(hull);
		}
		if (hitbox_hulls.empty()) return;
		Paths64 silhouette = Union(hitbox_hulls, FillRule::NonZero);
		if (silhouette.empty()) return;

		// Один цвет для чамсов
		const float* c_top = color_top_override ? color_top_override : g_esp_color_hitbox_fill;
		const float* c_bot = color_bottom_override ? color_bottom_override : g_esp_color_hitbox_fill;

		float sil_y_min = 1e9f, sil_y_max = -1e9f;
		for (const auto& path : silhouette) {
			for (const auto& pt : path) {
				float py = (float)pt.y / 100.0f;
				if (py < sil_y_min) sil_y_min = py;
				if (py > sil_y_max) sil_y_max = py;
			}
		}
		if (sil_y_max <= sil_y_min) sil_y_max = sil_y_min + 1.f;

		Paths64 triangles;
		const bool need_tri = (g_esp_hitbox_outline_fill && alpha_scale > 0.f) || (out_glow != nullptr) || (color_top_override && alpha_scale > 0.f);
		if (need_tri && Triangulate(silhouette, triangles, true) == TriangulateResult::success) {
			for (const auto& tri : triangles) {
				if (tri.size() != 3) continue;
				ImVec2 a((float)tri[0].x / 100.0f, (float)tri[0].y / 100.0f);
				ImVec2 b((float)tri[1].x / 100.0f, (float)tri[1].y / 100.0f);
				ImVec2 c((float)tri[2].x / 100.0f, (float)tri[2].y / 100.0f);
				if ((g_esp_hitbox_outline_fill || color_top_override) && alpha_scale > 0.f)
					triangle_filled_gradient(draw, a, b, c, sil_y_min, sil_y_max, c_top, c_bot, alpha_scale);
				if (out_glow) {
					out_glow->push_back({ a.x, a.y });
					out_glow->push_back({ b.x, b.y });
					out_glow->push_back({ c.x, c.y });
				}
			}
		}
	}

	// Прицел (px, py) внутри экранного бокса персонажа (голова–ноги, как чамс). Для hitsound — «хоть чуть на нём».
	static bool is_point_in_player_screen_box(const PlayerData& p, const float* matrix, float screen_w, float screen_h, float px, float py) {
		float feet[2], head[2];
		float w_feet[3] = { p.x, p.y, p.z };
		float w_head[3] = { p.x, p.y + 1.8f, p.z };
		if (!world_to_screen(w_feet, feet, matrix, screen_w, screen_h) || !world_to_screen(w_head, head, matrix, screen_w, screen_h))
			return false;
		float h = (std::abs)(head[1] - feet[1]);
		float w = h * 0.5f;
		if (h < 2.f) return false;
		float box_x = floorf(head[0] - w * 0.5f);
		float box_y = floorf(head[1]);
		float box_w = floorf(w);
		float box_h = floorf(feet[1] - head[1]);
		const float pad = 10.f; // запас пикселей, чтобы «чуть на нём» тоже считалось
		return px >= box_x - pad && px <= box_x + box_w + pad && py >= box_y - pad && py <= box_y + box_h + pad;
	}

	namespace
	{
		uint32_t get_instance(mem::Memory* mem, uint32_t type_info_address, bool is_parent, uint32_t field_offset)
		{
			if (!mem || !mem->IsReady())
				return 0;
			uint32_t target_class = 0;
			if (!mem->Read(type_info_address, &target_class, sizeof(target_class)) || target_class < 0x10000)
				return 0;
			if (is_parent)
			{
				uint32_t parent = 0;
				if (mem->Read(target_class + 0x9C, &parent, sizeof(parent)) && parent > 0x10000)
					target_class = parent;
			}
			uint32_t static_fields = 0;
			if (!mem->Read(target_class + 0xB8, &static_fields, sizeof(static_fields)) || static_fields < 0x10000)
				return 0;
			uint32_t instance = 0;
			if (!mem->Read(static_fields + field_offset, &instance, sizeof(instance)) || instance < 0x10000)
				return 0;
			return instance;
		}

		std::string get_player_weapon(mem::Memory* mem, uint32_t player_base)
		{
			if (!mem || !mem->IsReady() || player_base < 0x10000) return "None";
			uint32_t weaponry = 0;
			if (!mem->Read(player_base + 0x48, &weaponry, sizeof(weaponry)) || !weaponry)
				mem->Read(player_base + 0x38, &weaponry, sizeof(weaponry));
			if (!weaponry) return "None";
			uint32_t weapon = 0;
			if (!mem->Read(weaponry + 0x58, &weapon, sizeof(weapon)) || !weapon) return "None";
			uint32_t params = 0;
			if (!mem->Read(weapon + 0x64, &params, sizeof(params)) || !params)
				mem->Read(weapon + 0x60, &params, sizeof(params));
			if (!params) return "None";
			uint32_t name_ptr = 0;
			if (mem->Read(params + 0x10, &name_ptr, sizeof(name_ptr)) && name_ptr)
			{
				std::string name;
				if (read_unity_string(mem, name_ptr, name)) return name;
			}
			return "None";
		}

		// Читает из Hashtable значение по ключу key_str; значение ожидается Il2Cpp string. Возвращает true и заполняет out при успехе.
		static bool get_hashtable_string_value(mem::Memory* mem, uint32_t hashtable_ptr, const char* key_str, std::string& out)
		{
			if (!mem || !hashtable_ptr) return false;
			out.clear();
			auto key_matches = [&](uint32_t k_ptr, uint32_t v_ptr) -> bool {
				if (!k_ptr || !v_ptr) return false;
				std::string key;
				if (!read_unity_string(mem, k_ptr, key) || key != key_str) return false;
				return read_unity_string(mem, v_ptr, out);
			};
			uint32_t buckets_array = 0;
			int bucket_count = 0;
			mem->Read(hashtable_ptr + 0x08, &buckets_array, sizeof(buckets_array));
			mem->Read(hashtable_ptr + 0x0C, &bucket_count, sizeof(bucket_count));
			if (buckets_array && bucket_count > 0 && bucket_count < 256)
			{
				for (int i = 0; i < bucket_count; i++)
				{
					uint32_t bucket = buckets_array + 0x10 + (i * 12);
					uint32_t k_ptr = 0, v_ptr = 0;
					mem->Read(bucket + 0x0, &k_ptr, sizeof(k_ptr));
					mem->Read(bucket + 0x4, &v_ptr, sizeof(v_ptr));
					if (key_matches(k_ptr, v_ptr)) return true;
				}
			}
			uint32_t entries = 0;
			mem->Read(hashtable_ptr + 0x0C, &entries, sizeof(entries));
			if (!entries) return false;
			int count = 0;
			mem->Read(entries + 0x0C, &count, sizeof(count));
			if (count > 0 && count < 256)
			{
				for (int i = 0; i < count; i++)
				{
					uint32_t entry = entries + 0x10 + (i * 16);
					uint32_t k_ptr = 0, v_ptr = 0;
					mem->Read(entry + 0x08, &k_ptr, sizeof(k_ptr));
					mem->Read(entry + 0x0C, &v_ptr, sizeof(v_ptr));
					if (key_matches(k_ptr, v_ptr)) return true;
				}
			}
			return false;
		}

		int get_photon_property_int(mem::Memory* mem, uint32_t player_base, const char* property_name)
		{
			uint32_t photon = 0;
			if (!mem->Read(player_base + Offsets::Player_::Photon, &photon, sizeof(photon)) || !photon) return -1;
			uint32_t props = 0;
			if (!mem->Read(photon + Offsets::Photon_::Props, &props, sizeof(props)) || !props) return -1;
			auto try_key = [&](uint32_t k_ptr, uint32_t v_ptr) -> bool {
				if (!k_ptr || !v_ptr) return false;
				std::string key;
				if (!read_unity_string(mem, k_ptr, key) || key.find(property_name) == std::string::npos) return false;
				return true;
			};
			uint32_t buckets_array = 0;
			int bucket_count = 0;
			mem->Read(props + 0x08, &buckets_array, sizeof(buckets_array));
			mem->Read(props + 0x0C, &bucket_count, sizeof(bucket_count));
			if (buckets_array && bucket_count > 0 && bucket_count < 256)
			{
				for (int i = 0; i < bucket_count; i++)
				{
					uint32_t bucket = buckets_array + 0x10 + (i * 12);
					uint32_t k_ptr = 0, v_ptr = 0;
					mem->Read(bucket + 0x0, &k_ptr, sizeof(k_ptr));
					mem->Read(bucket + 0x4, &v_ptr, sizeof(v_ptr));
					if (try_key(k_ptr, v_ptr))
					{
						int val = 0;
						mem->Read(v_ptr + 0x08, &val, sizeof(val));
						return val;
					}
				}
			}
			uint32_t entries = 0;
			mem->Read(props + 0x0C, &entries, sizeof(entries));
			if (!entries) return -1;
			int count = 0;
			mem->Read(entries + 0x0C, &count, sizeof(count));
			if (count > 0 && count < 256)
			{
				for (int i = 0; i < count; i++)
				{
					uint32_t entry = entries + 0x10 + (i * 16);
					uint32_t k_ptr = 0, v_ptr = 0;
					mem->Read(entry + 0x08, &k_ptr, sizeof(k_ptr));
					mem->Read(entry + 0x0C, &v_ptr, sizeof(v_ptr));
					if (try_key(k_ptr, v_ptr))
					{
						int val = 0;
						mem->Read(v_ptr + 0x08, &val, sizeof(val));
						return val;
					}
				}
			}
			return -1;
		}

		// Get Photon custom property "avatar" as byte array (image data). Returns true if found and read.
		bool get_photon_avatar_bytes(mem::Memory* mem, uint32_t photon_base, std::vector<uint8_t>& out)
		{
			out.clear();
			if (!photon_base || !mem || !mem->IsReady()) return false;
			uint32_t props = 0;
			if (!mem->Read(photon_base + Offsets::Photon_::Props, &props, sizeof(props)) || !props) return false;
			auto key_equals_avatar = [&](uint32_t k_ptr) -> bool {
				if (!k_ptr) return false;
				std::string key;
				return read_unity_string(mem, k_ptr, key) && key == "avatar";
			};
			uint32_t array_ptr = 0;
			mem->Read(props + 0x0C, &array_ptr, sizeof(array_ptr));
			if (!array_ptr) return false;
			int count = 0;
			mem->Read(array_ptr + 0x0C, &count, sizeof(count));
			if (count <= 0 || count > 256) return false;
			uint32_t v_ptr = 0;
			for (int i = 0; i < count; i++)
			{
				uint32_t entry = array_ptr + 0x10 + (uint32_t)(i * 0x10);
				uint32_t k_ptr = 0;
				mem->Read(entry + 0x08, &k_ptr, sizeof(k_ptr));
				mem->Read(entry + 0x0C, &v_ptr, sizeof(v_ptr));
				if (key_equals_avatar(k_ptr) && v_ptr) break;
				v_ptr = 0;
			}
			if (!v_ptr) return false;
			int length = 0;
			if (!mem->Read(v_ptr + 0x0C, &length, sizeof(length)) || length <= 0 || length > 1024 * 1024) return false;
			out.resize((size_t)length);
			return mem->Read(v_ptr + 0x10, out.data(), (size_t)length);
		}

		struct TransformMatrix { float position[4]; float rotation[4]; float scale[4]; };

		// C# GetTransform(component): component+0x08 -> internalPtr, +0x1C -> gameObject, +0x1C -> componentList, +0x04 -> transform
		static uint32_t get_transform_from_component(mem::Memory* mem, uint32_t component)
		{
			if (!component || !mem || !mem->IsReady()) return 0;
			uint32_t internalPtr = 0;
			if (!mem->Read(component + 0x08, &internalPtr, sizeof(internalPtr)) || !internalPtr) return 0;
			uint32_t gameObject = 0;
			if (!mem->Read(internalPtr + 0x1C, &gameObject, sizeof(gameObject)) || !gameObject) return 0;
			uint32_t componentList = 0;
			if (!mem->Read(gameObject + 0x1C, &componentList, sizeof(componentList)) || !componentList) return 0;
			uint32_t transform = 0;
			mem->Read(componentList + 0x04, &transform, sizeof(transform));
			return transform;
		}

		Transform get_transform_info(mem::Memory* mem, uint32_t trans)
		{
			Transform result = {};
			if (!trans || !mem || !mem->IsReady()) return result;
			uint32_t transObj = 0;
			if (!mem->Read(trans + Offsets::TransformBone_::TransObj, &transObj, sizeof(transObj)) || !transObj) return result;
			uint32_t matrix = 0;
			if (!mem->Read(transObj + Offsets::TransformBone_::Matrix, &matrix, sizeof(matrix)) || !matrix) return result;
			uint32_t index = 0;
			if (!mem->Read(transObj + Offsets::TransformBone_::Index, &index, sizeof(index))) return result;
			uint32_t matrixList = 0;
			if (!mem->Read(matrix + Offsets::TransformMatrix_::List, &matrixList, sizeof(matrixList)) || !matrixList) return result;
			uint32_t matrixIndices = 0;
			if (!mem->Read(matrix + Offsets::TransformMatrix_::Indices, &matrixIndices, sizeof(matrixIndices)) || !matrixIndices) return result;

			TransformMatrix boneMatrix = {};
			if (!mem->Read(matrixList + sizeof(TransformMatrix) * index, &boneMatrix, sizeof(TransformMatrix))) return result;

			float gx = boneMatrix.position[0], gy = boneMatrix.position[1], gz = boneMatrix.position[2];
			float qx = boneMatrix.rotation[0], qy = boneMatrix.rotation[1], qz = boneMatrix.rotation[2], qw = boneMatrix.rotation[3];

			int transformIndex = 0;
			if (!mem->Read(matrixIndices + sizeof(int) * index, &transformIndex, sizeof(transformIndex)))
			{
				result.position[0] = gx; result.position[1] = gy; result.position[2] = gz;
				result.rot[0] = qx; result.rot[1] = qy; result.rot[2] = qz; result.rot[3] = qw;
				return result;
			}

			int loop_count = 0;
			while (transformIndex >= 0 && loop_count < 100)
			{
				loop_count++;
				TransformMatrix tMatrix = {};
				if (!mem->Read(matrixList + sizeof(TransformMatrix) * transformIndex, &tMatrix, sizeof(TransformMatrix))) break;
				float px = tMatrix.position[0], py = tMatrix.position[1], pz = tMatrix.position[2];
				float prx = tMatrix.rotation[0], pry = tMatrix.rotation[1], prz = tMatrix.rotation[2], prw = tMatrix.rotation[3];
				float sx = tMatrix.scale[0], sy = tMatrix.scale[1], sz = tMatrix.scale[2];
				float scaled_x = gx * sx, scaled_y = gy * sy, scaled_z = gz * sz;
				// parentRot * scaledPos (quat rotate vector)
				float qx2 = prx * 2.f, qy2 = pry * 2.f, qz2 = prz * 2.f;
				float xx = prx * qx2, yy = pry * qy2, zz = prz * qz2, xy = prx * qy2, xz = prx * qz2, yz = pry * qz2;
				float wx = prw * qx2, wy = prw * qy2, wz = prw * qz2;
				float rx = (1.f - (yy + zz)) * scaled_x + (xy - wz) * scaled_y + (xz + wy) * scaled_z;
				float ry = (xy + wz) * scaled_x + (1.f - (xx + zz)) * scaled_y + (yz - wx) * scaled_z;
				float rz = (xz - wy) * scaled_x + (yz + wx) * scaled_y + (1.f - (xx + yy)) * scaled_z;
				gx = rx + px; gy = ry + py; gz = rz + pz;
				// globalRot = parentRot * globalRot (quat * quat)
				float nqx = prw * qx + prx * qw + pry * qz - prz * qy;
				float nqy = prw * qy - prx * qz + pry * qw + prz * qx;
				float nqz = prw * qz + prx * qy - pry * qx + prz * qw;
				float nqw = prw * qw - prx * qx - pry * qy - prz * qz;
				qx = nqx; qy = nqy; qz = nqz; qw = nqw;
				if (!mem->Read(matrixIndices + sizeof(int) * transformIndex, &transformIndex, sizeof(transformIndex))) break;
			}

			result.position[0] = gx; result.position[1] = gy; result.position[2] = gz;
			result.rot[0] = qx; result.rot[1] = qy; result.rot[2] = qz; result.rot[3] = qw;
			return result;
		}

		static const int MAX_BONE_COUNT = 64;

		void fill_skeleton_from_bone(int i, const Transform& t, Skeleton& out_skeleton)
		{
			if (i == 0) out_skeleton.Head = t;
			else if (i == 1) out_skeleton.Neck = t;
			else if (i == 2) out_skeleton.Spine = t;
			else if (i == 5) out_skeleton.LeftShoulder = t;
			else if (i == 6) out_skeleton.LeftUpperarm = t;
			else if (i == 7) out_skeleton.LeftForearm = t;
			else if (i == 8) out_skeleton.LeftHand = t;
			else if (i == 9) out_skeleton.RightShoulder = t;
			else if (i == 10) out_skeleton.RightUpperarm = t;
			else if (i == 11) out_skeleton.RightForearm = t;
			else if (i == 12) out_skeleton.RightHand = t;
			else if (i == 13) out_skeleton.Hip = t;
			else if (i == 14) out_skeleton.LeftUpLeg = t;
			else if (i == 15) out_skeleton.LeftLeg = t;
			else if (i == 16) out_skeleton.LeftFoot = t;
			else if (i == 17) out_skeleton.LeftToeBase = t;
			else if (i == 18) out_skeleton.RightUpLeg = t;
			else if (i == 19) out_skeleton.RightLeg = t;
			else if (i == 20) out_skeleton.RightFoot = t;
			else if (i == 21) out_skeleton.RightToeBase = t;
		}

		bool get_skeleton_bones_impl(mem::Memory* mem, uint32_t player_base, Skeleton& out_skeleton, SkeletonData& out_skeleton_data)
		{
			memset(&out_skeleton, 0, sizeof(Skeleton));
			memset(&out_skeleton_data, 0, sizeof(SkeletonData));
			if (!mem || !mem->IsReady() || player_base < 0x10000) return false;
			uint32_t playerCharacterView = 0;
			if (!mem->Read(player_base + Offsets::Player_::PlayerCharacterView, &playerCharacterView, sizeof(playerCharacterView)) || !playerCharacterView) return false;
			uint32_t bipedMap = 0;
			if (!mem->Read(playerCharacterView + Offsets::PlayerCharacterView_::BipedMap, &bipedMap, sizeof(bipedMap)) || !bipedMap) return false;

			bool has_head_or_neck = false;
			for (int i = 0; i < MAX_BONE_COUNT; i++)
			{
				uint32_t bone_ptr = 0;
				if (!mem->Read(bipedMap + Offsets::BipedMap_::BoneArray + (i * 4), &bone_ptr, sizeof(bone_ptr)) || !bone_ptr) continue;
				Transform t = get_transform_info(mem, bone_ptr);
				bool valid = ((std::abs)(t.position[0]) > 0.001f || (std::abs)(t.position[1]) > 0.001f);
				out_skeleton_data.bones[i][0] = t.position[0];
				out_skeleton_data.bones[i][1] = t.position[1];
				out_skeleton_data.bones[i][2] = t.position[2];
				out_skeleton_data.boneRotations[i].x = t.rot[0];
				out_skeleton_data.boneRotations[i].y = t.rot[1];
				out_skeleton_data.boneRotations[i].z = t.rot[2];
				out_skeleton_data.boneRotations[i].w = t.rot[3];
				out_skeleton_data.valid[i] = valid;
				fill_skeleton_from_bone(i, t, out_skeleton);
				if ((i == 0 || i == 1) && valid) has_head_or_neck = true;
			}
			out_skeleton_data.has_data = true;
			return has_head_or_neck;
		}
	}

	bool get_skeleton_bones(mem::Memory* mem, uint32_t player_base, Skeleton& out_skeleton, SkeletonData& out_skeleton_data)
	{
		return get_skeleton_bones_impl(mem, player_base, out_skeleton, out_skeleton_data);
	}

	bool get_camera_world_position(mem::Memory* mem, uint32_t local_player, float* out_x, float* out_y, float* out_z)
	{
		if (!mem || !mem->IsReady() || !local_player || local_player < 0x10000 || !out_x || !out_y || !out_z)
			return false;
		uint32_t camHolder = 0;
		if (!mem->Read(local_player + Offsets::CamChain_::LocalPlayer_CamHolder, &camHolder, sizeof(camHolder)) || !camHolder)
			return false;
		uint32_t cam = 0;
		if (!mem->Read(camHolder + Offsets::CamChain_::CamHolder_Cam, &cam, sizeof(cam)) || !cam)
			return false;
		uint32_t trans = get_transform_from_component(mem, cam);
		if (!trans) return false;
		Transform t = get_transform_info(mem, trans);
		*out_x = t.position[0];
		*out_y = t.position[1];
		*out_z = t.position[2];
		return ((std::abs)(t.position[0]) > 0.001f || (std::abs)(t.position[1]) > 0.001f || (std::abs)(t.position[2]) > 0.001f);
	}

	bool get_camera_position_from_aim_controller(mem::Memory* mem, uint32_t aim_controller, float* out_x, float* out_y, float* out_z)
	{
		if (!mem || !mem->IsReady() || !aim_controller || aim_controller < 0x10000 || !out_x || !out_y || !out_z)
			return false;
		uint32_t fps_cam = 0;
		mem->Read(aim_controller + Offsets::AimController_::FPSCamera, &fps_cam, sizeof(fps_cam));
		if (!fps_cam)
			mem->Read(aim_controller + Offsets::AimController_::camTransform, &fps_cam, sizeof(fps_cam));
		if (!fps_cam) return false;
		Transform t = get_transform_info(mem, fps_cam);
		*out_x = t.position[0];
		*out_y = t.position[1];
		*out_z = t.position[2];
		return ((std::abs)(t.position[0]) > 0.001f || (std::abs)(t.position[1]) > 0.001f || (std::abs)(t.position[2]) > 0.001f);
	}

	bool read_player_manager(mem::Memory* mem, size_t unity_base)
	{
		g_player_manager = 0;
		g_local_player   = 0;
		g_cached_dict    = 0;

		if (!mem || !mem->IsReady())
		{
			Console::Log("[-] player_manager: memory not ready");
			return false;
		}

		uint32_t pm = get_instance(mem, (uint32_t)(unity_base + Offsets::PlayerManager), true, 0x0);
		if (pm < 0x10000)
		{
			Console::Log("[-] player_manager: get_instance failed (0x%X)", (unsigned)pm);
			return false;
		}

		g_player_manager = pm;
		Console::Log("[+] player_manager: 0x%X", (unsigned)pm);

		if (mem->Read(pm + Offsets::PlayerManager_::LocalPlayer, &g_local_player, sizeof(g_local_player)))
			Console::Log("    local_player: 0x%X", (unsigned)g_local_player);
		else
			Console::Log("    local_player: read fail");

		if (mem->Read(pm + Offsets::PlayerManager_::CachedDict, &g_cached_dict, sizeof(g_cached_dict)))
			Console::Log("    cached_dict: 0x%X", (unsigned)g_cached_dict);
		else
			Console::Log("    cached_dict: read fail");

		return true;
	}

	void refresh_player_manager_cache(mem::Memory* mem, size_t unity_base)
	{
		if (!mem || !mem->IsReady()) return;
		uint32_t pm = get_instance(mem, (uint32_t)(unity_base + Offsets::PlayerManager), true, 0x0);
		if (pm < 0x10000) return;
		g_player_manager = pm;
		mem->Read(pm + Offsets::PlayerManager_::LocalPlayer, &g_local_player, sizeof(g_local_player));
		mem->Read(pm + Offsets::PlayerManager_::CachedDict, &g_cached_dict, sizeof(g_cached_dict));
	}

	uint32_t get_bolt_inventory_instance(mem::Memory* mem, size_t unity_base)
	{
		return get_instance(mem, (uint32_t)(unity_base + Offsets::BoltInventory_TypeInfo), true, 0x0);
	}

	uint32_t get_bolt_skins_dict(mem::Memory* mem, uint32_t bolt_instance)
	{
		if (!bolt_instance) return 0;
		uint32_t dict = 0;
		if (!mem->Read(bolt_instance + Offsets::BoltInventory_SkinsDict, &dict, sizeof(dict)) || !dict) return 0;
		return dict;
	}

	static bool read_view_matrix_from_player(mem::Memory* mem, uint32_t player_base)
	{
		if (!player_base || player_base < 0x10000) return false;
		uint32_t a = 0;
		if (!mem->Read(player_base + Offsets::CamChain_::LocalPlayer_CamHolder, &a, sizeof(a)) || !a)
			return false;
		uint32_t b = 0;
		if (!mem->Read(a + Offsets::CamChain_::CamHolder_Cam, &b, sizeof(b)) || !b)
			return false;
		uint32_t c = 0;
		if (!mem->Read(b + Offsets::CamChain_::Cam_MatrixPtr, &c, sizeof(c)) || !c)
			return false;
		uint32_t matrix_ptr = c + Offsets::CamChain_::MatrixOffset;
		if (!mem->Read(matrix_ptr, g_view_matrix, sizeof(g_view_matrix)))
			return false;
		if (g_view_matrix[15] == 0.f) return false;
		bool all_zero = true;
		for (int i = 0; i < 16; i++)
			if (g_view_matrix[i] != 0.f && (std::isfinite)(g_view_matrix[i])) { all_zero = false; break; }
		return !all_zero;
	}

	static uint32_t s_camera_source_player = 0; // игрок, чья камера дала матрицу (локальный или за кем следим в спекте)

	void update_view_matrix(mem::Memory* mem)
	{
		g_matrix_valid = false;
		s_camera_source_player = 0;
		if (!mem || !mem->IsReady())
			return;
		if (g_local_player >= 0x10000 && read_view_matrix_from_player(mem, g_local_player))
		{
			g_matrix_valid = true;
			s_camera_source_player = g_local_player;
			return;
		}
		// В режиме наблюдателя local_player может быть 0 — пробуем камеру первого игрока из списка
		if (g_cached_dict >= 0x10000)
		{
			int count = 0;
			uint32_t array = 0;
			mem->Read(g_cached_dict + Offsets::Dict_::Count, &count, sizeof(count));
			mem->Read(g_cached_dict + Offsets::Dict_::Array, &array, sizeof(array));
			if (count > 0 && count <= 64 && array)
			{
				for (int i = 0; i < count; i++)
				{
					uint32_t player_base = 0;
					if (!mem->Read(array + Offsets::Dict_::EntryValue + (i * (int)Offsets::Dict_::EntrySize), &player_base, sizeof(player_base)) || !player_base)
						continue;
					if (read_view_matrix_from_player(mem, player_base))
					{
						g_matrix_valid = true;
						s_camera_source_player = player_base; // не рисовать ESP на игроке, за которым следим
						return;
					}
				}
			}
		}
	}

	void update_players(mem::Memory* mem, size_t unity_base)
	{
		(void)unity_base;
		g_players.clear();
		if (!mem || !mem->IsReady() || g_cached_dict < 0x10000)
			return;
		uint8_t local_team = 0;
		if (g_local_player)
			mem->Read(g_local_player + Offsets::Player_::Team, &local_team, sizeof(local_team));
		int count = 0;
		uint32_t array = 0;
		mem->Read(g_cached_dict + Offsets::Dict_::Count, &count, sizeof(count));
		mem->Read(g_cached_dict + Offsets::Dict_::Array, &array, sizeof(array));
		if (count <= 0 || count > 64 || !array)
			return;
		g_players.reserve((size_t)count);
		for (int i = 0; i < count; i++)
		{
			uint32_t player_base = 0;
			if (!mem->Read(array + Offsets::Dict_::EntryValue + (i * (int)Offsets::Dict_::EntrySize), &player_base, sizeof(player_base)) || !player_base || player_base == g_local_player || player_base == s_camera_source_player)
				continue;
			uint8_t team = 0;
			mem->Read(player_base + Offsets::Player_::Team, &team, sizeof(team));
			if (team != 0 && team == local_team)
				continue;
			PlayerData p;
			p.base = player_base;
			p.team = team;
			uint32_t tr = 0;
			mem->Read(player_base + Offsets::Player_::Transform, &tr, sizeof(tr));
			if (tr)
			{
				uint32_t itr = 0;
				mem->Read(tr + Offsets::Transform_::Internal1, &itr, sizeof(itr));
				if (!itr)
					mem->Read(tr + Offsets::Transform_::Internal2, &itr, sizeof(itr));
				if (itr)
					mem->Read(itr + Offsets::Transform_::Position, &p.x, sizeof(float) * 3);
			}
			uint32_t photon = 0;
			if (mem->Read(player_base + Offsets::Player_::Photon, &photon, sizeof(photon)) && photon)
			{
				p.photon_base = photon;
				uint32_t name_ptr = 0;
				if (mem->Read(photon + Offsets::Photon_::NamePtr, &name_ptr, sizeof(name_ptr)) && name_ptr)
					read_unity_string(mem, name_ptr, p.name);
				// Cache avatar texture for ESP (per-player from Photon "avatar" byte[])
				if (g_esp_avatar && photon)
				{
					if (s_avatar_cache.count(photon) == 0 && s_avatar_failed.count(photon) == 0)
					{
						std::vector<uint8_t> buf;
						if (get_photon_avatar_bytes(mem, photon, buf) && !buf.empty())
						{
							void* tex = UI::LoadImageTextureFromMemory(buf.data(), buf.size());
							if (tex) s_avatar_cache[photon] = tex;
							else s_avatar_failed.insert(photon);
						}
						else s_avatar_failed.insert(photon);
					
				}
			}
			if (p.name.empty()) p.name = "Player";
			p.health = get_photon_property_int(mem, player_base, "health");
			p.armor = get_photon_property_int(mem, player_base, "armor");
			p.money = get_photon_property_int(mem, player_base, "money");
			p.weapon = get_player_weapon(mem, player_base);
			p.is_valid = (p.x != 0.f || p.y != 0.f || p.z != 0.f);
			// Скелетные данные нужны для скелета, хитбоксов (чамсы/глоу), аимбота
			if (g_esp_skeleton || g_aimbot_enabled || g_esp_hitbox_outline_fill || g_esp_hitbox_glow)
				p.has_skeleton = get_skeleton_bones(mem, player_base, p.skeleton, p.skeleton_data);
			s_prev_health[player_base] = p.health;
			g_players.push_back(std::move(p));
		}
		// Очистить HP для игроков, которых больше нет в списке
		for (auto it = s_prev_health.begin(); it != s_prev_health.end(); ) {
			bool found = false;
			for (const auto& pl : g_players) if (pl.base == it->first) { found = true; break; }
			if (!found) it = s_prev_health.erase(it);
			else ++it;
		}
	}
	}

	// Размеры иконок в px
	static const float WEAPON_ICON_SIZE_PX = 14.f;

	// Обводка текста 1 пиксель (для HP, флагов, оружия)
	static void draw_text_outline_1px(ImDrawList* draw, ImFont* font, float font_size, ImVec2 pos, ImU32 text_col, ImU32 outline_col, const char* text)
	{
		const ImU32 o = outline_col;
		for (int dx = -1; dx <= 1; dx++)
			for (int dy = -1; dy <= 1; dy++)
				if (dx != 0 || dy != 0)
					draw->AddText(font, font_size, ImVec2(floorf(pos.x + dx), floorf(pos.y + dy)), o, text);
		draw->AddText(font, font_size, ImVec2(floorf(pos.x), floorf(pos.y)), text_col, text);
	}

	static ImU32 lerp_color(ImU32 low, ImU32 high, float t)
	{
		t = (t < 0.f) ? 0.f : (t > 1.f) ? 1.f : t;
		int r1 = (int)(low >> 0) & 0xFF, g1 = (int)(low >> 8) & 0xFF, b1 = (int)(low >> 16) & 0xFF, a1 = (int)(low >> 24) & 0xFF;
		int r2 = (int)(high >> 0) & 0xFF, g2 = (int)(high >> 8) & 0xFF, b2 = (int)(high >> 16) & 0xFF, a2 = (int)(high >> 24) & 0xFF;
		int r = (int)(r1 + (r2 - r1) * t);
		int g = (int)(g1 + (g2 - g1) * t);
		int b = (int)(b1 + (b2 - b1) * t);
		int a = (int)(a1 + (a2 - a1) * t);
		return IM_COL32(r, g, b, a);
	}

	static ImU32 color_with_alpha(ImU32 col, int alpha)
	{
		return (col & 0x00FFFFFF) | ((alpha & 0xFF) << 24);
	}

	void render(ImDrawList* draw, float screen_w, float screen_h)
	{
		s_glow_triangles.clear();
		if (!draw)
			return;
		// Show material: надписи с названиями материалов/мешей при наведении + отображение коробок Mesh_1573, Mesh_1576, Mesh_1451, Mesh_1574 на карте (вкл. чекбоксом в Misc)
		if (misc::g_misc_show_material) {
			// На sandstone: отображать коллайдеры Mesh_1573, Mesh_1576, Mesh_1451, Mesh_1574 целиком на карте
			if (map_service::g_loaded && g_matrix_valid && map_service::g_collider_map_index >= 0 && map_service::g_collider_map_index < map_service::g_collider_map_count) {
				const char* mapName = map_service::g_collider_map_display_names[map_service::g_collider_map_index];
				if (mapName && std::strcmp(mapName, "sandstone") == 0) {
					map_service::RenderColliderHighlight(draw, g_view_matrix, screen_w, screen_h, "Mesh_1573", IM_COL32(100, 255, 180, 255));
					map_service::RenderColliderHighlight(draw, g_view_matrix, screen_w, screen_h, "Mesh_1576", IM_COL32(100, 255, 180, 255));
					map_service::RenderColliderHighlight(draw, g_view_matrix, screen_w, screen_h, "Mesh_1451", IM_COL32(100, 255, 180, 255));
					map_service::RenderColliderHighlight(draw, g_view_matrix, screen_w, screen_h, "Mesh_1574", IM_COL32(100, 255, 180, 255));
				}
			}
			// При наведении на любой коллайдер — надпись с названием (материал/меш); Wood_BL_261 дополнительно подсвечивается
			if (map_service::g_loaded && g_matrix_valid) {
				Vec3 rayOrigin = { 0, 0, 0 }, rayDir = { 0, 0, 1 };
				if (GetRayFromScreenCenter(g_view_matrix, rayOrigin, rayDir)) {
					MapVector3 o(rayOrigin.x, rayOrigin.y, rayOrigin.z);
					MapVector3 d(rayDir.x, rayDir.y, rayDir.z);
					std::string hitName;
					float hitT = map_service::RaycastClosestWithName(o, d, 500.0f, &hitName);
					if (hitT < FLT_MAX && !hitName.empty()) {
						std::string nameLower = hitName;
						for (char& c : nameLower) c = (char)std::tolower((unsigned char)c);
						if (nameLower.find("wood_bl_261") != std::string::npos)
							map_service::RenderColliderHighlight(draw, g_view_matrix, screen_w, screen_h, "Wood_BL_261", IM_COL32(0, 255, 200, 255));
						float hx = rayOrigin.x + rayDir.x * hitT, hy = rayOrigin.y + rayDir.y * hitT, hz = rayOrigin.z + rayDir.z * hitT;
						float pos[3] = { hx, hy, hz };
						float scr[2];
						if (world_to_screen(pos, scr, g_view_matrix, screen_w, screen_h)) {
							ImFont* pixel_font = g_esp_font_hp ? g_esp_font_hp : ImGui::GetFont();
							float fs = pixel_font ? pixel_font->FontSize : 10.f;
							draw_text_outline_1px(draw, pixel_font, fs, ImVec2(scr[0], scr[1]), IM_COL32(255, 255, 255, 255), IM_COL32(0, 0, 0, 255), hitName.c_str());
						}
					}
				}
			}
		}
		// Надпись "trigger" у прицела (10 px вправо, 10 px вниз), пиксельный шрифт, обводка 1 px
		if (triggerbot::g_trigger_active) {
			float cx = screen_w * 0.5f, cy = screen_h * 0.5f;
			float tx = cx + 10.f, ty = cy + 10.f;
			ImFont* pixel_font = g_esp_font_hp ? g_esp_font_hp : ImGui::GetFont();
			float fs = pixel_font ? pixel_font->FontSize : 10.f;
			const char* label = "trigger";
			draw_text_outline_1px(draw, pixel_font, fs, ImVec2(tx, ty), IM_COL32(255, 255, 255, 255), IM_COL32(0, 0, 0, 255), label);
		}
		// Вывод материала под прицелом (влево-вверх) — закомментировано
		//if (map_service::g_loaded && g_matrix_valid && draw) {
		//	Vec3 rayOrigin = { 0, 0, 0 };
		//	Vec3 rayDir = { 0, 0, 1 };
		//	if (GetRayFromScreenCenter(g_view_matrix, rayOrigin, rayDir)) {
		//		std::string materialStr;
		//		MapVector3 o(rayOrigin.x, rayOrigin.y, rayOrigin.z);
		//		MapVector3 d(rayDir.x, rayDir.y, rayDir.z);
		//		float hitDist = map_service::RaycastWallWithMaterial(o, d, 500.0f, &materialStr);
		//		if (hitDist < 500.0f) {
		//			const float offsetLeft = 280.0f;
		//			const float offsetUp = 140.0f;
		//			float cx = screen_w * 0.5f, cy = screen_h * 0.5f;
		//			float textX = cx - offsetLeft;
		//			float textY = cy - offsetUp;
		//			ImFont* font = g_esp_font_name ? g_esp_font_name : ImGui::GetFont();
		//			if (font) {
		//				float fs = 18.0f;
		//				char buf[96];
		//				const char* line;
		//				if (materialStr.empty()) {
		//					line = "—";
		//				} else if (materialStr.length() >= sizeof(buf) - 4) {
		//					memcpy(buf, materialStr.c_str(), sizeof(buf) - 5);
		//					buf[sizeof(buf) - 5] = '\0';
		//					strcat_s(buf, sizeof(buf), "...");
		//					line = buf;
		//				} else {
		//					line = materialStr.c_str();
		//				}
		//				ImU32 outline = IM_COL32(0, 0, 0, 255);
		//				ImU32 fill = IM_COL32(255, 255, 220, 255);
		//				draw->AddText(font, fs, ImVec2(textX + 1.f, textY + 1.f), outline, line);
		//				draw->AddText(font, fs, ImVec2(textX, textY), fill, line);
		//			}
		//		}
		//	}
		//}
		if (!g_esp_enabled)
			return;
		if (!g_matrix_valid)
			return;
		if (g_players.empty())
			return;
		const ImU32 outline_color = IM_COL32(0, 0, 0, 255);
		ImU32 box_color = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_box[0], g_esp_color_box[1], g_esp_color_box[2], g_esp_color_box[3]));
		// Удалить анимацию для игроков, которых больше нет в списке
		for (auto it = s_display_hp.begin(); it != s_display_hp.end(); ) {
			bool found = false;
			for (const auto& pl : g_players) if (pl.base == it->first) { found = true; break; }
			if (!found) it = s_display_hp.erase(it); else ++it;
		}
		for (auto it = s_display_armor.begin(); it != s_display_armor.end(); ) {
			bool found = false;
			for (const auto& pl : g_players) if (pl.base == it->first) { found = true; break; }
			if (!found) it = s_display_armor.erase(it); else ++it;
		}
		for (const auto& p : g_players)
		{
			if (!p.is_valid || (p.x == 0.f && p.y == 0.f && p.z == 0.f) || p.health <= 0 || p.health > 1000)
				continue;
			float feet[2], head[2];
			float w_feet[3] = { p.x, p.y, p.z };
			float w_head[3] = { p.x, p.y + 1.8f, p.z };
			if (!world_to_screen(w_feet, feet, g_view_matrix, screen_w, screen_h) || !world_to_screen(w_head, head, g_view_matrix, screen_w, screen_h))
				continue;
			float h = (std::abs)(head[1] - feet[1]);
			float w = h * 0.5f;
			if (h < 2.f) continue;
			float box_x = floorf(head[0] - w * 0.5f);
			float box_y = floorf(head[1]);
			float box_w = floorf(w);
			float box_h = floorf(feet[1] - head[1]);
			ImVec2 min_p(box_x, box_y);
			ImVec2 max_p(box_x + box_w, box_y + box_h);
			const float gap_from_box = 3.f;
			const float bar_w = 2.5f;
			if (g_esp_box)
			{
				// 1 в 1 как в visuals.cpp: чёрная снаружи, цвет по центру, чёрная внутри
				draw->AddRect(ImVec2(min_p.x - 1.f, min_p.y - 1.f), ImVec2(max_p.x + 1.f, max_p.y + 1.f), outline_color, 0.f, 0, 1.f);
				draw->AddRect(min_p, max_p, box_color, 0.f, 0, 1.f);
				draw->AddRect(ImVec2(min_p.x + 1.f, min_p.y + 1.f), ImVec2(max_p.x - 1.f, max_p.y - 1.f), outline_color, 0.f, 0, 1.f);
			}
			int hp = (p.health < 0) ? 0 : (p.health > 100) ? 100 : p.health;
			int arm = (p.armor < 0) ? 0 : (p.armor > 100) ? 100 : p.armor;
			float dt = ImGui::GetIO().DeltaTime;
			// Анимация HP-бара при уменьшении/увеличении
			float& disp_hp = s_display_hp[p.base];
			if (s_display_hp.count(p.base) == 0) disp_hp = (float)hp;
			else {
				float diff = (float)hp - disp_hp;
				disp_hp += diff * (1.f - (std::exp)(-s_bar_anim_speed * dt));
				disp_hp = (std::max)(0.f, (std::min)(100.f, disp_hp));
			}
			// Анимация армор-бара
			float& disp_arm = s_display_armor[p.base];
			if (s_display_armor.count(p.base) == 0) disp_arm = (float)arm;
			else {
				float diff = (float)arm - disp_arm;
				disp_arm += diff * (1.f - (std::exp)(-s_bar_anim_speed * dt));
				disp_arm = (std::max)(0.f, (std::min)(100.f, disp_arm));
			}
			float esp_step = (disp_hp / 100.f);
			float bar_x = floorf(box_x - bar_w - gap_from_box);
			float bar_top = box_y;
			float bar_bottom = box_y + box_h;
			ImU32 full_hp_color = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_hp_full[0], g_esp_color_hp_full[1], g_esp_color_hp_full[2], g_esp_color_hp_full[3]));
			ImU32 low_hp_color = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_hp_low[0], g_esp_color_hp_low[1], g_esp_color_hp_low[2], g_esp_color_hp_low[3]));
			// Health bar: same height as box, 1px outline; empty part = semi-transparent black
			ImFont* hp_font = g_esp_font_hp ? g_esp_font_hp : ImGui::GetFont();
			if (g_esp_hp)
			{
				float ox = 1.f, oy = 1.f;
				draw->AddRect(ImVec2(floorf(bar_x - ox), floorf(bar_top - oy)), ImVec2(floorf(bar_x + bar_w + ox), floorf(bar_bottom + oy)), outline_color, 0.f, 0, 1.f);
				const ImU32 bar_empty_color = IM_COL32(0, 0, 0, 128);
				draw->AddRectFilled(ImVec2(floorf(bar_x), floorf(bar_top)), ImVec2(floorf(bar_x + bar_w), floorf(bar_bottom)), bar_empty_color);
				float fill_h = (bar_bottom - bar_top) * esp_step;
				fill_h = (std::max)(0.f, (std::min)(fill_h, bar_bottom - bar_top));
				float fill_top = bar_bottom - fill_h;
				// Градиент: сверху full, снизу low (2 цвета)
				draw->AddRectFilledMultiColor(ImVec2(floorf(bar_x), floorf(fill_top)), ImVec2(floorf(bar_x + bar_w), floorf(bar_bottom)), full_hp_color, full_hp_color, low_hp_color, low_hp_color);
			}
			// Armor bar: под боксом, толщина 2.5, тот же отступ от бокса что и у HP-бара (gap_from_box)
			const float arm_bar_h = 2.5f;
			float arm_bar_y1 = floorf(max_p.y + gap_from_box);
			float arm_bar_y2 = floorf(arm_bar_y1 + arm_bar_h);
			if (g_esp_armor)
			{
				float ox = 1.f, oy = 1.f;
				draw->AddRect(ImVec2(floorf(min_p.x - ox), floorf(arm_bar_y1 - oy)), ImVec2(floorf(max_p.x + ox), floorf(arm_bar_y2 + oy)), outline_color, 0.f, 0, 1.f);
				const ImU32 bar_empty_color = IM_COL32(0, 0, 0, 128);
				draw->AddRectFilled(ImVec2(floorf(min_p.x), floorf(arm_bar_y1)), ImVec2(floorf(max_p.x), floorf(arm_bar_y2)), bar_empty_color);
				float arm_step = disp_arm / 100.f;
				float fill_w = (max_p.x - min_p.x) * arm_step;
				fill_w = (std::max)(0.f, (std::min)(fill_w, max_p.x - min_p.x));
				if (fill_w > 0.f)
				{
					ImU32 armor_col = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_armor[0], g_esp_color_armor[1], g_esp_color_armor[2], g_esp_color_armor[3]));
					ImU32 armor_low_col = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_armor_low[0], g_esp_color_armor_low[1], g_esp_color_armor_low[2], g_esp_color_armor_low[3]));
					float fill_r = min_p.x + fill_w;
					// Градиент: слева armor_low, справа armor (2 цвета)
					draw->AddRectFilledMultiColor(ImVec2(floorf(min_p.x), floorf(arm_bar_y1)), ImVec2(floorf(fill_r), floorf(arm_bar_y2)), armor_low_col, armor_col, armor_col, armor_low_col);
				}
			}
			// Флаг HK (броня) справа от бокса
			if (g_esp_armor && p.armor > 0 && hp_font)
			{
				float fs = hp_font->FontSize;
				float hk_x = floorf(box_x + box_w + 4.f);
				float hk_y = floorf(box_y);
				const ImU32 text_color = IM_COL32(255, 255, 255, 255);
				const ImU32 shadow_color = IM_COL32(0, 0, 0, 255);
				draw->AddText(hp_font, fs, ImVec2(hk_x + 1.f, hk_y + 1.f), shadow_color, "HK");
				draw->AddText(hp_font, fs, ImVec2(hk_x, hk_y), text_color, "HK");
			}
			// Оружие: тень как у HK (чёрная +1,+1), затем основной текст и иконка
			if (g_esp_weapon && !p.weapon.empty())
			{
				ImFont* pixel_font = g_esp_font_hp ? g_esp_font_hp : ImGui::GetFont();
				float name_fs = pixel_font ? pixel_font->FontSize : 10.f;
				ImVec2 name_sz = pixel_font ? pixel_font->CalcTextSizeA(name_fs, FLT_MAX, 0.0f, p.weapon.c_str()) : ImGui::CalcTextSize(p.weapon.c_str());
				float weapon_block_y = floorf(arm_bar_y2 + 2.f);
				float name_x = floorf(box_x + (box_w - name_sz.x) * 0.5f);
				ImU32 text_color = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_weapon[0], g_esp_color_weapon[1], g_esp_color_weapon[2], g_esp_color_weapon[3]));
				const ImU32 shadow_color = IM_COL32(0, 0, 0, 255);
				draw->AddText(pixel_font, name_fs, ImVec2(name_x + 1.f, weapon_block_y + 1.f), shadow_color, p.weapon.c_str());
				draw->AddText(pixel_font, name_fs, ImVec2(name_x, weapon_block_y), text_color, p.weapon.c_str());
				const char* icon = get_weapon_icon_by_name(p.weapon.c_str());
				if (icon && g_esp_font_weapons)
				{
					float icon_fs = WEAPON_ICON_SIZE_PX;
					ImVec2 icon_sz = g_esp_font_weapons->CalcTextSizeA(icon_fs, FLT_MAX, 0.0f, icon);
					float icon_x = floorf(box_x + (box_w - icon_sz.x) * 0.5f);
					float icon_y = weapon_block_y + name_sz.y + 1.f;
					draw->AddText(g_esp_font_weapons, icon_fs, ImVec2(icon_x + 1.f, icon_y + 1.f), shadow_color, icon);
					draw->AddText(g_esp_font_weapons, icon_fs, ImVec2(icon_x, icon_y), text_color, icon);
				}
			}
			// Ник + аватар: Verdana, тень как у оружия (+1,+1 чёрная)
			if (g_esp_name && !p.name.empty())
			{
				ImFont* name_font = g_esp_font_name ? g_esp_font_name : ImGui::GetFont();
				const float name_fs = 12.f;
				ImVec2 name_sz = name_font ? name_font->CalcTextSizeA(name_fs, FLT_MAX, 0.0f, p.name.c_str()) : ImGui::CalcTextSize(p.name.c_str());
				const float contentBottomY = box_y - 3.f;
				const float avatarSize = 12.f;
				const float gap = 3.f;
				const ImU32 shadow_color = IM_COL32(0, 0, 0, 255);
				ImU32 name_color = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_name[0], g_esp_color_name[1], g_esp_color_name[2], g_esp_color_name[3]));
				void* avatar_tex = nullptr;
				if (g_esp_avatar && p.photon_base)
				{
					auto it = s_avatar_cache.find(p.photon_base);
					avatar_tex = (it != s_avatar_cache.end()) ? it->second : nullptr;
				}
				if (avatar_tex)
				{
					float totalW = avatarSize + gap + name_sz.x;
					float startX = floorf(box_x + (box_w - totalW) * 0.5f);
					float drawY = floorf(contentBottomY - avatarSize);
					draw->AddImageRounded((ImTextureID)avatar_tex, ImVec2(startX, drawY), ImVec2(startX + avatarSize, drawY + avatarSize), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), IM_COL32(255, 255, 255, 255), avatarSize * 0.22f);
					draw->AddText(name_font, name_fs, ImVec2(floorf(startX + avatarSize + gap) + 1.f, floorf(drawY - 2.f) + 1.f), shadow_color, p.name.c_str());
					draw->AddText(name_font, name_fs, ImVec2(floorf(startX + avatarSize + gap), floorf(drawY - 2.f)), name_color, p.name.c_str());
				}
				else
				{
					float name_x = floorf(box_x + (box_w - name_sz.x) * 0.5f);
					float name_y = floorf(contentBottomY - name_sz.y);
					draw->AddText(name_font, name_fs, ImVec2(name_x + 1.f, name_y + 1.f), shadow_color, p.name.c_str());
					draw->AddText(name_font, name_fs, ImVec2(name_x, name_y), name_color, p.name.c_str());
				}
			}
			// Skeleton: коррекция по бедрам
			if (g_esp_skeleton && p.has_skeleton && (std::abs)(p.skeleton.Neck.position[0]) > 0.01f)
			{
				PlayerData p_draw = p;
				skeleton_correct_by_hip(p_draw);
				if (p_draw.skeleton.Neck.position[0] != 0 || p_draw.skeleton.Neck.position[1] != 0 || p_draw.skeleton.Neck.position[2] != 0)
				{
					ImU32 sk_color = ImGui::ColorConvertFloat4ToU32(ImVec4(g_esp_color_skeleton[0], g_esp_color_skeleton[1], g_esp_color_skeleton[2], g_esp_color_skeleton[3]));
					render_skeleton_lines(draw, g_view_matrix, p_draw.skeleton, sk_color, screen_w, screen_h);
				}
			}
			// Chams (fill) + Glow — привязка к костям/хитбоксам 1:1 как в chams exxx
			if ((g_esp_hitbox_outline_fill || g_esp_hitbox_glow) && p.has_skeleton && p.skeleton_data.has_data)
			{
				PlayerData p_draw = p;
				skeleton_correct_by_hip(p_draw);
				draw_hitbox_outline_clipper(draw, g_view_matrix, screen_w, screen_h, p_draw, g_esp_hitbox_glow ? &s_glow_triangles : nullptr, 1.f);
			}
		}
	}

	static bool valid_bone(const float* p)
	{
		if (p[0] == 0.f && p[1] == 0.f && p[2] == 0.f) return false;
		if (!(std::isfinite)(p[0]) || !(std::isfinite)(p[1]) || !(std::isfinite)(p[2])) return false;
		if ((std::abs)(p[0]) > 10000.f || (std::abs)(p[1]) > 10000.f || (std::abs)(p[2]) > 10000.f) return false;
		return true;
	}

	// Рисуем одну ветку скелета полилинией — без рваных стыков и лесенки
	static void draw_skeleton_branch(ImDrawList* draw_list, const float* matrix, const float* const* world_pts, int count, ImU32 color, float screen_w, float screen_h)
	{
		ImVec2 screen_pts[8];
		int n = 0;
		for (int i = 0; i < count && n < 8; i++)
		{
			if (!valid_bone(world_pts[i])) return;
			float s[2];
			if (!world_to_screen(world_pts[i], s, matrix, screen_w, screen_h)) return;
			screen_pts[n++] = ImVec2(s[0], s[1]);
		}
		if (n < 2) return;
		draw_list->AddPolyline(screen_pts, n, color, ImDrawFlags_None, g_skeleton_thickness);
	}

	static void draw_skeleton(ImDrawList* draw_list, const float* matrix, const Skeleton& sk, ImU32 color, float screen_w, float screen_h)
	{
		const float* spine[] = { sk.Neck.position, sk.Spine.position, sk.Hip.position };
		const float* left_arm[] = { sk.Neck.position, sk.LeftUpperarm.position, sk.LeftForearm.position, sk.LeftHand.position };
		const float* right_arm[] = { sk.Neck.position, sk.RightUpperarm.position, sk.RightForearm.position, sk.RightHand.position };
		const float* left_leg[] = { sk.Hip.position, sk.LeftLeg.position, sk.LeftFoot.position };
		const float* right_leg[] = { sk.Hip.position, sk.RightLeg.position, sk.RightFoot.position };

		draw_skeleton_branch(draw_list, matrix, spine, 3, color, screen_w, screen_h);
		draw_skeleton_branch(draw_list, matrix, left_arm, 4, color, screen_w, screen_h);
		draw_skeleton_branch(draw_list, matrix, right_arm, 4, color, screen_w, screen_h);
		draw_skeleton_branch(draw_list, matrix, left_leg, 3, color, screen_w, screen_h);
		draw_skeleton_branch(draw_list, matrix, right_leg, 3, color, screen_w, screen_h);
	}

	void render_skeleton_lines(ImDrawList* d, const float* m, const Skeleton& s, ImU32 c, float w, float h)
	{
		draw_skeleton(d, m, s, c, w, h);
	}

	void get_hitbox_glow_triangles(std::vector<glow_vertex>& out)
	{
		out.swap(s_glow_triangles);
	}
}
