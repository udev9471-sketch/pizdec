#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <cmath>
#include "imgui.h"
#include "glow_shader.h"

struct ImDrawList;
struct ImVec2;
struct ImFont;

namespace mem
{
	class Memory;
}

namespace esp
{
	struct Transform {
		
		float position[3];
		float rot[4];
	};

	struct Skeleton {
		Transform Head;
		Transform Neck;
		Transform Spine;
		Transform LeftShoulder;
		Transform LeftUpperarm;
		Transform LeftForearm;
		Transform LeftHand;
		Transform RightShoulder;
		Transform RightUpperarm;
		Transform RightForearm;
		Transform RightHand;
		Transform Hip;
		Transform LeftUpLeg;
		Transform LeftLeg;
		Transform LeftFoot;
		Transform LeftToeBase;
		Transform RightUpLeg;
		Transform RightLeg;
		Transform RightFoot;
		Transform RightToeBase;
	};

	static const int ESP_MAX_BONE_COUNT = 64;
	static const int ESP_MAX_HITBOX_COUNT = 32;

	struct Vec3 {
		float x, y, z;
		friend inline Vec3 operator+(const Vec3& a, const Vec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
		friend inline Vec3 operator-(const Vec3& a, const Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
		friend inline Vec3 operator*(const Vec3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
		friend inline Vec3 operator*(float s, const Vec3& a) { return { a.x * s, a.y * s, a.z * s }; }
		friend inline Vec3 operator/(const Vec3& a, float s) { float inv = 1.0f / s; return { a.x * inv, a.y * inv, a.z * inv }; }
		inline Vec3& operator+=(const Vec3& b) { x += b.x; y += b.y; z += b.z; return *this; }
		inline Vec3& operator-=(const Vec3& b) { x -= b.x; y -= b.y; z -= b.z; return *this; }
		inline Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
		inline Vec3& operator/=(float s) { float inv = 1.0f / s; x *= inv; y *= inv; z *= inv; return *this; }
	};
	inline float vec3_mag(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
	inline float vec3_dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline Vec3 vec3_cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	inline Vec3 vec3_normalize(const Vec3& v) { float m = vec3_mag(v); if (m < 0.0001f) return v; return v * (1.f / m); }
	struct Quat { float x, y, z, w; };

	struct SkeletonData {
		bool has_data = false;
		float bones[ESP_MAX_BONE_COUNT][3];
		Quat boneRotations[ESP_MAX_BONE_COUNT];
		bool valid[ESP_MAX_BONE_COUNT];
	};

	struct Hitbox {
		int bone;
		int type;
		Vec3 center;
		Vec3 size;
		int direction;
		bool valid;
	};

	struct HitboxData {
		bool has_data = false;
		int count = 0;
		Hitbox hitboxes[ESP_MAX_HITBOX_COUNT];
	};

	struct PlayerData
	{
		std::string name;
		int health = -1;
		int armor = -1;
		int money = -1;
		std::string weapon;
		uint32_t base = 0;
		uint32_t photon_base = 0;  // for avatar cache
		float x = 0.f, y = 0.f, z = 0.f;
		uint8_t team = 0;
		bool is_valid = false;
		Skeleton skeleton = {};
		SkeletonData skeleton_data = {};
		bool has_skeleton = false;  // set by get_skeleton_bones
	};

	// Cached pointers (updated by read_player_manager)
	extern uint32_t g_player_manager;
	extern uint32_t g_local_player;
	extern uint32_t g_cached_dict;

	// View matrix (updated by update_view_matrix)
	extern float g_view_matrix[16];
	extern bool g_matrix_valid;

	// Player list (updated by update_players)
	extern std::vector<PlayerData> g_players;

	struct GrenadeData {
		float x = 0.f, y = 0.f, z = 0.f;
		int id = 0;
	};
	extern std::vector<GrenadeData> g_grenades;
	extern uint32_t g_grenade_manager;

	// Костыль: место где граната "пропала" (вылетела из списка); рисуем радиус только для смока (по id)
	struct DeployedSmokeData {
		float x = 0.f, y = 0.f, z = 0.f;
		uint64_t added_ms = 0;
		int id = 0; // id гранаты, чтобы рисовать только смок
	};
	extern std::vector<DeployedSmokeData> g_deployed_smokes;
	// Молотов (id 94, 95): тот же радиус что смок, 8 сек, свой цвет
	struct DeployedMolotovData {
		float x = 0.f, y = 0.f, z = 0.f;
		uint64_t added_ms = 0;
		int id = 0;
	};
	extern std::vector<DeployedMolotovData> g_deployed_molotovs;

	// Enable/disable ESP drawing
	extern bool g_esp_enabled;
	// Per-element toggles
	extern bool g_esp_box;
	extern bool g_esp_hp;
	extern bool g_esp_name;
	extern bool g_esp_skeleton;
	extern float g_esp_color_skeleton[4];
	extern bool g_esp_hitbox_outline_fill;
	extern float g_esp_color_hitbox_fill[4];
	extern float g_esp_color_hitbox_fill_bottom[4];
	extern bool g_esp_hitbox_glow;
	extern float g_esp_glow_color[4];
	extern float g_esp_glow_radius;
	extern bool g_esp_weapon;
	extern bool g_esp_armor;
	extern bool g_esp_avatar;
	extern bool g_esp_grenades;
	// Смок: радиус, цвет, обводка, свечение, сглаживание, смещение свечения
	extern float g_esp_smoke_radius_m;
	extern float g_esp_smoke_circle_outline_color[4];
	extern float g_esp_molotov_circle_outline_color[4];
	extern float g_esp_molotov_radius_m;
	// Colors RGBA 0..1 (float[4] for ImGui::ColorEdit4)
	extern float g_esp_color_box[4];
	extern float g_esp_color_name[4];
	extern float g_esp_color_hp_full[4];
	extern float g_esp_color_hp_low[4];
	extern float g_esp_color_armor[4];
	extern float g_esp_color_armor_low[4];
	extern float g_esp_color_weapon[4];

	// Fonts (set from overlay): Verdana 12 for names, pixel for HP, Weapons for weapon icons
	extern ImFont* g_esp_font_name;
	extern ImFont* g_esp_font_hp;
	extern ImFont* g_esp_font_weapons;

	// Aimbot
	extern bool g_aimbot_enabled;
	extern float g_aimbot_fov;
	extern bool g_aimbot_fov_enabled;
	extern bool g_aimbot_fov_display;
	// Проверка видимости по коллайдерам для аимбота
	extern bool g_aimbot_visible_check;
	// Время return aim (мс). 0 = выкл (обычный аим).
	extern float g_aimbot_return_ms;
	// Anti-aim: включить дёргание камеры вверх/вниз вместо наведения в цель.
	extern bool g_antiaim_enabled;
	// Амплитуда anti-aim по pitch (в градусах).
	extern float g_antiaim_pitch_amp;
	// Амплитуда anti-aim по yaw (в градусах).
	extern float g_antiaim_yaw_amp;
	extern int g_aimbot_key;
	extern int g_aimbot_mode;
	extern int g_aimbot_target;
	extern float g_aimbot_smooth;

	bool get_camera_position_from_aim_controller(mem::Memory* mem, uint32_t aim_controller, float* out_x, float* out_y, float* out_z);

	// Read PlayerManager from unity_base using Offsets, update g_*.
	bool read_player_manager(mem::Memory* mem, size_t unity_base);
	// Тихо обновить указатели из памяти (без лога, без сброса при ошибке). Вызывать периодически, чтобы ESP не пропадал после смерти/нового раунда.
	void refresh_player_manager_cache(mem::Memory* mem, size_t unity_base);

	// Update view matrix from local_player. Call when memory ready.
	HitboxData get_real_hitboxes(const SkeletonData& skeleton);
	void update_view_matrix(mem::Memory* mem);

	// Update g_players from cached_dict; filter by local_team. Call when memory ready.
	void update_players(mem::Memory* mem, size_t unity_base);

	// Update g_grenades from grenade manager. Call when memory ready.
	void update_grenades(mem::Memory* mem);

	// Bolt inventory (for skinchanger)
	uint32_t get_bolt_inventory_instance(mem::Memory* mem, size_t unity_base);
	uint32_t get_bolt_skins_dict(mem::Memory* mem, uint32_t bolt_instance);

	// Read skeleton bones for a player. Fills out_skeleton and out_skeleton_data. Returns true if at least head/neck valid.
	bool get_skeleton_bones(mem::Memory* mem, uint32_t player_base, Skeleton& out_skeleton, SkeletonData& out_skeleton_data);

	// Internal: world_to_screen and skeleton drawing (used by render and skeleton code).
	bool world_to_screen(const float* pos, float* out, const float* matrix, float width, float height);
	void render_skeleton_lines(ImDrawList* draw_list, const float* matrix, const Skeleton& sk, ImU32 color, float screen_w, float screen_h);

	/// Луч через центр экрана (как в ааа: unproject NDC). Возвращает true если луч получен.
	bool GetRayFromScreenCenter(const float* viewProj, Vec3& origin, Vec3& dir);
	/// Цель в прицеле по лучу с проверкой стены по карте (1:1 логика ааа). nullptr если нет цели.
	const PlayerData* GetEntityInCrosshairWithMapCheck(const Vec3& rayOrigin, const Vec3& rayDir, float maxWallDist, const std::vector<PlayerData>& players, uint8_t local_team);
	/// Сместить позицию игрока (x,y,z + все кости скелета) на (dx,dy,dz) — для предикта триггера.
	void OffsetPlayerForPrediction(PlayerData& p, float dx, float dy, float dz);

	// Draw ESP (boxes, names, health, skeleton) to ImGui background draw list. Call after update_*.
	void render(ImDrawList* draw, float screen_w, float screen_h);

	// Glow: fill out with silhouette triangles (3 vertices per triangle, screen coords). Call after render().
	void get_hitbox_glow_triangles(std::vector<glow_vertex>& out);
}
