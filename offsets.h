#pragma once
#include <stdint.h>
#include <stddef.h>

#define RON_MENU_VERSION "v2.1"

/* ============================================================================
 * Ready or Not (PPSA18605) v01.001.008 — Verified PS5 Offsets (eboot.bin)
 * Extracted directly from PPSA18605 v01.001.008 unencrypted ELF reflection & code.
 * ============================================================================ */

/* Global Pointers (relative to eboot.bin base) */
#define OFF_GENGINE                          0x070AF178ULL
#define OFF_GWORLD                           0x070B2638ULL
#define OFF_GWHITE_TEXTURE                   0x06F8D918ULL

/* Native UE5 Engine Functions (relative to eboot.bin base) */
#define OFF_FN_FNAME_TOSTRING                0x001E63C0ULL /* FString (sret FString* Out, const FName* This) */
#define OFF_FN_FNAME_CTOR_WCHAR              0x0035A970ULL /* void (FName* Out, const uint16_t* Str, int32_t FindType) */
#define OFF_FN_FMEMORY_FREE                  0x00090CD0ULL /* void (void* Ptr) */

#define OFF_FN_PC_PROJECT_WORLD_TO_SCREEN    0x024C5640ULL /* bool (APlayerController*, const FVector*, FVector2D*, uint8_t) */
#define OFF_FN_GS_GET_PLAYER_CONTROLLER      0x024DB1E0ULL /* APlayerController* (UObject* WorldCtx, int32_t PlayerIdx) */
#define OFF_FN_GS_GET_ALL_ACTORS_OF_CLASS    0x024DC860ULL /* void (UObject* WorldCtx, UClass*, TArray<AActor*>*) */
#define OFF_FN_KSL_EXEC_CONSOLE_CMD          0x02609C90ULL /* void (UObject* WorldCtx, const FString* Cmd, APlayerController*) */

#define OFF_FN_ENGINE_GET_USER_SETTINGS      0x02B1EBA0ULL /* UGameUserSettings* (UEngine*) */
#define OFF_FN_ENGINE_GET_WORLD_FROM_CTX     0x02B2E670ULL /* UWorld* (UEngine*, UObject*, int32_t) */
#define OFF_FN_WORLD_GET_WORLD_SETTINGS      0x02BA2F00ULL /* AWorldSettings* (UWorld*, bool, bool) */

/* AHUD & UCanvas Native Rendering (relative to eboot.bin base) */
#define OFF_FN_HUD_POST_RENDER               0x0255D380ULL /* void AHUD::PostRender(AHUD*) */
#define OFF_FN_HUD_DRAW_HUD                  0x0255FD70ULL /* void AHUD::DrawHUD(AHUD*) */
#define OFF_FN_HUD_DRAW_TEXT                 0x0255AF00ULL /* void (AHUD*, const FString*, FLinearColor, float x, float y, UFont*, float scale, uint8_t bScalePos) */
#define OFF_FN_HUD_IS_CANVAS_VALID           0x02560130ULL /* bool (AHUD*) */
#define OFF_FN_CANVAS_K2_DRAW_BOX            0x02B4CD10ULL /* void (UCanvas*, FVector2D pos, FVector2D size, float thickness, FLinearColor) */
#define OFF_FN_CANVAS_K2_DRAW_LINE           0x02B4EDB0ULL /* void (UCanvas*, FVector2D a, FVector2D b, float thickness, FLinearColor) */
#define OFF_FN_CANVAS_DRAW_ITEM              0x02B56630ULL /* void (UCanvas*, void* FCanvasItem) */
#define OFF_FN_TILE_ITEM_CTOR                0x02B56BB0ULL /* void (void* FCanvasTileItem, const FVector2D* pos, void* FTexture, const FVector2D* size, const FLinearColor*) */

/* Ready or Not Gameplay & Class Functions (relative to eboot.bin base) */
#define OFF_FN_RON_CHAR_STATIC_CLASS         0x03D56C60ULL /* UClass* () — AReadyOrNotCharacter (size 0x1B30, parent of Player + AI) */
#define OFF_FN_PLAYER_CHAR_STATIC_CLASS      0x03D294D0ULL /* UClass* () — APlayerCharacter (size 0x3090, local player) */
#define OFF_FN_CYBER_CHAR_STATIC_CLASS       0x03C60040ULL /* UClass* () — ACyberneticCharacter (size 0x2890, AI NPCs) */
#define OFF_FN_BALLISTICS_SHIELD_STATIC_CLS  0x03BD9880ULL /* UClass* () — ABallisticsShield */
#define OFF_FN_BASE_MAG_WEAPON_STATIC_CLASS  0x03BEB1D0ULL /* UClass* () — ABaseMagazineWeapon */

