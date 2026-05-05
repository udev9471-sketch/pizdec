#pragma once

#include <cstdint>

namespace Offsets
{
	constexpr uintptr_t PlayerManager = 119640952;

	namespace PlayerManager_
	{
		constexpr uintptr_t LocalPlayer = 0x3C;
		constexpr uintptr_t CachedDict   = 0x18;
	}

	namespace Dict_
	{
		constexpr uintptr_t Count = 0x10;
		constexpr uintptr_t Array = 0x0C;
		constexpr uintptr_t EntrySize = 0x10;
		constexpr uintptr_t EntryValue = 0x1C;
	}

	namespace CamChain_
	{
		constexpr uintptr_t LocalPlayer_CamHolder = 0x78;
		constexpr uintptr_t CamHolder_Cam = 0x10;
		constexpr uintptr_t Cam_MatrixPtr = 0x08;
		constexpr uintptr_t MatrixOffset = 0xE8;
	}

	namespace Player_
	{
		constexpr uintptr_t Transform = 0x50;
		constexpr uintptr_t Team = 0x3D;
		constexpr uintptr_t Photon = 0xC4;
		constexpr uintptr_t PlayerCharacterView = 0x68;
		constexpr uintptr_t AimController = 0x44;
	}

	// lastr: AimController aimingData 0x5C, FPSCamera 0x50, camTransform 0x54. AimingData: pitch,yaw at 0x10+0x14, write vec3 to 0x10 and 0x1C
	namespace AimController_
	{
		constexpr uintptr_t AimingData = 0x5C;
		constexpr uintptr_t FPSCamera = 0x50;
		constexpr uintptr_t camTransform = 0x54;
	}

	namespace AimingData_
	{
		constexpr uintptr_t Pitch = 0x10;   // float
		constexpr uintptr_t Yaw = 0x14;     // float (lastr: pitch at 0x10, yaw at 0x14)
		constexpr uintptr_t PitchYawVec3 = 0x10;  // 3 floats
		constexpr uintptr_t SecondVec3 = 0x1C;    // 3 floats, write same as PitchYawVec3
	}

	namespace PlayerCharacterView_
	{
		constexpr uintptr_t BipedMap = 0x24;
	}

	namespace BipedMap_
	{
		constexpr uintptr_t BoneArray = 0x10;
	}

	namespace TransformBone_
	{
		constexpr uintptr_t TransObj = 0x8;
		constexpr uintptr_t Matrix = 0x20;
		constexpr uintptr_t Index = 0x24;
	}
	namespace TransformMatrix_
	{
		constexpr uintptr_t List = 0x18;
		constexpr uintptr_t Indices = 0x1C;
	}

	namespace Transform_
	{
		constexpr uintptr_t Internal1 = 0x64;
		constexpr uintptr_t Internal2 = 0x38;
		constexpr uintptr_t Position = 0x3C;
	}

	namespace Photon_
	{
		constexpr uintptr_t NamePtr = 0x10;
		constexpr uintptr_t Props = 0x1C;
	}

	// PlayerController (local player = same base)
	namespace PlayerController_
	{
		constexpr uintptr_t Team = 0x3D;
		constexpr uintptr_t WeaponryController = 0x48;
		constexpr uintptr_t PhotonView = 0xB8;
	}

	namespace WeaponryController_
	{
		constexpr uintptr_t CurrentWeapon = 0x58;
	}

	namespace GunController_
	{
		constexpr uintptr_t ShootingState = 0xCC;  // 3 = LoopShooting
	}

	// Bolt inventory (BoltInventory type)
	constexpr uintptr_t BoltInventory_TypeInfo = 119624140;
	constexpr uintptr_t BoltInventory_SkinsDict = 0x7C;

	namespace PlayerMainCamera_
	{
		constexpr uintptr_t Camera = 0x10;
		constexpr uintptr_t CameraScopeZoomer = 0x14;
		constexpr uintptr_t Transform = 0x1C;
	}

	namespace CameraScopeZoomer_
	{
		constexpr uintptr_t Fov = 0x1C;
	}

	namespace PlayerControls_
	{
		constexpr uintptr_t TypeInfo = 119640892; // Axlebolt.Standoff.Controls.PlayerControls_TypeInfo
		constexpr uintptr_t Instance = 0x0;
		constexpr uintptr_t HUDView = 0x5C;
	}

	namespace HUDView_
	{
		constexpr uintptr_t AimButton = 0x20;
		constexpr uintptr_t CrouchButton = 0x40; // ClingingButton
		constexpr uintptr_t ShootButton = 0x44;
		constexpr uintptr_t JumpButton = 0x60;
	}

	namespace InteractableButton_
	{
		constexpr uintptr_t IsButtonPressed = 0x54;
	}
}

