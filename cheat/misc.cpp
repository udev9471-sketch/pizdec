#include "misc.h"
#include "memory.h"
#include "esp.h"
#include "Offset.h"
#include <windows.h>
#include <string>

namespace misc
{
	bool g_misc_stop_enabled = false;
	int g_misc_stop_key = 0;
	bool g_misc_teleport_enabled = false;
	int g_misc_teleport_key = 0;
	bool g_misc_stop_active = false;
	bool g_misc_teleport_active = false;
	bool g_misc_show_material = false;

	bool g_fov_enabled = false;
	float g_fov_value = 90.0f;
	bool g_thirdperson_enabled = false;
	float g_thirdperson_dist = 2.0f;

	bool g_crouch_enabled = false;
	bool g_aim_enabled = false;
	bool g_jump_enabled = false;
	bool g_shoot_enabled = false;

	static bool s_last_stop_state = false;

	// Локальный Reader для Unity-строк (упрощённая копия из esp.cpp).
	static bool read_unity_string(mem::Memory* mem, uint32_t string_ptr, std::string& out)
	{
		if (!string_ptr || !mem) return false;
		int32_t length = 0;
		if (!mem->Read(string_ptr + 0x8, &length, sizeof(length))) return false;
		if (length <= 0 || length > 64) return false;
		std::string result;
		result.reserve((size_t)length);
		for (int i = 0; i < length; ++i)
		{
			char16_t ch = 0;
			if (!mem->Read(string_ptr + 0xC + i * (int)sizeof(char16_t), &ch, sizeof(ch)))
				return false;
			if (ch < 0x80)
				result.push_back((char)ch);
			else if (ch < 0x800)
			{
				result.push_back((char)(0xC0 | (ch >> 6)));
				result.push_back((char)(0x80 | (ch & 0x3F)));
			}
			else if (ch < 0xD800 || ch > 0xDFFF)
			{
				result.push_back((char)(0xE0 | (ch >> 12)));
				result.push_back((char)(0x80 | ((ch >> 6) & 0x3F)));
				result.push_back((char)(0x80 | (ch & 0x3F)));
			}
		}
		out.swap(result);
		return true;
	}

	void set_local_health(mem::Memory* mem, int health_value)
	{
		if (!mem || !mem->IsReady())
			return;

		if (health_value < 0)
			health_value = 0;

		uint32_t player_base = esp::g_local_player;
		if (player_base < 0x10000)
			return;

		uint32_t photon = 0;
		if (!mem->Read(player_base + Offsets::Player_::Photon, &photon, sizeof(photon)) || !photon)
			return;

		uint32_t props = 0;
		if (!mem->Read(photon + Offsets::Photon_::Props, &props, sizeof(props)) || !props)
			return;

		auto try_key = [&](uint32_t k_ptr, uint32_t v_ptr) -> bool {
			if (!k_ptr || !v_ptr) return false;
			std::string key;
			if (!read_unity_string(mem, k_ptr, key))
				return false;
			// Имя поля может быть "health" или содержать это слово.
			if (key.find("health") == std::string::npos)
				return false;
			// В v_ptr по +0x08 лежит int (как в get_photon_property_int).
			mem->Write(v_ptr + 0x08, &health_value, sizeof(health_value));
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
					return;
			}
		}

		uint32_t entries = 0;
		mem->Read(props + 0x0C, &entries, sizeof(entries));
		if (!entries)
			return;
		int count = 0;
		mem->Read(entries + 0x0C, &count, sizeof(count));
		if (count <= 0 || count >= 256)
			return;