#define OFF_FN_RON_SET_FOV                   0x0430B400ULL /* bool (float NewFOV) */
#define OFF_FN_RON_SET_RUN_SPEED             0x04025390ULL /* void (AReadyOrNotCharacter*, float Speed) */
#define OFF_FN_RON_CHAR_IS_SUSPECT           0x04390B00ULL /* bool (AReadyOrNotCharacter*) */
#define OFF_FN_RON_CHAR_IS_CIVILIAN          0x04393880ULL /* bool (AReadyOrNotCharacter*) */
#define OFF_FN_RON_CHAR_IS_DEAD              0x0437AF80ULL /* bool (AReadyOrNotCharacter*) */
#define OFF_FN_RON_CHAR_GET_EQUIP_WEAPON     0x0438FD50ULL /* ABaseMagazineWeapon* (AReadyOrNotCharacter*) */
#define OFF_FN_RON_CHAR_GET_EQUIP_ITEM       0x04397DE0ULL /* ABaseItem* (AReadyOrNotCharacter*) */
#define OFF_FN_RON_CHAR_GET_CURRENT_HEALTH   0x0438F7A0ULL /* float (AReadyOrNotCharacter*) */
#define OFF_FN_RON_CHAR_INCAPACITATE         0x04391420ULL /* void (AReadyOrNotCharacter*) — ProcessEvent Incapacitate */

#define OFF_FN_INV_ADD_ITEM                  0x04094420ULL /* bool (UInventoryComponent*, ABaseItem*) */
#define OFF_FN_INV_PUT_IN_HANDS              0x0408E730ULL /* void (UInventoryComponent*, ABaseItem*, bool bInstant, bool bForce, bool bMulticast) */
#define OFF_FN_INV_EQUIP_OF_TYPE             0x04095990ULL /* void (UInventoryComponent*, uint8_t ItemType) */

#define OFF_FN_CM_WEAKEN_ALL_ENEMIES         0x043B9FC0ULL /* void (UReadyOrNotCheatManager*) */
#define OFF_FN_CM_OPEN_ALL_DOORS             0x043BB3B0ULL /* void (UReadyOrNotCheatManager*) */
#define OFF_FN_CM_SET_DMG_MULT_WEAPONS       0x043BAFE0ULL /* void (UReadyOrNotCheatManager*, float Mult) */
#define OFF_FN_CM_SET_DMG_MULT_GRENADES      0x043BB000ULL /* void (UReadyOrNotCheatManager*, float Mult) */

/* VTable Byte Offsets (Verified directly from eboot.elf disassembly) */
#define VOFF_HUD_POST_RENDER                 0x07A0U /* AHUD::PostRender() -> 0x255D380 (called every frame!) */
#define VOFF_HUD_DRAW_HUD                    0x07A8U /* AHUD::DrawHUD() -> 0x255FD70 / 0x4124F90 */
#define VOFF_ACTOR_ENABLE_INPUT              0x0340U /* APlayerController::EnableInput(APlayerController*) -> 0x28C5570 */
#define VOFF_ACTOR_DISABLE_INPUT             0x0350U /* AReadyOrNotPlayerController::DisableInput(PC*) -> 0x4057FC0 (blocks + FlushPressedKeys!) */
#define VOFF_PC_SET_CONTROL_ROTATION         0x0770U /* AController::SetControlRotation(const FRotator&) */
#define VOFF_PC_ENABLE_CHEATS                0x0BA0U /* APlayerController::EnableCheats() */
#define VOFF_WS_SET_TIME_DILATION            0x0760U /* AWorldSettings::SetTimeDilation(float) */
#define VOFF_HEALTH_SET_LIMBS_MAX            0x05D0U /* UCharacterHealthComponent::SetCurrentLimbHealthToMax() */
#define VOFF_CHAR_IS_ARRESTED                0x0C78U /* AReadyOrNotCharacter::IsArrested() */
#define VOFF_CHAR_IS_SURRENDERED             0x0C90U /* AReadyOrNotCharacter::IsSurrendered() */
#define VOFF_CHAR_SURRENDER                  0x1200U /* AReadyOrNotCharacter::Surrender() */
#define VOFF_SCENE_GET_SOCKET_LOC            0x04E8U /* USceneComponent::GetSocketLocation(FName) */

