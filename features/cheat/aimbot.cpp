#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "aimbot.h"
#include "esp.h"
#include "Offset.h"
#include "memory.h"
#include "imgui.h"
#include "map_service.h"
#include "triggerbot.h"
#include <windows.h>
#include <cmath>
#include <algorithm>
#include <chrono>

namespace aimbot
{
	static const int BONE_HEAD = 0;
	static const int BONE_SPINE = 2;
	static const int BONE_HIP = 13;

	static int get_target_bone() { 
		// Only Head or Spine (Body)
		if (esp::g_aimbot_target == 0) return BONE_HEAD;
		return BONE_SPINE;
	}

	static void get_target_world_position(const esp::PlayerData& p, float* out_x, float* out_y, float* out_z)
	{
		int bone = get_target_bone();
		if (bone < 0 || bone >= esp::ESP_MAX_BONE_COUNT || !p.skeleton_data.valid[bone]) return;
		
		float hx = p.skeleton_data.bones[bone][0];
		float hy = p.skeleton_data.bones[bone][1];
		float hz = p.skeleton_data.bones[bone][2];

		// Bone correction logic (from original)
		if (p.skeleton_data.valid[BONE_HIP])
		{
			float hip_x = p.skeleton_data.bones[BONE_HIP][0];
			float hip_y = p.skeleton_data.bones[BONE_HIP][1];
			float hip_z = p.skeleton_data.bones[BONE_HIP][2];
			float dx = std::fabs(hip_x - p.x);
			float dy = std::fabs(hip_y - p.y);
			float dz = std::fabs(hip_z - p.z);
			if (dx > 0.23f || dz > 0.23f || dy > 1.1f)
			{
				float ox = p.x - hip_x;
				float oy = p.y - hip_y + 0.9f;
				float oz = p.z - hip_z;
				hx += ox; hy += oy; hz += oz;
			}
		}

		// Если наводимся в голову, смещаем точку чуть выше (на 0.12 юнита),
		// чтобы попадать именно в лоб/верхнюю часть головы, а не в шею.
		if (bone == BONE_HEAD) {
			hy += 0.12f;
		}

		*out_x = hx; *out_y = hy; *out_z = hz;
	}

	static void calc_angles_to_target(float camX, float camY, float camZ, float tX, float tY, float tZ, float* out_pitch, float* out_yaw)
	{
		float dx = tX - camX, dy = tY - camY, dz = tZ - camZ;
		float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (dist < 0.001f) { *out_pitch = 0.f; *out_yaw = 0.f; return; }
		const float rad2deg = 57.2957795f;
		*out_yaw = std::atan2(dx, dz) * rad2deg;
		*out_pitch = -std::asin(dy / dist) * rad2deg;
	}

	static float angle_diff_deg(float a1, float a2)
	{
		float d = std::fmod(a1 - a2 + 180.0f, 360.0f);
		if (d < 0.f) d += 360.0f;
		d -= 180.0f;
		return std::fabs(d);
	}