		for (int i = 0; i < count; i++)
		{
			uint32_t entry = entries + 0x10 + (i * 16);
			uint32_t k_ptr = 0, v_ptr = 0;
			mem->Read(entry + 0x08, &k_ptr, sizeof(k_ptr));
			mem->Read(entry + 0x0C, &v_ptr, sizeof(v_ptr));
			if (try_key(k_ptr, v_ptr))
				return;
		}
	}

	void set_local_badge(mem::Memory* mem, const char* prop_substr, int badge_id)
	{
		if (!mem || !mem->IsReady())
			return;

		if (!prop_substr || !*prop_substr)
			return;

		// Проходимся по всем игрокам из esp::g_players и каждому ставим badgeId.
		for (const auto& pl : esp::g_players)
		{
			uint32_t player_base = pl.base;
			if (player_base < 0x10000)
				continue;

			uint32_t photon = 0;
			if (!mem->Read(player_base + Offsets::Player_::Photon, &photon, sizeof(photon)) || !photon)
				continue;

			uint32_t props = 0;
			if (!mem->Read(photon + Offsets::Photon_::Props, &props, sizeof(props)) || !props)
				continue;

			auto try_key = [&](uint32_t k_ptr, uint32_t v_ptr) -> bool {
				if (!k_ptr || !v_ptr) return false;
				std::string key;
				if (!read_unity_string(mem, k_ptr, key))
					return false;
				// Ищем свойство, в имени которого есть введённая подстрока prop_substr.
				if (key.find(prop_substr) == std::string::npos)
					return false;
				// В v_ptr по +0x08 лежит int (как в get_photon_property_int).
				mem->Write(v_ptr + 0x08, &badge_id, sizeof(badge_id));
				return true;
			};

			uint32_t buckets_array = 0;
			int bucket_count = 0;
			mem->Read(props + 0x08, &buckets_array, sizeof(buckets_array));
			mem->Read(props + 0x0C, &bucket_count, sizeof(bucket_count));
			bool done_for_player = false;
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
						done_for_player = true;
						break;
					}
				}
			}

			if (done_for_player)
				continue;

			uint32_t entries = 0;
			mem->Read(props + 0x0C, &entries, sizeof(entries));
			if (!entries)
				continue;
			int count = 0;
			mem->Read(entries + 0x0C, &count, sizeof(count));
			if (count <= 0 || count >= 256)
				continue;

			for (int i = 0; i < count; i++)
			{
				uint32_t entry = entries + 0x10 + (i * 16);
				uint32_t k_ptr = 0, v_ptr = 0;
				mem->Read(entry + 0x08, &k_ptr, sizeof(k_ptr));
				mem->Read(entry + 0x0C, &v_ptr, sizeof(v_ptr));
				if (try_key(k_ptr, v_ptr))
					break;
			}
		}
	}

	void run(mem::Memory* mem, size_t unity_base)
	{
		(void)unity_base;
		if (!mem || !mem->IsReady()) return;

		// Toggle по нажатию клавиши (edge trigger)
		auto key_pressed_edge = [](int vk) {
			if (vk <= 0) return false;
			return (GetAsyncKeyState(vk) & 1) != 0;
		};

		// --- Stop ---
		if (!g_misc_stop_enabled) {
			if (s_last_stop_state) {
				for (const auto& p : esp::g_players) {
					if (p.base > 0x10000) {
						uint32_t network_controller = 0;
						if (mem->Read(p.base + 0x60, &network_controller, sizeof(network_controller)) && network_controller > 0x10000) {
							bool stop_val = false;
							mem->Write(network_controller + 0x74, &stop_val, sizeof(bool));
						}
					}
				}
				s_last_stop_state = false;
			}
			g_misc_stop_active = false;
		} else {
			if (g_misc_stop_key != 0 && key_pressed_edge(g_misc_stop_key))
				g_misc_stop_active = !g_misc_stop_active;

			if (g_misc_stop_active) {
				for (const auto& p : esp::g_players) {
					if (p.base > 0x10000) {
						uint32_t network_controller = 0;
						if (mem->Read(p.base + 0x60, &network_controller, sizeof(network_controller)) && network_controller > 0x10000) {
							bool stop_val = true;
							mem->Write(network_controller + 0x74, &stop_val, sizeof(bool));
						}
					}
				}
				s_last_stop_state = true;
			} else if (s_last_stop_state) {
				for (const auto& p : esp::g_players) {
					if (p.base > 0x10000) {
						uint32_t network_controller = 0;
						if (mem->Read(p.base + 0x60, &network_controller, sizeof(network_controller)) && network_controller > 0x10000) {
							bool stop_val = false;
							mem->Write(network_controller + 0x74, &stop_val, sizeof(bool));
						}
					}
				}
				s_last_stop_state = false;
			}
		}

		if (!g_misc_teleport_enabled) {
			g_misc_teleport_active = false;
		} else {
			if (g_misc_teleport_key != 0 && key_pressed_edge(g_misc_teleport_key))
				g_misc_teleport_active = !g_misc_teleport_active;

			if (esp::g_local_player != 0) {
				uint32_t photon_view = 0;
				if (mem->Read(esp::g_local_player + 0xB8, &photon_view, sizeof(photon_view)) && photon_view > 0x10000) {
					int sync_mode = g_misc_teleport_active ? 0 : 2; // 0 = Off, 2 = Unreliable
					mem->Write(photon_view + 0x2C, &sync_mode, sizeof(int));
				}
			}
		}

		// --- Camera Logic (FOV & Thirdperson) ---
		if (esp::g_local_player != 0)
		{
			uint32_t cam_holder = 0;
			if (mem->Read(esp::g_local_player + 0x78, &cam_holder, sizeof(cam_holder)) && cam_holder)
			{
				// FOV
				if (g_fov_enabled)
				{
					uint32_t zoomer = 0;
					if (mem->Read(cam_holder + Offsets::PlayerMainCamera_::CameraScopeZoomer, &zoomer, sizeof(zoomer)) && zoomer)
					{
						mem->Write(zoomer + Offsets::CameraScopeZoomer_::Fov, &g_fov_value, sizeof(float));
					}
				}

				// Thirdperson (Experimental)
				if (g_thirdperson_enabled)
				{
					// Попробуем все возможные трансфермы, которые могут отвечать за положение камеры
					uint32_t targets[] = { 0, 0, 0, 0, 0 };
					
					// 1. _mainCameraHolder (0x14) в PlayerController
					mem->Read(esp::g_local_player + 0x14, &targets[0], sizeof(uint32_t));
					
					// 2. Transform (0x1C) в PlayerMainCamera (0x78)
					uint32_t cam_main = 0;
					if (mem->Read(esp::g_local_player + 0x78, &cam_main, sizeof(cam_main)) && cam_main)
						mem->Read(cam_main + 0x1C, &targets[1], sizeof(uint32_t));

					// 3. camTransform (0x54) в AimController (0x44)
					uint32_t aim = 0;
					if (mem->Read(esp::g_local_player + 0x44, &aim, sizeof(aim)) && aim)
						mem->Read(aim + 0x54, &targets[2], sizeof(uint32_t));

					// 4. Transform (0x88) в PlayerFPSCamera (0x7C)
					uint32_t cam_fps = 0;
					if (mem->Read(esp::g_local_player + 0x7C, &cam_fps, sizeof(cam_fps)) && cam_fps)
						mem->Read(cam_fps + 0x88, &targets[3], sizeof(uint32_t));

					// 5. Transform (0x84) в PlayerController
					mem->Read(esp::g_local_player + 0x84, &targets[4], sizeof(uint32_t));

					for (uint32_t trans : targets)
					{
						if (!trans) continue;

						uint32_t itr = 0;
						mem->Read(trans + 0x64, &itr, sizeof(itr));
						if (!itr) mem->Read(trans + 0x38, &itr, sizeof(itr));

						if (itr)
						{
							float z = -g_thirdperson_dist;
							float y = g_thirdperson_dist * 0.3f; 
							
							mem->Write(itr + 0x10, &z, sizeof(float)); // localPosition.z
							mem->Write(itr + 0x0C, &y, sizeof(float)); // localPosition.y
						}
					}
				}
			}
		}

		// --- Controls Logic (Crouch, Aim, Jump, Shoot) ---
		static uint32_t s_player_controls_static = 0;
		if (s_player_controls_static == 0)
		{
			uint32_t klass = 0;
			if (mem->Read(unity_base + Offsets::PlayerControls_::TypeInfo, &klass, sizeof(klass)) && klass)
			{
				mem->Read(klass + 0x5C, &s_player_controls_static, sizeof(s_player_controls_static));
			}
		}

		if (s_player_controls_static)
		{
			uint32_t instance = 0;
			if (mem->Read(s_player_controls_static + Offsets::PlayerControls_::Instance, &instance, sizeof(instance)) && instance)
			{
				uint32_t hud = 0;
				if (mem->Read(instance + Offsets::PlayerControls_::HUDView, &hud, sizeof(hud)) && hud)
				{
					auto force_button = [&](uintptr_t button_offset, bool enabled) {
						uint32_t button = 0;
						if (mem->Read(hud + button_offset, &button, sizeof(button)) && button)
						{
							// Мы пишем состояние каждый кадр. 
							// Если чекбокс выключен, мы не трогаем кнопку (даем игроку нажимать самому).
							if (enabled)
							{
								bool val = true;
								mem->Write(button + Offsets::InteractableButton_::IsButtonPressed, &val, sizeof(bool));
							}
						}
					};

					force_button(Offsets::HUDView_::CrouchButton, g_crouch_enabled);
					force_button(Offsets::HUDView_::AimButton, g_aim_enabled);
					force_button(Offsets::HUDView_::JumpButton, g_jump_enabled);
					force_button(Offsets::HUDView_::ShootButton, g_shoot_enabled);
				}
			}
		}
	}
}