/* Struct Field Offsets (Verified from UE5 FPropertyParams reflection & disassembly) */
#define OFF_UOBJECT_FLAGS                    0x0008U /* EObjectFlags (bit 0x60000000 = GC/PendingKill) */
#define OFF_UOBJECT_NAME                     0x0018U /* FName (8 bytes) */

#define OFF_ENGINE_GAME_VIEWPORT             0x0A58U /* UGameViewportClient* */
#define OFF_GAMEENGINE_GAME_INSTANCE         0x1078U /* UGameInstance* on UGameEngine */
#define OFF_VIEWPORT_WORLD                   0x0070U /* UWorld* */
#define OFF_VIEWPORT_GAME_INSTANCE           0x0078U /* UGameInstance* */
#define OFF_WORLD_OWNING_GAME_INSTANCE       0x01B8U /* UGameInstance* on UWorld */
#define OFF_GAMEINSTANCE_LOCALPLAYERS        0x0038U /* TArray<ULocalPlayer*> */
#define OFF_PLAYER_PC                        0x0030U /* APlayerController* */

#define OFF_PC_PAWN                          0x02E0U /* AController::Pawn (APawn*) — verified from K2_GetPawn */
#define OFF_PC_CONTROL_ROTATION              0x0318U /* FRotator (3 doubles) */
#define OFF_PC_ACK_PAWN                      0x0348U /* APlayerController::AcknowledgedPawn (APawn*) */
#define OFF_PC_MY_HUD                        0x0350U /* AHUD* */
#define OFF_PC_CAMERA_MGR                    0x0358U /* APlayerCameraManager* */
#define OFF_PC_CHEAT_MGR                     0x0408U /* UCheatManager* */

#define OFF_CAM_DEFAULT_FOV                  0x02B8U /* float */

#define OFF_HUD_CANVAS                       0x02F0U /* UCanvas* */
#define OFF_CANVAS_SIZEX                     0x0040U /* int32_t */
#define OFF_CANVAS_SIZEY                     0x0044U /* int32_t */
#define OFF_CANVAS_FCANVAS                   0x02E0U /* FCanvas* (must be non-NULL for DrawItem!) */

#define OFF_ACTOR_ROOT_COMP                  0x01A8U /* USceneComponent* */
#define OFF_SCENECOMP_REL_LOC                0x0130U /* FVector (3 doubles) */

#define OFF_CHAR_MESH                        0x0328U /* USkeletalMeshComponent* */
#define OFF_CHAR_MOVEMENT                    0x0330U /* UCharacterMovementComponent* */
#define OFF_MOVE_MAX_WALK_SPEED              0x0258U /* float */

#define OFF_RON_CHAR_HEALTH_COMP             0x0900U /* UCharacterHealthComponent* */
#define OFF_RON_CHAR_INV_COMP                0x0908U /* UInventoryComponent* */
#define OFF_RON_CHAR_DEFAULT_TEAM            0x1129U /* uint8_t */
#define OFF_RON_CHAR_QUICK_THROW             0x2430U /* ABaseItem* */
#define OFF_RON_CHAR_LEG_INJURY_SLOW         0x24ACU /* float */
#define OFF_RON_CHAR_CARRY_SLOW              0x24B0U /* float */
#define OFF_RON_CHAR_RUN_SPEED               0x2904U /* float */
#define OFF_RON_CHAR_SPEED_SPRINT            0x2918U /* float */
#define OFF_RON_CHAR_SPEED_SPRINT_MAX        0x291CU /* float */
#define OFF_RON_CHAR_CUR_RUN_PCT             0x293CU /* float */
#define OFF_RON_CHAR_MAX_RUN_PCT             0x2944U /* float */
#define OFF_RON_CHAR_WALK_MULT               0x2964U /* float */
#define OFF_RON_CHAR_PENDING_RECOIL          0x2A30U /* FVector (3 doubles) */