	void run(mem::Memory* mem)
	{
		using namespace std::chrono;
		static bool s_return_armed = false;
		static float s_return_orig_vec[3] = { 0.f, 0.f, 0.f };
		static bool s_done_for_press = false;

		if (!esp::g_aimbot_enabled || !mem || !mem->IsReady())
			return;
		if (esp::g_local_player < 0x10000)
			return;

		static bool toggle_state = false;
		if (esp::g_aimbot_mode == 1 && esp::g_aimbot_key != 0 && (GetAsyncKeyState(esp::g_aimbot_key) & 1))
			toggle_state = !toggle_state;

		bool bind_active = false;
		if (esp::g_aimbot_key != 0) {
			bind_active = (esp::g_aimbot_mode == 0) ? (GetAsyncKeyState(esp::g_aimbot_key) & 0x8000) != 0 : toggle_state;
		}

		if (!bind_active) {
			s_return_armed = false;
			s_done_for_press = false;
			return;
		}

		if (s_done_for_press) return;

		uint32_t aim_controller = 0;
		if (!mem->Read(esp::g_local_player + Offsets::Player_::AimController, &aim_controller, sizeof(aim_controller)) || !aim_controller) return;

		uint32_t aiming_data = 0;
		if (!mem->Read(aim_controller + Offsets::AimController_::AimingData, &aiming_data, sizeof(aiming_data)) || !aiming_data) return;

		float cam_x, cam_y, cam_z;
		if (!esp::get_camera_position_from_aim_controller(mem, aim_controller, &cam_x, &cam_y, &cam_z)) return;

		uint8_t local_team = 0;
		mem->Read(esp::g_local_player + Offsets::Player_::Team, &local_team, sizeof(local_team));

		float cam_pitch, cam_yaw;
		mem->Read(aiming_data + Offsets::AimingData_::Pitch, &cam_pitch, sizeof(float));
		mem->Read(aiming_data + Offsets::AimingData_::Yaw, &cam_yaw, sizeof(float));

		int best_idx = -1;
		float best_angle = esp::g_aimbot_fov + 1.0f;
		float target_pos[3] = { 0.f, 0.f, 0.f };

		for (size_t i = 0; i < esp::g_players.size(); i++)
		{
			const esp::PlayerData& p = esp::g_players[i];
			if (!p.is_valid || !p.has_skeleton || p.base == esp::g_local_player || (p.team != 0 && p.team == local_team) || p.health < 1) continue;

			float hx, hy, hz;
			get_target_world_position(p, &hx, &hy, &hz);
			if (std::fabs(hx) < 0.001f) continue;

			if (esp::g_aimbot_visible_check && map_service::g_loaded) {
				esp::Vec3 origin{ cam_x, cam_y, cam_z };
				esp::Vec3 diff = { hx - origin.x, hy - origin.y, hz - origin.z };
				float dist = esp::vec3_mag(diff);
				if (dist > 0.01f) {
					MapVector3 mo(origin.x, origin.y, origin.z), md(diff.x / dist, diff.y / dist, diff.z / dist);
					if (map_service::RaycastWallClosest(mo, md, dist - 0.05f) < dist - 0.05f) continue;
				}
			}

			float p_val, y_val;
			calc_angles_to_target(cam_x, cam_y, cam_z, hx, hy, hz, &p_val, &y_val);
			float angle = std::sqrt(std::pow(angle_diff_deg(p_val, cam_pitch), 2) + std::pow(angle_diff_deg(y_val, cam_yaw), 2));

			if (angle < best_angle) {
				best_angle = angle;
				best_idx = (int)i;
				target_pos[0] = hx; target_pos[1] = hy; target_pos[2] = hz;
			}
		}

		if (best_idx < 0) {
			s_return_armed = false;
			return;
		}

		float pitch, yaw;
		calc_angles_to_target(cam_x, cam_y, cam_z, target_pos[0], target_pos[1], target_pos[2], &pitch, &yaw);
		float vec[3] = { pitch, yaw, 0.0f };

		// Режим return aim
		if (esp::g_aimbot_return_ms > 0.0f) {
			if (!s_return_armed) {
				// Запоминаем куда смотрели до начала наведения
				mem->Read(aiming_data + Offsets::AimingData_::PitchYawVec3, s_return_orig_vec, sizeof(s_return_orig_vec));
				s_return_armed = true;
			}

			if (!triggerbot::g_trigger_fired) {
				// Пока выстрела нет — жестко держим цель
				for (int i = 0; i < 10; i++) {
					mem->Write(aiming_data + Offsets::AimingData_::PitchYawVec3, vec, sizeof(vec));
					mem->Write(aiming_data + Offsets::AimingData_::SecondVec3, vec, sizeof(vec));
				}
			} else {
				// Произошел выстрел — возвращаем камеру назад и блокируем аим до следующего нажатия
				for (int i = 0; i < 10; i++) {
					mem->Write(aiming_data + Offsets::AimingData_::PitchYawVec3, s_return_orig_vec, sizeof(s_return_orig_vec));
					mem->Write(aiming_data + Offsets::AimingData_::SecondVec3, s_return_orig_vec, sizeof(s_return_orig_vec));
				}
				s_return_armed = false;
				s_done_for_press = true;
			}
		} else {
			// Обычный Hard Lock без возврата
			for (int i = 0; i < 10; i++) {
				mem->Write(aiming_data + Offsets::AimingData_::PitchYawVec3, vec, sizeof(vec));
				mem->Write(aiming_data + Offsets::AimingData_::SecondVec3, vec, sizeof(vec));
			}
		}
	}

	void draw_fov(ImDrawList* draw, float screen_w, float screen_h)
	{
		if (!draw || !esp::g_aimbot_fov_display || screen_w <= 0 || screen_h <= 0) return;
		float cx = screen_w * 0.5f, cy = screen_h * 0.5f;
		float fov_deg = std::clamp(esp::g_aimbot_fov, 1.f, 180.f);
		float half_vfov_rad = 35.f * (3.14159265f / 180.0f);
		float radius = (cy / std::tan(half_vfov_rad)) * std::tan(fov_deg * 0.5f * (3.14159265f / 180.0f));
		draw->AddCircle(ImVec2(cx, cy), radius, IM_COL32(255, 255, 255, 180), 32, 1.5f);
	}
}