#define OFF_HEALTH_CURRENT                   0x00E0U /* float */
#define OFF_HEALTH_MAX                       0x00E4U /* float */
#define OFF_HEALTH_FLAGS                     0x00FCU /* uint8_t (bit 0 = bleeding/dead lock) */
#define OFF_HEALTH_STATUS                    0x0160U /* uint8_t (0=Full,1=Injured,3=Incapacitated,4=Dead) */
#define OFF_HEALTH_ENABLE_INCAP              0x0161U /* uint8_t (bit 0 = bEnableIncapacitation) */
#define OFF_HEALTH_INCAP_MULT                0x0164U /* float (IncapacitationHealthMultiplier) */
#define OFF_HEALTH_RIGHT_LEG                 0x0168U /* FLimbHealthData */
#define OFF_HEALTH_LEFT_LEG                  0x019CU
#define OFF_HEALTH_RIGHT_ARM                 0x01D0U
#define OFF_HEALTH_LEFT_ARM                  0x0204U
#define OFF_HEALTH_HEAD                      0x0238U
#define OFF_HEALTH_MAX_REVIVE                0x0280U /* float */
#define OFF_HEALTH_REM_REVIVE                0x028CU /* float */

#define OFF_INV_LAST_EQUIP_ITEM              0x01D0U /* ABaseItem* */
#define OFF_INV_LAST_EQUIP_WEAPON            0x01E0U /* ABaseWeapon* */
#define OFF_INV_ITEMS_ARRAY                  0x01F8U /* TArray<ABaseItem*> */

#define OFF_WEP_DAMAGE                       0x1020U /* float */
#define OFF_WEP_DEFAULT_DAMAGE               0x1034U /* float */
#define OFF_WEP_FIRE_RATE                    0x1038U /* float */
#define OFF_WEP_ADS_RECOIL_MULT              0x1174U /* float */
#define OFF_WEP_ADS_SPREAD_MULT              0x1178U /* float */
#define OFF_WEP_SPREAD_PATTERN               0x1188U /* FVector (3 doubles) */
#define OFF_WEP_PENDING_SPREAD               0x11A8U /* FVector (3 doubles) */
#define OFF_WEP_FIRST_SHOT_RECOIL            0x11E0U /* float */
#define OFF_WEP_FIRST_SHOT_SPREAD            0x11E4U /* float */
#define OFF_WEP_VEL_SPREAD_MULT              0x11ECU /* float */
#define OFF_WEP_VEL_RECOIL_MULT              0x11F0U /* float */
#define OFF_WEP_RECOIL_PITCH                 0x11F4U /* float */
#define OFF_WEP_RECOIL_YAW                   0x11F8U /* float */
#define OFF_WEP_REFIRE_DELAY                 0x11FCU /* float */
#define OFF_WEP_MAGAZINES                    0x16D0U /* TArray<FMagazine> */
#define OFF_WEP_CUR_MAG_IDX                  0x16E0U /* int32_t */
#define OFF_WEP_INF_AMMO_FLAGS               0x16F4U /* uint8_t (bit 0 = bInfiniteAmmo!) */

#define OFF_CM_FLAGS_30                      0x0030U /* bit 2 (0x04) = GodMode, bit 3 (0x08) = InfAmmo */
#define OFF_CM_FLAGS_37                      0x0037U /* bit 0 (0x01) = GlobalDmgWep, bit 1 (0x02) = GlobalDmgGren */
#define OFF_CM_DMG_MULT_WEP                  0x0038U /* float */
#define OFF_CM_DMG_MULT_GREN                 0x003CU /* float */
#define OFF_CM_FLAGS_40                      0x0040U /* bit 1 (0x02) = ObjMarkers, bit 2 (0x04) = EvidenceMarkers */
#define OFF_CM_FLAGS_41                      0x0041U /* bit 5 (0x20) = LaserEyes */
#define OFF_CM_FLAGS_42                      0x0042U /* bit 5 (0x20) = InfSWATItems, bit 7 (0x80) = AIMovement */
#define OFF_CM_FLAGS_43                      0x0043U /* bit 1 (0x02) = AITargeting */

/* UE5 Basic Structures */
typedef struct {
    float R, G, B, A;
} FLinearColor;

typedef struct {
    double X, Y;
} FVector2D;

typedef struct {
    double X, Y, Z;
} FVector;

typedef struct {
    double Pitch, Yaw, Roll;
} FRotator;

typedef struct {
    void   *Data;
    int32_t Num;
    int32_t Max;
} TArray;

typedef struct {
    uint16_t *Data;
    int32_t   Num;
    int32_t   Max;
} FString;

typedef struct {
    int32_t ComparisonIndex;
    int32_t Number;
} FName;
