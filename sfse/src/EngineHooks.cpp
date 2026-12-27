	// Copyright (C) 2026  alexhcx

    //This program is free software: you can redistribute it and/or modify
    //it under the terms of the GNU General Public License as published by
    //the Free Software Foundation, either version 3 of the License, or
    //(at your option) any later version.

    //This program is distributed in the hope that it will be useful,
    //but WITHOUT ANY WARRANTY; without even the implied warranty of
    //MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    //GNU General Public License for more details.
		
	//You should have received a copy of the GNU General Public License
    //along with this program.  If not, see <https://www.gnu.org/licenses/>.

	//Source code: https://github.com/Alexhcx/STQC-Starfield-Texture-Quality-Control
	//Email me: ale.df.hc@gmail.com

#include "EngineHooks.h"
#include "Version.h"
#include "EngineSettings.h"
#include "ModulePath.h"
#include "ModuleVersion.h"
#include "hooks/CodeBuf.h"
#include "TextureController.h"
#include "RE/B/BSCRC32.h"
#include "RE/P/PlayerCamera.h"
#include "SFSE/Logger.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <filesystem>
#include <fstream>
#include <intrin.h>
#include <memory>
#include <new>
#include <Psapi.h>
#include <shared_mutex>
#include <thread>
#include <TlHelp32.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <wrl/client.h>

// Windows wingdi.h defines ERROR as 0, colliding with REX::ERROR
#ifdef ERROR
#	undef ERROR
#endif

namespace STQC
{
	namespace
	{
		// -------------------------------------------------------------------------
		// Verified Starfield.exe v1.16.244 RVAs (ImageBase = 0x140000000)
		// Every site is verified against its exact expected machine-code bytes
		// before patching so future exe updates never crash.
		// -------------------------------------------------------------------------
		constexpr std::uintptr_t kRvaSpinlockAcquire         = 0x00323460;  // 16 bytes (BlockAllocator / Streamline spinlock acquire)
		constexpr std::uintptr_t kRvaOnDisplaySettingChanged = 0x0083CF60;  // 24 bytes (OnDisplaySettingChanged(RE::Setting*) — updates view FG/Upscaler + SL DLSS-G swapchain)
		constexpr std::uintptr_t kRvaEndOfFrameTrimCtx       = 0x029116FC;  // 10 bytes (lea rcx,[rbp-11h]; call 0x1429110C0; nop)
		constexpr std::uintptr_t kRvaEndOfFrameTrimCall      = 0x02911700;  // 5 bytes  (E8 BB F9 FF FF -> 0x1429110C0 EndOfFrame GlobalBlockTrim)
		constexpr std::uintptr_t kRvaQueryGpuMemCtx          = 0x0291D7EE;  // 9 bytes  (mov rcx,[rcx+30h]; call 0x1429D3B40 in GPUBudgetManager::Update)
		constexpr std::uintptr_t kRvaQueryGpuMemCall         = 0x0291D7F2;  // 5 bytes  (E8 49 63 0B 00 -> 0x1429D3B40 QueryGpuMemoryStats)
		constexpr std::uintptr_t kRvaMeshThresholdsStore     = 0x0291E2C0;  // 41 bytes (vmovss [0x145E76548..0x145E76554] M[0..3] store sequence)
		constexpr std::uintptr_t kRvaSmoothedBudgetLoad      = 0x029D3D2E;  // 7 bytes  (mov rcx, [0x1461FAD08] inside 0x1429D3B40)
		constexpr std::uintptr_t kRvaSmoothedBudgetStore     = 0x029D3D7B;  // 7 bytes  (mov [0x1461FAD08], rcx inside 0x1429D3B40)
		constexpr std::uintptr_t kRvaRebuildAnisoSamplers    = 0x029D6C80;  // 24 bytes (RebuildGlobalAnisotropicSamplers(float maxAniso))
		constexpr std::uintptr_t kRvaInvalidateRenderGraphs  = 0x029881C0;  // 16 bytes (InvalidateRenderGraphs — RenderThread)
		constexpr std::uintptr_t kRvaSlDlssFreeCtx           = 0x029884DB;  // 18 bytes (SetDLSSLoaded -> call 0x142A6EE90 at +0x08)
		constexpr std::uintptr_t kRvaSlDlssFreeCall          = 0x029884E3;  // 5 bytes  (E8 A8 69 0E 00 -> 0x142A6EE90)
		constexpr std::uintptr_t kRvaFlushGpuQueues          = 0x02A0C560;  // 16 bytes (CommandQueueManager::FlushQueues(mgr, mask=0x7))
		constexpr std::uintptr_t kRvaDeferredReleaseProcess  = 0x02A15440;  // 21 bytes (DeferredReleaseQueue::Process)
		constexpr std::uintptr_t kRvaSlFgFreeCtx             = 0x02A2EE6B;  // 18 bytes (SetDLSSFrameGenerationLoaded -> call 0x142A6EE90 at +0x08)
		constexpr std::uintptr_t kRvaSlFgFreeCall            = 0x02A2EE73;  // 5 bytes  (E8 18 00 04 00 -> 0x142A6EE90)
		constexpr std::uintptr_t kRvaSlFreeImmCheck          = 0x02A6F280;  // 9 bytes  (cmp byte ptr [rdi+1C4h], 0; jnz +31h inside 0x142A6EE90)
		constexpr std::uintptr_t kRvaCheckBudgetCore         = 0x02A47CDA;  // 7 bytes  (mov rax, [0x1461FAC30] -> RenderCore)
		constexpr std::uintptr_t kRvaCheckBudgetPending      = 0x02A47D15;  // 25 bytes (budgetState==3 pendingEvictionBytes check)
		constexpr std::uintptr_t kRvaCheckBudgetStaleSite    = 0x02A47D25;  // 9 bytes  (cmp rax,rcx; jbe 0x142A47E96 — skips zeroing stale budgets)
		constexpr std::uintptr_t kRvaCheckBudgetOverBody     = 0x02A47D2E;  // 14 bytes (xor r9d,r9d; mov [r8+38C1h],1; sub rax,rcx)
		constexpr std::uintptr_t kRvaCheckBudgetMenu         = 0x02A47EB7;  // 28 bytes (CheckBudget::Tick -> bMenuOpen at LODState+0x38C3)
		constexpr std::uintptr_t kRvaBlockSetResidencyPrio   = 0x02AE2150;  // 16 bytes (BlockAllocator::SetResidencyPriority)
		constexpr std::uintptr_t kRvaBlockReleaseEmptySlabs  = 0x02AE2310;  // 16 bytes (BlockAllocator::ReleaseEmptySlabs)
		constexpr std::uintptr_t kRvaRGPoolPurgeAll          = 0x02B0FBD0;  // 16 bytes (RenderGraphResourcePool::PurgeAll)
		constexpr std::uintptr_t kRvaSortTexDecay       = 0x02A481AD;  // 9-byte patch site (32 bytes verified) in SortLODs texture callback
		constexpr std::uintptr_t kRvaCalc1Clamp         = 0x02A48258;  // 14 bytes (DegradeLevel_Calc1)
		constexpr std::uintptr_t kRvaCalc2ForceJmp      = 0x02A489A0;  // 2 bytes  (EB 5C -> EB 49)
		constexpr std::uintptr_t kRvaCalc2Clamp         = 0x02A489EB;  // 19 bytes (DegradeLevel_Calc2)
		constexpr std::uintptr_t kRvaCalc2EarlyBreak    = 0x02A48AD3;  // 5 bytes  (41 3B CC 7D 3D: cmp ecx, r12d; jge break)
		constexpr std::uintptr_t kRvaCalc3Clamp         = 0x02A48D82;  // 24 bytes (DegradeLevel_Calc3)
		constexpr std::uintptr_t kRvaSwapRebalanceFn    = 0x02A48FE0;  // 24 bytes (Swap-mode close-up texture rebalancer prologue)
		constexpr std::uintptr_t kRvaSwapRebalSelectCtx = 0x02A49162;  // 26 bytes (mov rax,[rbp+60h] + candidate/donor comparison at +0x08)
		constexpr std::uintptr_t kRvaSwapRebalSelect    = 0x02A4916A;  // 18 bytes (Spot 1: cmp r11b,r9b; jz; cmp r11b,sil; jae)
		constexpr std::uintptr_t kRvaSwapRebalTargetCtx = 0x02A4932A;  // 24 bytes (load winner curDeg into cl + xor bl,bl; test cl,cl; jz at +0x0E)
		constexpr std::uintptr_t kRvaSwapRebalTarget    = 0x02A49338;  // 10 bytes (Spot 2: xor bl,bl; test cl,cl; jz 0x142A49571)
		constexpr std::uintptr_t kRvaSwapRebalanceSite  = 0x02A4959F;  // 34 bytes (0x142A49590 SwapMode/decreaseBudget check + call)
		constexpr std::uintptr_t kRvaSwapRebalanceCall  = 0x02A495BC;  // 5 bytes  (E8 1F FA FF FF -> 0x142A48FE0)
		constexpr std::uintptr_t kRvaDegradeMeshesTable = 0x02A4966C;  // 15 bytes (mov rbx, [0x1461FACF0] inside DegradeMeshes)
		constexpr std::uintptr_t kRvaTickThunk          = 0x02A4C250;  // 9 bytes  (add rcx, 10h; jmp 0x142A4BAE0)
		constexpr std::uintptr_t kRvaTickThunkJmp       = 0x02A4C254;  // 5 bytes  (E9 87 F8 FF FF)
		constexpr std::uintptr_t kRvaBA2CommitCall      = 0x024C2318;  // 5 bytes  (E8 43 8C 43 00 -> 0x1428FAF60)
		constexpr std::uintptr_t kRvaBSResIdGen         = 0x027D7580;  // 13 bytes (BSResource::ID::GenerateFromPath prologue)
		constexpr std::uintptr_t kRvaBindTexCall1       = 0x028F9353;  // 5 bytes  (E8 58 F4 10 00 -> 0x142A087B0)
		constexpr std::uintptr_t kRvaBindTexCall2       = 0x028F9608;  // 5 bytes  (E8 A3 F1 10 00 -> 0x142A087B0)
		constexpr std::uintptr_t kRvaMeshThresholds     = 0x05E76548;  // 4 floats M[0..3] read ONLY by UpgradeMeshes & DegradeMeshes
		constexpr std::uintptr_t kRvaPendingEvictBytes  = 0x05FC2D20;  // Global pending GPU texture eviction bytes (checked unsigned in budgetState==3)
		constexpr std::uintptr_t kRvaTexBlockTable      = 0x061FAC28;  // Global BSStreamedTexture block table ptr
		constexpr std::uintptr_t kRvaRenderCore         = 0x061FAC30;  // Global RenderCore ptr (+0xF8 -> VRAM budget struct)
		constexpr std::uintptr_t kRvaMeshSlotTable      = 0x061FACF0;  // Global Mesh SlotTableManager ptr (for live meshDeg telemetry)
		constexpr std::uintptr_t kRvaSmoothedBudget     = 0x061FAD08;  // Global smoothed Local VRAM budget (10 MB/frame slew-limited in 0x1429D3B40)

		constexpr std::uint32_t kMaxTrackedHandles = 131072;  // 128K handles -> 512 KB flat atomic table

		// Packed 32-bit per-handle Smart Cap entry:
		//  bits  0..6 : minDeg512 (smallest chunk with pixels <= 512*512; max 7)
		//  bit   7    : 1st-person weapon hero tier (textures/weapons/...)
		//  bits  8..14: minDeg1K  (smallest chunk with pixels <= 1024*1024; max 7)
		//  bit  15    : 3rd-person character apparel/spacesuit hero tier (active only in 3rd-person)
		//  bits 16..22: minDeg2K  (smallest chunk with pixels <= 2048*2048; max 7)
		//  bit  23    : core hero priority tier (NPC/player faces, eyes, heads, ship cockpits — always active)
		//  bit  24    : valid (1 = populated)
		//  bits 25..26: native resolution bucket (0=<=512px, 1=1K, 2=2K, 3=4K+)
		//  bit  27    : source (1=exact BA2 header, 0=gpuResource/DDS fallback)
		//  bit  28    : protected signage/kiosk/billboard/poster/screen/decal (promoted to 1K on Very Low)
		//  bits 29..31: live currentDegrade (0..7) captured whenever BindTexDesc binds a new mip
		//  bit   6    : PBR auxiliary lighting/mask map (_rough/_metal/_ao/_gloss/_spec -> +1 mip cap)
		constexpr std::uint32_t kEntryPbrAuxBit          = 1u << 6;
		constexpr std::uint32_t kEntryWeaponHeroBit      = 1u << 7;
		constexpr std::uint32_t kEntryThirdPersonHeroBit = 1u << 15;
		constexpr std::uint32_t kEntryHeroBit            = 1u << 23;
		constexpr std::uint32_t kEntryValidBit           = 1u << 24;
		constexpr std::uint32_t kEntrySourceBA2          = 1u << 27;
		constexpr std::uint32_t kEntryProtectedBit       = 1u << 28;
		constexpr std::uint32_t kEntryCurDegMask         = 7u << 29;
		constexpr std::uint32_t kEntryAllProtectedBits =
			kEntryProtectedBit | kEntryHeroBit | kEntryWeaponHeroBit | kEntryThirdPersonHeroBit | kEntryPbrAuxBit;

		constexpr std::uint8_t kProtFlagSignage = 1u << 0;
		constexpr std::uint8_t kProtFlagHero    = 1u << 1;
		constexpr std::uint8_t kProtFlagWeapon  = 1u << 2;
		constexpr std::uint8_t kProtFlagApparel = 1u << 3;
		constexpr std::uint8_t kProtFlagPbrAux  = 1u << 4;

		[[nodiscard]] constexpr std::uint32_t PackCapEntry(
			std::uint8_t a_min512,
			std::uint8_t a_min1K,
			std::uint8_t a_min2K,
			std::uint8_t a_bucket,
			bool         a_fromBA2,
			bool         a_protected,
			std::uint8_t a_curDeg = 7,
			bool         a_hero = false) noexcept
		{
			return static_cast<std::uint32_t>(a_min512 & 0x0Fu) |
			       (static_cast<std::uint32_t>(a_min1K & 0x0Fu) << 8) |
			       (static_cast<std::uint32_t>(a_min2K & 0x0Fu) << 16) |
			       (a_hero ? kEntryHeroBit : 0u) |
			       kEntryValidBit |
			       ((static_cast<std::uint32_t>(a_bucket) & 3u) << 25) |
			       (a_fromBA2 ? kEntrySourceBA2 : 0u) |
			       (a_protected ? kEntryProtectedBit : 0u) |
			       ((static_cast<std::uint32_t>(a_curDeg) & 7u) << 29);
		}

		[[nodiscard]] constexpr std::uint8_t ClassifyPixelBucket(std::uint64_t a_width, std::uint64_t a_height) noexcept
		{
			// Use the native long edge, not the current resident mip or a pixel
			// count: a 4096x1024 map qualifies, a 3072x3072 map does not.
			if (std::max(a_width, a_height) >= 4096) {
				return 3;
			}
			const auto a_pixels = a_width * a_height;
			if (a_pixels > 1024ULL * 1024ULL) {
				return 2;  // above 1K, below the 4K threshold
			}
			if (a_pixels > 512ULL * 512ULL) {
				return 1;  // 1K (> 256K .. 1M px)
			}
			return 0;      // <= 512px
		}

		struct TexIdKey
		{
			std::uint32_t a;
			std::uint32_t b;
			std::uint32_t c;

			bool operator==(const TexIdKey&) const noexcept = default;
		};

		struct TexIdHash
		{
			std::size_t operator()(const TexIdKey& k) const noexcept
			{
				std::uint64_t h = (static_cast<std::uint64_t>(k.a) << 32) | k.b;
				h ^= static_cast<std::uint64_t>(k.c) * 0x9E3779B97F4A7C15ULL;
				h ^= h >> 33;
				h *= 0xFF51AFD7ED558CCDULL;
				h ^= h >> 33;
				return static_cast<std::size_t>(h);
			}
		};

		// Flat lock-free O(1) handle table read by DegradeLevel_Calc1/2/3 on worker thread
		alignas(64) std::atomic<std::uint32_t> g_texCapTable[kMaxTrackedHandles];
		alignas(64) std::atomic<std::uint32_t> g_texSmoothStamp[kMaxTrackedHandles];
		std::atomic<std::uint32_t>             g_maxSeenHandle{ 0 };
		std::atomic<std::uint32_t>             g_smoothTickMs{ 0 };
		std::atomic<bool>                      g_smoothTransitionsEnabled{ true };
		std::atomic<std::uint64_t>             g_smoothHysteresisHits{ 0 };

		// Map from 12-byte texture ID -> packed BA2 cap entry (bridging BA2Commit -> BindTexDesc)
		std::shared_mutex                                      g_ba2MapMutex;
		std::unordered_map<TexIdKey, std::uint32_t, TexIdHash> g_ba2MetaByTexId;

		// Map of protected texture TexIdKeys -> flags (kProtFlagSignage | kProtFlagHero)
		// Populated by BA2 archive scan, loose DDS scan, and live BSResIdGen hook.
		std::shared_mutex                                     g_protectedIdMutex;
		std::unordered_map<TexIdKey, std::uint8_t, TexIdHash> g_protectedTexIds;
		// Temporary ID snapshot for bindings that precede the loose-file index.
		// Protected by g_protectedIdMutex; never read game-owned memory from the scanner.
		std::unique_ptr<TexIdKey[]>                 g_earlyBindings;
		std::atomic<bool>                           g_trackingEarlyBindings{ false };
		// Owned until the game's quit event. Never join workers from DLL_PROCESS_DETACH.
		std::mutex g_workerMutex;
		std::atomic<bool> g_stopping{ false };
		PTP_WORK g_signageWork = nullptr;
		PTP_WORK g_samplerWork = nullptr;
		std::atomic<bool>                           g_bsResIdHookInstalled{ false };
		std::atomic<std::uint32_t>                  g_scanProtectedIndexed{ 0 };
		std::atomic<std::uint32_t>                  g_runtimeProtectedIndexed{ 0 };
		std::atomic<std::uint64_t>                  g_signagePromotedHits{ 0 };
		std::atomic<std::uint32_t>                  g_scanHeroIndexed{ 0 };
		std::atomic<std::uint32_t>                  g_runtimeHeroIndexed{ 0 };
		std::atomic<std::uint32_t>                  g_scanApparelIndexed{ 0 };
		std::atomic<std::uint32_t>                  g_runtimeApparelIndexed{ 0 };
		std::atomic<std::uint32_t>                  g_scanPbrAuxIndexed{ 0 };
		std::atomic<std::uint32_t>                  g_runtimePbrAuxIndexed{ 0 };
		std::atomic<std::uint64_t>                  g_heroPromotedHits{ 0 };
		std::atomic<std::uint64_t>                  g_pbrAuxCappedHits{ 0 };

		std::uintptr_t g_exeBase = 0;

		// Live degrade controls read directly by ComputeSmartDegrade
		constexpr std::int32_t     kOffscreenWarmOff = 0xFF;
		std::atomic<std::int32_t>  g_capTier{ -1 };          // -1=offset mode, 0=512px, 1=1K, 2=2K
		std::atomic<bool>          g_smartCapEnabled{ true };
		std::atomic<bool>          g_smartCapPbrAux{ true };
		std::atomic<std::int32_t>  g_largeTextureMode{ 0 };
		std::atomic<bool>          g_inSpace{ false };
		std::atomic<bool>          g_protectSignageOnVeryLow{ true };
		std::atomic<bool>          g_protectHeroTextures{ true };
		std::atomic<std::uint64_t> g_dedicatedVramMB{ 0 };
		// v3.3 Camera-Aware 1st-Person vs 3rd-Person state (lock-free read by ComputeSmartDegrade)
		std::atomic<bool>          g_cameraAwareEnabled{ true };
		std::atomic<bool>          g_cameraInThirdPerson{ false };
		std::atomic<bool>          g_cameraProbeDisabled{ false };
		std::atomic<bool>          g_cameraDebugLog{ false };
		std::mutex                 g_cameraReachMutex;
		float                      g_firstPersonReachScale{ 1.00f };
		float                      g_thirdPersonReachScale{ 1.25f };
		float                      g_cameraBaseReachScale{ 1.00f };
		float                      g_appliedCameraReachScale{ 1.00f };
		bool                       g_cameraBaseCurvesValid{ false };
		bool                       g_cameraVramClamped{ false };
		std::uint32_t              g_cameraUnknownPolls{ 0 };
		std::array<float, 4>       g_cameraBaseScreenSize{ 0.10f, 0.05f, 0.025f, 0.0125f };
		std::array<float, 4>       g_cameraBaseLodDist{ 12.5f, 25.0f, 50.0f, 100.0f };
		std::atomic<bool>          g_warmOffscreenRequested{ false };
		std::atomic<std::int32_t>  g_offscreenMaxDeg{ kOffscreenWarmOff };  // 1=FullWarm, 2=MedWarm, 0xFF=Off
		std::atomic<std::int32_t>  g_userDegradeOffset{ 0 };
		std::atomic<std::int32_t>  g_panicBoost{ 0 };
		std::atomic<std::int32_t>  g_purgeBoost{ 0 };
		std::atomic<bool>          g_purgeActive{ false };
		std::atomic<bool>          g_watchdogSuspendedIgnoreBudget{ false };
		bool                       g_restoreMemoryPosturing{ false };  // g_purgeMutex; restore only if STQC disabled it

		// Swap-Mode Rebalancer SmartCap integration + Panic/Purge guard (0x142A495BC -> 0x142A48FE0)
		using SwapModeRebalanceFn = void(__fastcall*)(void* a_self, void* a_lodState);
		SwapModeRebalanceFn        g_origSwapModeRebalance = nullptr;
		std::atomic<bool>          g_swapRebalanceHookInstalled{ false };
		std::atomic<std::uint64_t> g_swapRebalanceBlocked{ 0 };
		std::atomic<std::uint64_t> g_swapRebalanceClamped{ 0 };

		// v3.0.1NV Emergency GPU/VRAM/RenderGraph/Upscaler Purge state machine (hotkey + auto-lockup)
		enum class PurgeStage : std::uint8_t
		{
			Idle = 0,
			FlushingTextures,    // Stage 1: Flush textures (+6 mip) + disable FG first (if active) + RenderGraph recompile
			ResettingUpscaler,   // Stage 2: Toggle DLSS/FSR/XeSS -> CAS (2) (or Safe Nudge if strategy=2) + extended drain
			RestoringPipeline,   // Stage 3: Restore DLSS/Upscaler + RenderGraph while textures stay flushed
			RestoringFrameGen,   // Stage 4 (FG only): Restore DLSS-G while textures stay flushed so FG settles before re-streaming
			RepulsingFrameGen    // Stage 4b (auto-recovery): If a >=400 ms hitch occurred during Stage 3/4, cycle FG 1->0->1 in clean VRAM
		};
		std::atomic<std::int32_t> g_purgeHotkeyVK{ 121 };  // Default VK_F10 (0x79); 0 = disabled
		std::atomic<bool>         g_autoPurgeOnLockup{ true };
		std::atomic<std::int32_t> g_purgeDlssStrategy{ 1 };  // 0=Legacy, 1=Ordered 4-Stage Reset [Default], 2=Safe Nudge
		std::atomic<std::uint32_t> g_consecutiveSlowTicks{ 0 };
		std::mutex                g_purgeMutex;
		PurgeStage                g_purgeStage{ PurgeStage::Idle };
		std::uint64_t             g_purgeStageStartMs{ 0 };
		std::uint32_t             g_purgeStageTicks{ 0 };
		std::uint64_t             g_lastPurgeFinishMs{ 0 };
		bool                      g_purgeKeyWasDown{ false };
		bool                      g_purgeWasAutoTrigger{ false };
		bool                      g_purgeUseSafeNudge{ false };
		std::uint32_t             g_purgeOrigMinDecrease{ 512 };
		std::uint32_t             g_purgeOrigMinFreeBudget{ 768 };
		bool                      g_purgeModifiedMinFree{ false };
		bool                      g_purgeOrigIgnoreBudget{ false };
		bool                      g_purgeModifiedIgnoreBudget{ false };
		std::uint32_t             g_purgeOrigUpscaler{ 0 };
		std::uint32_t             g_purgeOrigFrameGen{ 0 };
		float                     g_purgeOrigResScale{ 1.0f };
		bool                      g_purgeOrigRecompile{ false };
		bool                      g_purgeModifiedUpscaler{ false };
		bool                      g_purgeModifiedFrameGen{ false };
		bool                      g_purgeHadFrameGen{ false };
		bool                      g_purgeFgHitchSeen{ false };
		std::uint32_t             g_purgeFgRepulseCount{ 0 };
		bool                      g_purgeModifiedResScale{ false };
		std::uint32_t             g_purgeTotalStages{ 3 };
		DlssRuntimeInfo           g_purgeDlssInfo{};
		std::uint64_t             g_purgeStartLocalMB{ 0 };
		std::uint64_t             g_purgeStartBudgetMB{ 0 };
		std::uint64_t             g_purgeStartSharedMB{ 0 };
		std::uint64_t             g_purgeStartRamWsMB{ 0 };
		std::uint64_t             g_purgeStartRamPrivMB{ 0 };
		bool                      g_purgeFlushedTextures{ false };
		bool                      g_purgeStageRtDone{ false };
		std::uint64_t             g_purgeRtWaitStartMs{ 0 };
		std::atomic<const char*>  g_rtPurgeLabel{ "Purge" };

		// v3.1.2 Render-Thread End-of-Frame Deep VRAM Purge & WDDM Residency Recovery
		// Verified against Starfield.exe v1.16.244 signatures before binding/hooking.
		using EndOfFrameTrimFn        = void(__fastcall*)(void* a_ctx);
		using InvalidateRenderGraphFn = void(__fastcall*)();
		using RGPoolPurgeAllFn        = void(__fastcall*)(void* a_rgPool);
		using FlushGpuQueuesFn        = void(__fastcall*)(void* a_cmdQueueMgr, std::uint8_t a_mask);
		using DeferredReleaseProcFn   = void(__fastcall*)(void* a_deferredQueue);
		using BlockSetResPrioFn       = void(__fastcall*)(void* a_blockAlloc, void* a_devWrap, std::uint32_t a_prio);
		using BlockReleaseEmptyFn     = void(__fastcall*)(void* a_blockAlloc, void* a_devWrap);
		using SpinlockAcquireFn       = void(__fastcall*)(void* a_lock);
		using WakeByAddressSingleFn   = void(WINAPI*)(PVOID a_addr);
		using ReleaseSlViewportFn     = void(__fastcall*)(void* a_viewportData);

		EndOfFrameTrimFn           g_origEndOfFrameTrim     = nullptr;
		InvalidateRenderGraphFn    g_invalidateRenderGraphs = nullptr;
		RGPoolPurgeAllFn           g_rgPoolPurgeAll         = nullptr;
		FlushGpuQueuesFn           g_flushGpuQueues         = nullptr;
		DeferredReleaseProcFn      g_deferredReleaseProcess = nullptr;
		BlockSetResPrioFn          g_blockSetResPrio        = nullptr;
		BlockReleaseEmptyFn        g_blockReleaseEmpty      = nullptr;
		SpinlockAcquireFn          g_spinlockAcquire        = nullptr;
		WakeByAddressSingleFn      g_wakeByAddressSingle    = nullptr;
		ReleaseSlViewportFn        g_origReleaseSlViewport  = nullptr;
		std::atomic<std::uint64_t> g_slSyncFreeCount{ 0 };
		std::atomic<bool>          g_rtPurgeHookInstalled{ false };
		std::atomic<std::uint32_t> g_rtPurgeReqSeq{ 0 };
		std::atomic<std::uint32_t> g_rtPurgeDoneSeq{ 0 };
		std::shared_mutex          g_streamerGate;
		std::atomic<std::uint64_t> g_lastProactivePrioBoostMs{ 0 };
		std::atomic<std::uint64_t> g_lastReservedLocalBytes{ 0 };

		// v3.2 P1: Instant DXGI Budget Sync (0x14291D7F2 -> 0x1429D3B40), CheckBudget::Tick stale
		// OverBudget fix (0x142A47D25), and Asymmetric WDDM Residency Priority (gm LOW under >=85% VRAM).
		using QueryGpuMemStatsFn = void(__fastcall*)(void* a_devWrap, std::uint64_t* a_outStats);
		QueryGpuMemStatsFn         g_origQueryGpuMemStats = nullptr;
		std::uint64_t*             g_smoothedBudgetPtr    = nullptr;
		std::atomic<std::uint64_t> g_dxgiSyncLocalUsageBytes{ 0 };
		std::atomic<std::uint64_t> g_dxgiSyncLocalBudgetBytes{ 0 };
		std::atomic<std::uint64_t> g_dxgiSyncSampleMs{ 0 };
		std::atomic<std::uint64_t> g_dxgiBudgetSyncDrops{ 0 };
		std::atomic<std::uint64_t> g_dxgiUsageSyncSpikes{ 0 };
		alignas(8) std::uint64_t   g_checkBudgetStaleFixes{ 0 };
		std::atomic<bool>          g_demoteColdTexturesToLow{ false };
		std::atomic<bool>          g_lastAppliedGmDemote{ false };
		std::atomic<std::uint64_t> g_gmResidencyChanges{ 0 };

		// v3.0.3NV / v3.3.7 Post-Menu & Post-Purge Frame Generation Upload Damper:
		// Temporarily softens texture *uploads* (+34 MB/iter) while standalone FG re-initializes
		// after closing menus (1.2s) or finishing a 4-stage Purge (2.0s).
		// v3.3.7: NEVER throttles texture eviction (uiMinimumDecreasePerIterationScreenSize),
		// bypassed immediately under high VRAM / OverBudget / Watchdog panic, and disabled for
		// DLSS-G when nvSTFix is active (nvSTFix retains DLSS-G resources cleanly across menus).
		std::atomic<std::uint64_t> g_fgDamperUntilMs{ 0 };
		bool                       g_fgDamperActive{ false };
		std::uint32_t              g_fgDamperOrigMaxInc{ 64 };
		std::atomic<std::uint8_t>  g_lastEngBudgetState{ 1 };

		// v3.0.1NV Passive NVIDIA DLSS / Override runtime detector & Auto KeepUpscalerInMenus state
		std::mutex                 g_dlssInfoMutex;
		DlssRuntimeInfo            g_cachedDlssInfo{};
		std::atomic<bool>          g_dlssFgActiveCached{ false };
		std::atomic<bool>          g_fsr3FgActiveCached{ false };
		std::atomic<bool>          g_streamlineModernDetected{ false };
		std::atomic<bool>          g_autoPurgeSuppressLogged{ false };
		std::atomic<bool>          g_dlssInitialLogEmitted{ false };
		std::atomic<std::uint64_t> g_lastDlssRefreshMs{ 0 };
		std::atomic<std::int32_t>  g_keepUpscalerMode{ 2 };       // 0=Off, 1=AlwaysOn, 2=Auto
		bool g_restoreMenuUpscaler{ false };  // g_vramMutex; only restore a setting we changed

		// v3.3.1 / v3.3.7: Native C-ABI interop with nvSTFix.dll (v0.4.6+ API v1, v0.5.4+ API v2)
		struct NvSTFixInteropAbiV2
		{
			// API v1 prefix (bytes 0..15)
			std::uint32_t structSize;
			std::uint32_t apiVersion;
			std::uint8_t  physicalClampActive;
			std::uint8_t  residencyPrioActive;
			std::uint8_t  demoteTexturesActive;
			std::uint8_t  reserved0;
			std::uint32_t physicalReserveMiB;

			// API v2 extension (bytes 16..47, populated when nvSTFix returns apiVersion >= 2)
			std::uint8_t  shimActive;
			std::uint8_t  dlssgActive;
			std::uint8_t  dlssgRetainActive;
			std::uint8_t  uiRecompositionActive;
			std::uint8_t  nvmlTelemetryValid;
			std::uint8_t  streamline214Active;
			std::uint8_t  reserved1;
			std::uint8_t  reserved2;
			std::uint32_t physUsedMiB;
			std::uint32_t physTotalMiB;
			std::uint32_t physFreeMiB;
			std::uint32_t demotedMiB;
			std::uint32_t effectiveBudgetMiB;
			std::uint32_t effectiveOtherMiB;
		};
		static_assert(sizeof(NvSTFixInteropAbiV2) == 48u, "NvSTFixInteropAbiV2 size mismatch");
		using PFN_nvSTFix_GetInteropInfo = bool(__cdecl*)(NvSTFixInteropAbiV2*) noexcept;

		std::mutex                              g_nvstfixInfoMutex;
		NvSTFixRuntimeInfo                      g_cachedNvSTFixInfo{};
		std::atomic<PFN_nvSTFix_GetInteropInfo> g_nvstfixGetInteropFn{ nullptr };
		std::atomic<bool>                       g_nvstfixModuleProbed{ false };
		std::atomic<bool>                       g_nvstfixModuleFound{ false };
		std::atomic<bool>                       g_nvstfixPhysicalClampActive{ false };
		std::atomic<bool>                       g_nvstfixResPrioActive{ false };
		std::atomic<bool>                       g_nvstfixDemoteTexActive{ false };
		std::atomic<bool>                       g_nvstfixShimActive{ false };
		std::atomic<bool>                       g_nvstfixStreamline214Active{ false };
		std::atomic<bool>                       g_nvstfixDlssgRetainActive{ false };
		std::atomic<bool>                       g_nvstfixUiRecompActive{ false };
		std::atomic<bool>                       g_nvstfixInitialLogEmitted{ false };

		// v3.1.1 Native DisplaySettingSync callback (0x14083CF60) for real live FG/Upscaler teardown
		// Invoked on Starfield's Main Thread via SFSE::GetTaskInterface()->AddTask() so uiFrameGenerationTech
		// and uiUpscalingTechnique changes genuinely execute Starfield's view update + DLSS-G/FSR3-FG swapchain
		// rebuild + RenderGraph invalidation (verified by 24-byte prologue signature before binding).
		using OnDisplaySettingChangedFn = void(__fastcall*)(RE::Setting*);
		using RebuildAnisoSamplersFn    = void(__fastcall*)(float a_maxAniso);
		OnDisplaySettingChangedFn  g_onDisplaySettingChanged = nullptr;
		RebuildAnisoSamplersFn     g_rebuildAnisoSamplers    = nullptr;
		std::atomic<std::uint32_t> g_purgePendingMainTasks{ 0 };

		// v2.1.2 Engine pendingEvictionBytes (0x145FC2D20) self-heal & budgetState telemetry
		// Verified against Starfield.exe machine code before binding; nullptr on mismatched exe versions.
		volatile long long*                 g_pendingEvictPtr = nullptr;
		const std::uint8_t* const*          g_renderCorePtr   = nullptr;
		std::atomic<std::uint64_t>          g_lastPendingHealLogMs{ 0 };
		std::atomic<std::uint64_t>          g_pendingEvictHeals{ 0 };
		std::int64_t                        g_lastPendingEvictObserved{ 0 };
		std::uint64_t                       g_pendingEvictStuckSinceMs{ 0 };

		// v3.3.5 Safe Close-Up-Protected Mesh VRAM Guard (0x145E76548 M[0..3] + fMeshLODScreenSize0..3:LOD + 0x1461FACF0)
		// Keeps M[k] == scale * R[k] (vanilla ~0.75x) so every mesh LOD pre-streams BEFORE the GPU
		// GeometryLODSelection cross-fade ring begins (eliminates tree/foliage hard-snapping),
		// while keeping close-up M[0]/R[0] strictly vanilla at T1/T2.
		volatile float*                     g_meshLodThresholdsPtr = nullptr;
		const std::uint8_t* const*          g_meshSlotTablePtr     = nullptr;
		std::array<RE::Setting*, 4>         g_meshRenderSettings{ nullptr, nullptr, nullptr, nullptr };
		std::mutex                          g_meshGuardMutex;
		std::atomic<bool>                   g_meshGuardRequested{ false };
		std::atomic<bool>                   g_meshGuardDebugLog{ true };
		std::atomic<std::int32_t>           g_meshGuardAppliedTier{ 0 };
		bool                                g_meshBaseCaptured{ false };
		std::array<float, 4>                g_meshBaseThresholds{ 0.0f, 0.0f, 0.0f, 0.0f };
		std::array<float, 4>                g_meshBaseRenderSize{ 0.0f, 0.0f, 0.0f, 0.0f };
		float                               g_meshPreStreamScale{ 0.75f };
		std::uint64_t                       g_meshGuardLastStepMs{ 0 };
		std::uint32_t                       g_meshGuardT3Polls{ 0 };

		std::atomic<bool>          g_hooksAttempted{ false };
		std::atomic<bool>          g_degradeHooksInstalled{ false };
		std::atomic<bool>          g_smartCapHooksInstalled{ false };
		std::atomic<bool>          g_menuDecayHookInstalled{ false };
		std::atomic<bool>          g_menuLagHookInstalled{ false };
		std::atomic<bool>          g_menuSinkRegistered{ false };
		std::atomic<bool>          g_menuLagFixEnabled{ true };
		std::atomic<bool>          g_menuLagDebugLog{ true };
		std::atomic<std::uint32_t> g_menuCooldownMs{ 300 };

		// Surgical SortLODs texture-decay guard shared state (read lock-free by x86-64 trampoline stub)
		alignas(64) volatile std::uint8_t g_surgicalDecayEnabled{ 1 };
		alignas(64) volatile std::uint8_t g_menuDecayCooldownFlag{ 0 };
		alignas(64) volatile long long    g_menuDecayPreservedCount{ 0 };

		// DXGI VRAM Watchdog state (polls IDXGIAdapter3::QueryVideoMemoryInfo every 250 ms)
		constexpr std::uint64_t               kVramPollIntervalMs = 250;
		std::once_flag                        g_dxgiInitOnce;
		// Process lifetime, published once via g_dxgiReady. Hooks can still read this
		// after the UI quit event; never call DXGI Release under the DLL loader lock.
		IDXGIAdapter3* g_dxgiAdapter3 = nullptr;
		std::atomic<bool>                     g_dxgiReady{ false };
		std::atomic<bool>                     g_vramWatchdogEnabled{ true };
		std::atomic<bool>                     g_vramWatchdogDebugLog{ true };
		std::atomic<std::uint32_t>            g_vramWatchdogHoldMs{ 3000 };
		std::atomic<bool>                     g_vramHighPressure{ false };
		std::atomic<bool>                     g_menuDecayYielding{ false };
		std::atomic<std::uint64_t>            g_lastVramPollMs{ 0 };
		std::atomic<std::uint64_t>            g_lastStatsLogMs{ 0 };
		std::mutex                            g_vramMutex;
		std::uint32_t                         g_overCliffPolls{ 0 };
		std::uint32_t                         g_underRecoveryPolls{ 0 };
		std::uint32_t                         g_menuDecayResumePolls{ 0 };
		std::uint64_t                         g_lastStepMs{ 0 };
		std::uint64_t                         g_warmCacheLastStepMs{ 0 };

		// Menu-pause / menu-decay tracking state (updated on UI thread, read lock-free on streamer worker thread)
		std::mutex                      g_menuMutex;
		std::unordered_set<std::string> g_openPauseMenus;
		std::atomic<bool>               g_isMenuPaused{ false };
		std::atomic<bool>               g_isPauseOnlyMenuOpen{ false };
		std::atomic<bool>               g_is3DPreviewMenuOpen{ false };
		std::atomic<bool>               g_isPhotoModeOpen{ false };
		std::atomic<bool>               g_isLoadingMenuOpen{ false };
		std::atomic<bool>               g_isMainMenuOpen{ false };
		std::atomic<std::uint64_t>      g_resumeAtTickMs{ 0 };
		std::atomic<std::uint64_t>      g_pauseOnlyCooldownUntilMs{ 0 };
		std::atomic<std::uint64_t>      g_skippedTicks{ 0 };
		std::uint64_t                   g_menuDecaySessionStart{ 0 };
		std::atomic<std::uint64_t>      g_lastTickMs{ 0 };
		std::atomic<std::uint64_t>      g_lastHitchLogMs{ 0 };
		std::string                     g_lastOpenedMenuName;

		// Diagnostic Freeze Stack-Sampler state (off by default unless bFreezeStackSampler=1)
		std::atomic<bool>               g_freezeSamplerEnabled{ false };
		std::atomic<DWORD>              g_mainThreadId{ 0 };
		std::atomic<DWORD>              g_lastTickThreadId{ 0 };

		using BSResIdGenFn = void (*)(TexIdKey* a_outId, const char* a_path);
		BSResIdGenFn g_origBSResIdGen = nullptr;

		[[nodiscard]] std::uint64_t ReadMenuDecayPreservedCount() noexcept
		{
			return static_cast<std::uint64_t>(_InterlockedCompareExchange64(&g_menuDecayPreservedCount, 0, 0));
		}

		struct StreamerTickPayload
		{
			volatile long* activeTaskCount;  // [rcx + 0x00] -> lock dec'd at end of ScreenSizeBasedLOD::Tick
			void*          streamer;         // [rcx + 0x08]
		};

		using ScreenSizeTickFn = void (*)(StreamerTickPayload*);
		ScreenSizeTickFn g_origScreenSizeTick = nullptr;

		using BA2CommitFn = void (*)(
			void*               a_texObjPtr,
			void*               a_buf,
			const std::uint8_t* a_ba2Header,
			const std::uint8_t* a_chunkInfo,
			std::uintptr_t      a_arg5,
			std::uintptr_t      a_arg6,
			std::uintptr_t      a_arg7,
			std::uintptr_t      a_arg8,
			std::uintptr_t      a_arg9,
			std::uintptr_t      a_arg10);
		BA2CommitFn g_origBA2Commit = nullptr;

		using BindTexDescFn = void (*)(void* a_mgr, std::uint32_t a_handle, const std::uint8_t* a_gpuRes);
		BindTexDescFn g_origBindTexDesc1 = nullptr;
		BindTexDescFn g_origBindTexDesc2 = nullptr;

		// Fallback legacy full-pause filter (used ONLY if the surgical SortLODs hook fails to match).
		[[nodiscard]] bool IsPauseOnlyMenu(std::string_view a_name) noexcept
		{
			return a_name == "PauseMenu"sv;
		}

		// Surgical MenuDecayFix tracked menus: mirrors Bethesda's 8 bMenuOpen menus in 0x141A5A060
		// plus BarterMenu and SpaceshipEditorMenu so post-close GPU readback cooldown (300 ms)
		// protects world textures until the first 3D-world readback frames return.
		// NOTE: LoadingMenu is intentionally EXCLUDED so old-cell textures decay & free VRAM on travel.
		[[nodiscard]] bool IsDecayGuardedMenu(std::string_view a_name) noexcept
		{
			return a_name == "PauseMenu"sv ||
			       a_name == "DataMenu"sv ||
			       a_name == "InventoryMenu"sv ||
			       a_name == "MapMenu"sv ||
			       a_name == "GalaxyStarMapMenu"sv ||
			       a_name == "ContainerMenu"sv ||
			       a_name == "ChargenMenu"sv ||
			       a_name == "DataSlateMenu"sv ||
			       a_name == "BarterMenu"sv ||
			       a_name == "SpaceshipEditorMenu"sv;
		}

		[[nodiscard]] bool IsHeavy3DPreviewMenu(std::string_view a_name) noexcept
		{
			return a_name == "InventoryMenu"sv ||
			       a_name == "DataMenu"sv ||
			       a_name == "ContainerMenu"sv ||
			       a_name == "BarterMenu"sv ||
			       a_name == "SpaceshipEditorMenu"sv ||
			       a_name == "ChargenMenu"sv;
		}

		[[nodiscard]] std::uint64_t NowMs() noexcept
		{
			const auto now = std::chrono::steady_clock::now().time_since_epoch();
			return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
		}

		void UpdateMaxSeenHandle(std::uint32_t a_handle) noexcept
		{
			auto cur = g_maxSeenHandle.load(std::memory_order_relaxed);
			while (a_handle > cur && !g_maxSeenHandle.compare_exchange_weak(cur, a_handle, std::memory_order_relaxed)) {
			}
		}

		// -------------------------------------------------------------------------
		// Signage / Kiosk / Billboard / Poster / Screen / Decal Path Classifier
		// Protects readable/detailed small props at 1K quality on Very Low (512px).
		// Shared by the BA2 scan, loose DDS scan and live BSResIdGen.
		// -------------------------------------------------------------------------
		[[nodiscard]] bool HasSignToken(std::string_view a_sv) noexcept
		{
			std::size_t pos = 0;
			while ((pos = a_sv.find("sign"sv, pos)) != std::string_view::npos) {
				bool excluded = false;
				if (pos >= 2) {
					const auto prev2 = a_sv.substr(pos - 2, 2);
					if (prev2 == "de"sv || prev2 == "re"sv || prev2 == "as"sv || prev2 == "en"sv) {
						excluded = true;
					}
				}
				if (!excluded && pos + 6 <= a_sv.size()) {
					const auto next2 = a_sv.substr(pos + 4, 2);
					if (next2 == "al"sv || next2 == "at"sv) {
						excluded = true;
					}
				}
				if (!excluded) {
					return true;
				}
				pos += 4;
			}
			return false;
		}

		[[nodiscard]] bool IsPbrAuxSuffix(std::string_view a_lowerPath) noexcept
		{
			if (a_lowerPath.ends_with(".dds"sv)) {
				a_lowerPath.remove_suffix(4);
			}
			static constexpr std::string_view kAuxSuffixes[] = {
				"_rough"sv, "_roughness"sv,
				"_metal"sv, "_metalness"sv, "_metallic"sv,
				"_ao"sv, "_ambientocclusion"sv,
				"_gloss"sv, "_glossiness"sv,
				"_spec"sv, "_specular"sv,
				"_cavity"sv, "_translucency"sv,
				"_subsurface"sv, "_sss"sv,
				"_coat"sv, "_clearcoat"sv
			};
			for (const auto suf : kAuxSuffixes) {
				if (a_lowerPath.ends_with(suf)) {
					return true;
				}
			}
			return false;
		}

		[[nodiscard]] std::uint8_t ClassifyProtectedPath(std::string_view a_rawPath) noexcept
		{
			if (a_rawPath.empty()) {
				return 0u;
			}

			char        buf[512];
			std::size_t len = 0;
			for (char ch : a_rawPath) {
				if (len >= sizeof(buf)) {
					break;
				}
				if (ch == '\\') {
					ch = '/';
				} else if (ch >= 'A' && ch <= 'Z') {
					ch = static_cast<char>(ch + ('a' - 'A'));
				}
				if (len == 0 && ch == '/') {
					continue;
				}
				buf[len++] = ch;
			}

			const std::string_view p{ buf, len };

			// Fast reject for distant LOD/space planet/sky/water textures
			if (p.find("textures/lod/"sv) != std::string_view::npos ||
			    p.find("/lod/"sv) != std::string_view::npos ||
			    p.find("planets/"sv) != std::string_view::npos ||
			    p.find("sky/"sv) != std::string_view::npos ||
			    p.find("water/"sv) != std::string_view::npos) {
				return 0u;
			}

			// Terrain/landscape never qualify as Signage/Hero, but their low-frequency PBR aux maps
			// (_rough/_metal/_ao) are prime candidates for +1 mip VRAM savings.
			if (p.find("landscape/"sv) != std::string_view::npos ||
			    p.find("terrain/"sv) != std::string_view::npos) {
				return IsPbrAuxSuffix(p) ? kProtFlagPbrAux : 0u;
			}

			std::uint8_t flags = 0u;

			// 1. Hero Priority Protection (v3.2 P2 + v3.3 Camera-Aware split):
			//     - Core Hero (both 1P & 3P): NPC/player faces, heads, eyes, facegen, ship cockpits
			//     - Weapon Hero (1P, or always if camera-aware is off): textures/weapons/...
			//     - Apparel Hero (3P only when camera-aware is on): spacesuits, helmets, packs, clothes
			const bool isWeapon =
				p.find("textures/weapons/"sv) != std::string_view::npos ||
				p.starts_with("weapons/"sv);
			const bool isFaceGen =
				p.find("facecustomization"sv) != std::string_view::npos ||
				p.find("/facegen/"sv) != std::string_view::npos ||
				(p.find("actors/"sv) != std::string_view::npos &&
				 (p.find("/faces/"sv) != std::string_view::npos ||
				  p.find("/face/"sv) != std::string_view::npos ||
				  p.find("/eyes/"sv) != std::string_view::npos ||
				  p.find("/eye/"sv) != std::string_view::npos ||
				  p.find("/head/"sv) != std::string_view::npos ||
				  p.find("/heads/"sv) != std::string_view::npos ||
				  p.find("/mouth/"sv) != std::string_view::npos ||
				  p.find("/teeth/"sv) != std::string_view::npos ||
				  p.find("eyelash"sv) != std::string_view::npos ||
				  p.find("eyebrow"sv) != std::string_view::npos ||
				  p.find("cornea"sv) != std::string_view::npos ||
				  p.find("iris"sv) != std::string_view::npos));
			const bool isCockpit = p.find("cockpit"sv) != std::string_view::npos;
			const bool isApparel =
				p.find("textures/clothes/"sv) != std::string_view::npos ||
				p.starts_with("clothes/"sv) ||
				p.find("textures/armor/"sv) != std::string_view::npos ||
				p.find("spacesuit"sv) != std::string_view::npos ||
				p.find("boostpack"sv) != std::string_view::npos ||
				p.find("backpack"sv) != std::string_view::npos ||
				p.find("/helmet"sv) != std::string_view::npos ||
				p.find("helmet_"sv) != std::string_view::npos ||
				p.find("_helmet"sv) != std::string_view::npos;
			if (isFaceGen || isCockpit) {
				flags |= kProtFlagHero;
			}
			if (isWeapon) {
				flags |= kProtFlagWeapon;
			}
			if (isApparel) {
				flags |= kProtFlagApparel;
			}

			// 2. Signage / Kiosk / Billboard / Poster / Screen / Decal (Signage1K)
			if (p.find("clothes/"sv) != std::string_view::npos ||
			    p.find("actors/"sv) != std::string_view::npos) {
				if (flags == 0u && IsPbrAuxSuffix(p)) {
					return kProtFlagPbrAux;
				}
				return flags;
			}

			if (p.find("textures/interface/"sv) != std::string_view::npos ||
			    p.find("textures/setdressing/neon/"sv) != std::string_view::npos) {
				return static_cast<std::uint8_t>(flags | kProtFlagSignage);
			}

			static constexpr std::string_view kStrongKeywords[] = {
				"signage"sv, "/signs/"sv, "sign_"sv, "_sign"sv,
				"kiosk"sv, "billboard"sv, "poster"sv, "advert"sv,
				"vending"sv, "splashscreen"sv, "terminal"sv,
				"missionboard"sv, "bountyboard"sv, "graffiti"sv,
				"magazine"sv, "mural"sv, "painting"sv, "placard"sv,
				"banner"sv, "logo"sv, "label"sv, "screen"sv,
				"display"sv, "monitor"sv, "graphic"sv, "dataslate"sv,
				"slate_"sv, "_slate"sv, "/books/"sv, "book_"sv,
				"menu_"sv, "holo"sv, "emblem"sv, "stencil"sv, "sticker"sv
			};
			for (const auto kw : kStrongKeywords) {
				if (p.find(kw) != std::string_view::npos) {
					return static_cast<std::uint8_t>(flags | kProtFlagSignage);
				}
			}

			if (HasSignToken(p)) {
				return static_cast<std::uint8_t>(flags | kProtFlagSignage);
			}

			if (p.find("decal"sv) != std::string_view::npos) {
				static constexpr std::string_view kEnvDecalExclude[] = {
					"impactdecal"sv, "grunge"sv, "blood"sv, "dirt"sv,
					"puddle"sv, "stain"sv, "scorch"sv, "crack"sv,
					"damage"sv, "wear"sv, "rust"sv, "moss"sv,
					"frost"sv, "snow"sv, "oil"sv
				};
				for (const auto ex : kEnvDecalExclude) {
					if (p.find(ex) != std::string_view::npos) {
						if (flags == 0u && IsPbrAuxSuffix(p)) {
							return kProtFlagPbrAux;
						}
						return flags;
					}
				}
				return static_cast<std::uint8_t>(flags | kProtFlagSignage);
			}

			if (flags == 0u && IsPbrAuxSuffix(p)) {
				return kProtFlagPbrAux;
			}
			return flags;
		}

		[[nodiscard]] constexpr std::uint32_t ProtectedFlagsToEntryBits(std::uint8_t a_flags) noexcept
		{
			return ((a_flags & kProtFlagSignage) ? kEntryProtectedBit : 0u) |
			       ((a_flags & kProtFlagHero) ? kEntryHeroBit : 0u) |
			       ((a_flags & kProtFlagWeapon) ? kEntryWeaponHeroBit : 0u) |
			       ((a_flags & kProtFlagApparel) ? kEntryThirdPersonHeroBit : 0u) |
			       ((a_flags & kProtFlagPbrAux) ? kEntryPbrAuxBit : 0u);
		}

		[[nodiscard]] bool IsActiveHeroEntry(std::uint32_t a_packed) noexcept
		{
			if ((a_packed & kEntryValidBit) == 0u || !g_protectHeroTextures.load(std::memory_order_relaxed)) {
				return false;
			}
			if ((a_packed & kEntryHeroBit) != 0u) {
				return true;  // Core Hero (faces/eyes/heads/cockpits): always active
			}
			const bool cameraAware = g_cameraAwareEnabled.load(std::memory_order_relaxed);
			if (cameraAware && g_cameraInThirdPerson.load(std::memory_order_relaxed)) {
				return (a_packed & kEntryThirdPersonHeroBit) != 0u;  // 3rd-person: spacesuits/helmets/packs/apparel
			}
			return (a_packed & kEntryWeaponHeroBit) != 0u;  // 1st-person (or camera-aware off): weapons
		}

		void BeginEarlyBindings() noexcept
		{
			// Allocate once before installing the capture hooks. No allocations on bind.
			g_earlyBindings.reset(new (std::nothrow) TexIdKey[kMaxTrackedHandles]{});
			if (!g_earlyBindings) {
				REX::WARN("STQC: Unable to retain pre-index texture IDs; protected tiers will update on rebind.");
				return;
			}
			g_trackingEarlyBindings.store(true, std::memory_order_release);
		}

		std::uint32_t PublishCapEntry(std::uint32_t a_handle, const TexIdKey& a_key, std::uint32_t a_packed) noexcept
		{
			const auto store = [&] {
				if (a_handle < kMaxTrackedHandles) {
					const std::uint32_t prev    = g_texCapTable[a_handle].exchange(a_packed, std::memory_order_relaxed);
					const std::uint32_t prevDeg = (prev & kEntryValidBit) ? ((prev >> 29) & 7u) : 7u;
					const std::uint32_t newDeg  = (a_packed >> 29) & 7u;
					if (newDeg < 7u && newDeg != prevDeg) {
						const std::uint32_t now32 = g_smoothTickMs.load(std::memory_order_relaxed);
						const std::uint32_t stamp = (now32 != 0u) ? now32 : static_cast<std::uint32_t>(NowMs());
						g_texSmoothStamp[a_handle].store(stamp ? stamp : 1u, std::memory_order_relaxed);
					}
					UpdateMaxSeenHandle(a_handle);
				}
				return a_packed;
			};
			if (g_trackingEarlyBindings.load(std::memory_order_acquire)) {
				std::unique_lock lock{ g_protectedIdMutex };
				if (g_earlyBindings) {
					// A recycled handle must only inherit its latest texture's classification.
					if (a_handle < kMaxTrackedHandles) {
						g_earlyBindings[a_handle] = a_key;
					}
					return store();
				}
			}
			if ((a_packed & kEntryAllProtectedBits) != kEntryAllProtectedBits) {
				std::shared_lock lock{ g_protectedIdMutex };
				if (const auto it = g_protectedTexIds.find(a_key); it != g_protectedTexIds.end()) {
					a_packed |= ProtectedFlagsToEntryBits(it->second);
				}
			}
			return store();
		}

		std::uint32_t FinishEarlyBindings() noexcept
		{
			std::unique_lock lock{ g_protectedIdMutex };
			if (!g_earlyBindings) {
				return 0;
			}
			std::uint32_t tagged = 0;
			const auto last = g_maxSeenHandle.load(std::memory_order_relaxed);
			for (std::uint32_t i = 0; i <= last && i < kMaxTrackedHandles; ++i) {
				if (g_earlyBindings[i].b != 0) {
					if (const auto it = g_protectedTexIds.find(g_earlyBindings[i]); it != g_protectedTexIds.end()) {
						const auto bits = ProtectedFlagsToEntryBits(it->second);
						if (bits != 0) {
							g_texCapTable[i].fetch_or(bits, std::memory_order_relaxed);
							++tagged;
						}
					}
				}
			}
			g_earlyBindings.reset();
			g_trackingEarlyBindings.store(false, std::memory_order_release);
			return tagged;
		}

		void RegisterProtectedTexId(const TexIdKey& a_key, std::uint8_t a_flags) noexcept
		{
			if (a_flags == 0u) {
				return;
			}
			{
				std::shared_lock lock{ g_protectedIdMutex };
				if (const auto it = g_protectedTexIds.find(a_key); it != g_protectedTexIds.end()) {
					if ((it->second & a_flags) == a_flags) {
						return;
					}
				}
			}
			std::unique_lock lock{ g_protectedIdMutex };
			auto& slot = g_protectedTexIds[a_key];
			const std::uint8_t added = static_cast<std::uint8_t>(a_flags & ~slot);
			slot |= a_flags;
			if (added & kProtFlagSignage) {
				g_runtimeProtectedIndexed.fetch_add(1, std::memory_order_relaxed);
			}
			if (added & (kProtFlagHero | kProtFlagWeapon)) {
				g_runtimeHeroIndexed.fetch_add(1, std::memory_order_relaxed);
			}
			if (added & kProtFlagApparel) {
				g_runtimeApparelIndexed.fetch_add(1, std::memory_order_relaxed);
			}
			if (added & kProtFlagPbrAux) {
				g_runtimePbrAuxIndexed.fetch_add(1, std::memory_order_relaxed);
			}
		}

		void Hook_BSResIdGen(TexIdKey* a_outId, const char* a_path)
		{
			g_origBSResIdGen(a_outId, a_path);
			// Fast exit for non-.dds resources ("dds\0" == 0x00736464)
			if (!a_outId || !a_path || a_outId->b != 0x00736464u) {
				return;
			}
			if (const auto flags = ClassifyProtectedPath(std::string_view{ a_path }); flags != 0u) {
				RegisterProtectedTexId(*a_outId, flags);
			}
		}

		// Match BSResource::ID without invoking engine code on a background thread.
		// Both CRCs start at zero; the directory includes "textures" but not "Data".
		[[nodiscard]] TexIdKey LooseDdsKey(std::string a_path) noexcept
		{
			for (auto& ch : a_path) {
				if (ch == '/') {
					ch = '\\';
				} else if (ch >= 'A' && ch <= 'Z') {
					ch = static_cast<char>(ch + ('a' - 'A'));
				}
			}
			const std::string_view path{ a_path };
			const auto slash = path.rfind('\\');
			if (slash == path.npos || !path.ends_with(".dds"sv) || slash + 5 >= path.size()) {
				return {};
			}
			const auto crc = [](std::string_view text) {
				return RE::detail::GenerateCRC32({ reinterpret_cast<const std::uint8_t*>(text.data()), text.size() });
			};
			return { crc(path.substr(slash + 1, path.size() - slash - 5)), 0x00736464u, crc(path.substr(0, slash)) };
		}

		struct ProtectedScanEntry
		{
			TexIdKey     key{};
			std::uint8_t flags{ 0 };
		};

		void ScanLooseSignage(const std::filesystem::path& a_dataDir, std::vector<ProtectedScanEntry>& a_outKeys)
		{
			namespace fs = std::filesystem;
			std::error_code ec;
			const auto root = a_dataDir / L"Textures";
			if (!fs::is_directory(root, ec)) {
				return;
			}
			// Preserve virtual paths supplied by mod managers. Never open the DDS,
			// resolve it to a physical mod directory or follow directory junctions.
			constexpr auto opts = fs::directory_options::skip_permission_denied;
			fs::recursive_directory_iterator it(root, opts, ec), end;
			for (; it != end && !g_stopping.load(std::memory_order_acquire); it.increment(ec)) {
				const auto& path = it->path();
				if (it->is_directory(ec)) {
					const auto attrs = GetFileAttributesW(path.c_str());
					if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
						it.disable_recursion_pending();
					}
					continue;
				}
				if (!it->is_regular_file(ec) || _wcsicmp(path.extension().c_str(), L".dds") != 0) {
					continue;
				}
				auto relative = PathToUtf8(path.lexically_relative(a_dataDir));
				if (const auto flags = ClassifyProtectedPath(relative); flags != 0u) {
					const auto key = LooseDdsKey(std::move(relative));
					if (key.b != 0) {
						a_outKeys.push_back(ProtectedScanEntry{ key, flags });
					}
				}
			}
			if (ec) {
				REX::WARN("STQC: Incomplete loose protected-asset scan of '{}': {}", PathToUtf8(root), ec.value());
			}
		}

		void ScanSingleBA2ForSignage(
			const std::filesystem::path&     a_ba2Path,
			std::vector<ProtectedScanEntry>& a_outKeys)
		{
			std::ifstream fs(a_ba2Path, std::ios::binary);
			if (!fs.is_open()) {
				return;
			}

			std::uint8_t hdr[24]{};
			if (!fs.read(reinterpret_cast<char*>(hdr), sizeof(hdr))) {
				return;
			}
			if (std::memcmp(hdr, "BTDX", 4) != 0 || std::memcmp(hdr + 8, "DX10", 4) != 0) {
				return;
			}

			std::uint32_t version = 0;
			std::uint32_t numFiles = 0;
			std::uint64_t nameTableOffset = 0;
			std::memcpy(&version, hdr + 4, sizeof(version));
			std::memcpy(&numFiles, hdr + 12, sizeof(numFiles));
			std::memcpy(&nameTableOffset, hdr + 16, sizeof(nameTableOffset));

			if (numFiles == 0 || numFiles > 500000 || nameTableOffset <= 24) {
				return;
			}

			std::uint64_t extraHdrBytes = 0;
			if (version == 2) {
				extraHdrBytes = 8;
			} else if (version == 3) {
				extraHdrBytes = 12;
			} else if (version == 1 || version == 7 || version == 8) {
				extraHdrBytes = 0;
			} else {
				return;
			}

			// Pass 1: Read name table and find matching file indices
			fs.seekg(0, std::ios::end);
			const std::streamoff endPos = fs.tellg();
			if (endPos <= 0) {
				return;
			}
			const auto fileEnd = static_cast<std::uint64_t>(endPos);
			if (nameTableOffset >= fileEnd) {
				return;
			}
			const auto nameTableSize = fileEnd - nameTableOffset;
			if (nameTableSize == 0 || nameTableSize > 64ULL * 1024ULL * 1024ULL) {
				return;
			}

			std::vector<char> nameBuf(static_cast<std::size_t>(nameTableSize));
			fs.seekg(static_cast<std::streamoff>(nameTableOffset), std::ios::beg);
			if (!fs.read(nameBuf.data(), static_cast<std::streamsize>(nameTableSize))) {
				return;
			}

			std::vector<std::pair<std::uint32_t, std::uint8_t>> matchedIndices;
			matchedIndices.reserve(256);
			std::size_t cursor = 0;
			for (std::uint32_t i = 0; i < numFiles; ++i) {
				if (cursor + 2 > nameBuf.size()) {
					return;
				}
				std::uint16_t strLen = 0;
				std::memcpy(&strLen, nameBuf.data() + cursor, sizeof(strLen));
				cursor += 2;
				if (cursor + strLen > nameBuf.size()) {
					return;
				}
				const std::string_view pathView{ nameBuf.data() + cursor, strLen };
				cursor += strLen;
				if (const auto flags = ClassifyProtectedPath(pathView); flags != 0u) {
					matchedIndices.emplace_back(i, flags);
				}
			}

			if (matchedIndices.empty()) {
				return;
			}

			// Pass 2: Read entry directory up to matchedIndices.back().first to extract exact 12-byte TexIdKeys
			fs.seekg(static_cast<std::streamoff>(24ULL + extraHdrBytes), std::ios::beg);
			std::uint8_t       entryHdr[24]{};
			std::uint8_t       chunkSkipBuf[256]{};
			const std::uint32_t maxIdx = matchedIndices.back().first;
			std::size_t         matchPos = 0;

			for (std::uint32_t i = 0; i <= maxIdx; ++i) {
				if (!fs.read(reinterpret_cast<char*>(entryHdr), sizeof(entryHdr))) {
					return;
				}
				if (i == matchedIndices[matchPos].first) {
					TexIdKey key{};
					std::memcpy(&key.a, entryHdr + 0, 4);
					std::memcpy(&key.b, entryHdr + 4, 4);
					std::memcpy(&key.c, entryHdr + 8, 4);
					a_outKeys.push_back(ProtectedScanEntry{ key, matchedIndices[matchPos].second });
					++matchPos;
					if (matchPos >= matchedIndices.size()) {
						break;
					}
				}
				const std::uint8_t  numChunks = entryHdr[13];
				std::uint16_t       chunkHdrSize = 0;
				std::memcpy(&chunkHdrSize, entryHdr + 14, sizeof(chunkHdrSize));
				if (chunkHdrSize < 24 || chunkHdrSize > 64) {
					return;
				}
				const std::size_t skipBytes = static_cast<std::size_t>(numChunks) * static_cast<std::size_t>(chunkHdrSize);
				if (skipBytes > 0) {
					if (skipBytes <= sizeof(chunkSkipBuf)) {
						if (!fs.read(reinterpret_cast<char*>(chunkSkipBuf), static_cast<std::streamsize>(skipBytes))) {
							return;
						}
					} else {
						fs.seekg(static_cast<std::streamoff>(skipBytes), std::ios::cur);
						if (!fs.good()) {
							return;
						}
					}
				}
			}
		}

		bool StartWorker(PTP_WORK& a_work, PTP_WORK_CALLBACK a_callback) noexcept
		{
			std::scoped_lock lock{ g_workerMutex };
			if (a_work || g_stopping.load(std::memory_order_acquire)) {
				return a_work != nullptr;
			}
			a_work = CreateThreadpoolWork(a_callback, nullptr, nullptr);
			if (a_work) {
				SubmitThreadpoolWork(a_work);
			} else {
				REX::WARN("STQC: Failed to schedule background work ({}).", GetLastError());
			}
			return a_work != nullptr;
		}

		void CALLBACK ScanSignage(PTP_CALLBACK_INSTANCE, void*, PTP_WORK) noexcept
		{
			try {
				const auto t0 = NowMs();

				const auto exePath = ModulePath();
				if (exePath.empty()) {
					REX::WARN("STQC v2.0 Signage1K: failed to resolve Starfield.exe path for BA2 scan.");
					FinishEarlyBindings();
					return;
				}

				const std::filesystem::path     dataDir = exePath.parent_path() / L"Data";
				std::error_code                 ec;
				std::vector<ProtectedScanEntry> collected;
				collected.reserve(12288);
				std::uint32_t scannedArchives = 0;

				std::filesystem::directory_iterator it(dataDir, ec), end;
				for (; it != end; it.increment(ec)) {
					if (g_stopping.load(std::memory_order_acquire)) {
						return;
					}
					if (!it->is_regular_file(ec)) {
						continue;
					}
					const auto& path = it->path();
					auto        ext  = path.extension().wstring();
					std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) {
						return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + (L'a' - L'A')) : c;
					});
					if (ext != L".ba2") {
						continue;
					}

					auto fname = path.filename().wstring();
					std::transform(fname.begin(), fname.end(), fname.begin(), [](wchar_t c) {
						return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + (L'a' - L'A')) : c;
					});
					if (fname.find(L"lodtextures") != std::wstring::npos ||
					    fname.find(L"generatedtextures") != std::wstring::npos) {
						continue;
					}

					++scannedArchives;
					ScanSingleBA2ForSignage(path, collected);
				}
				if (ec) {
					REX::WARN("STQC: Incomplete BA2 directory scan: {}", ec.value());
				}

				const auto ba2Matches = collected.size();
				if (!g_bsResIdHookInstalled.load(std::memory_order_acquire)) {
					ScanLooseSignage(dataDir, collected);
					if (const auto logs = SFSE::log::log_directory()) {
						// My Games\Starfield\SFSE\Logs -> My Games\Starfield\Data
						ScanLooseSignage(logs->parent_path().parent_path() / L"Data", collected);
					}
				}

				if (g_stopping.load(std::memory_order_acquire)) {
					return;
				}
				std::uint32_t insertedSignage = 0;
				std::uint32_t insertedHero    = 0;
				std::uint32_t insertedApparel = 0;
				std::uint32_t insertedPbrAux  = 0;
				{
					std::unique_lock lock{ g_protectedIdMutex };
					g_protectedTexIds.reserve(g_protectedTexIds.size() + collected.size());
					for (const auto& entry : collected) {
						auto& slot = g_protectedTexIds[entry.key];
						const std::uint8_t added = static_cast<std::uint8_t>(entry.flags & ~slot);
						slot |= entry.flags;
						if (added & kProtFlagSignage) {
							++insertedSignage;
						}
						if (added & (kProtFlagHero | kProtFlagWeapon)) {
							++insertedHero;
						}
						if (added & kProtFlagApparel) {
							++insertedApparel;
						}
						if (added & kProtFlagPbrAux) {
							++insertedPbrAux;
						}
					}
				}
				g_scanProtectedIndexed.store(insertedSignage, std::memory_order_release);
				g_scanHeroIndexed.store(insertedHero, std::memory_order_release);
				g_scanApparelIndexed.store(insertedApparel, std::memory_order_release);
				g_scanPbrAuxIndexed.store(insertedPbrAux, std::memory_order_release);
				const auto earlyTagged = FinishEarlyBindings();

				// Retroactively tag any BA2 metadata entries committed while the scan was running
				std::uint32_t retroTagged = 0;
				{
					std::unique_lock ba2Lock{ g_ba2MapMutex };
					std::shared_lock protLock{ g_protectedIdMutex };
					for (auto& [key, packed] : g_ba2MetaByTexId) {
						if (const auto protIt = g_protectedTexIds.find(key); protIt != g_protectedTexIds.end()) {
							const auto bits = ProtectedFlagsToEntryBits(protIt->second);
							if ((packed & bits) != bits) {
								packed |= bits;
								++retroTagged;
							}
						}
					}
				}

				const auto elapsed = NowMs() - t0;
				REX::INFO(
					"STQC PriorityTiers: scanned {} BA2 archives in {} ms (BA2 matches={}, loose DDS matches={}, newSignage={}, newHero={}, newApparel3P={}, newPbrAux={}, early handles={}, retroTagged={}).",
					scannedArchives,
					elapsed,
					ba2Matches,
					collected.size() - ba2Matches,
					insertedSignage,
					insertedHero,
					insertedApparel,
					insertedPbrAux,
					earlyTagged,
					retroTagged);
			} catch (const std::exception& e) {
				FinishEarlyBindings();
				REX::WARN("STQC: Signage scan interrupted: {}", e.what());
			}
		}

		// -------------------------------------------------------------------------
		// Core v2.0 Degrade Computation — called directly from DegradeLevel_Calc1/2/3.
		// Pure integer, lock-free, O(1), zero allocations.
		// -------------------------------------------------------------------------
		std::uint32_t __fastcall ComputeSmartDegrade(
			std::uint32_t a_handle,
			std::uint32_t a_cx,
			std::uint32_t a_maxDeg) noexcept
		{
			const auto maxDeg = static_cast<std::int32_t>(a_maxDeg & 0xFFu);
			const auto mode = g_largeTextureMode.load(std::memory_order_relaxed);
			const bool allowNative = mode == 2 || (mode == 1 && g_inSpace.load(std::memory_order_relaxed));
			const bool offscreen = (a_cx & 0xFFFFu) == 0xFFFFu;
			const auto tier = g_capTier.load(std::memory_order_relaxed);
			const bool useCap = !offscreen && tier >= 0 && tier <= 2 && g_smartCapEnabled.load(std::memory_order_relaxed);
			const auto packed = a_handle < kMaxTrackedHandles ?
			                        g_texCapTable[a_handle].load(std::memory_order_relaxed) : 0u;
			const auto purge = g_purgeBoost.load(std::memory_order_relaxed);
			const auto panic = g_panicBoost.load(std::memory_order_relaxed) + purge;
			const bool isValid   = (packed & kEntryValidBit) != 0u;
			const bool isHero    = IsActiveHeroEntry(packed);
			const bool isSignage = isValid && ((packed & kEntryProtectedBit) != 0u) &&
			                       g_protectSignageOnVeryLow.load(std::memory_order_relaxed);
			// Under Watchdog relief (panic > 0, no Emergency Purge), shield protected Hero and
			// Signage/Billboard textures from harsh mip drops (0 extra mips in Stage 1 [+2],
			// max +1 mip in Stage 2 [+3]) so billboards, signs, faces, weapons, and cockpits stay
			// readable while ~7,000 non-protected world textures absorb the full emergency relief.
			const std::int32_t effectivePanic =
				(purge == 0 && (isHero || isSignage) && panic > 0)
					? ((panic >= 3) ? 1 : 0)
					: panic;

			// Keep the game's requested mip (including the offscreen sentinel).
			// Only temporary VRAM relief can reduce it, never a preset cap or offset.
			if (allowNative && isValid && ((packed >> 25) & 3u) == 3u) {
				const auto requested = static_cast<std::int32_t>(a_cx & 0xFFFFu);
				return static_cast<std::uint32_t>(std::min(requested + effectivePanic, maxDeg));
			}
			if (offscreen) {
				const std::int32_t warmMax = g_offscreenMaxDeg.load(std::memory_order_relaxed);
				if (warmMax < maxDeg && panic == 0) {
					return static_cast<std::uint32_t>(warmMax);
				}
				return static_cast<std::uint32_t>(maxDeg);
			}

			const std::uint32_t nativeBucket = (packed >> 25) & 3u;
			const bool isPbrAux = isValid && ((packed & kEntryPbrAuxBit) != 0u) &&
			                      !isHero && !isSignage &&
			                      g_smartCapPbrAux.load(std::memory_order_relaxed);

			auto applySmoothDowngrade = [&](std::int32_t a_desired, std::int32_t a_floorDeg) noexcept -> std::int32_t {
				if (!g_smoothTransitionsEnabled.load(std::memory_order_relaxed) ||
				    offscreen ||
				    a_cx == 0u ||
				    panic > 0 ||
				    !isValid ||
				    a_handle >= kMaxTrackedHandles ||
				    g_vramHighPressure.load(std::memory_order_relaxed)) {
					return a_desired;
				}
				const std::int32_t curDeg = static_cast<std::int32_t>((packed >> 29) & 7u);
				// Never hold a texture sharper than its active preset SmartCap/offset floor so
				// lowering presets in Gameplay Options always applies immediately.
				if (curDeg >= 7 || curDeg < a_floorDeg || a_desired <= curDeg) {
					return a_desired;
				}
				const std::uint32_t now32 = g_smoothTickMs.load(std::memory_order_relaxed);
				const std::uint32_t stamp = g_texSmoothStamp[a_handle].load(std::memory_order_relaxed);
				if (now32 != 0u && stamp != 0u && static_cast<std::uint32_t>(now32 - stamp) < 1200u) {
					g_smoothHysteresisHits.fetch_add(1, std::memory_order_relaxed);
					return curDeg;
				}
				if (a_desired > curDeg + 1) {
					g_smoothHysteresisHits.fetch_add(1, std::memory_order_relaxed);
					return curDeg + 1;
				}
				return a_desired;
			};

			std::int32_t desired = static_cast<std::int32_t>(a_cx & 0xFFFFu);
			if (useCap && isValid) {
				// Priority Protection Tiers:
				//  - Signage1K: keeps readable signage/kiosks/screens at 1K on Very Low (tier 0)
				//  - Hero (weapons, NPC faces/eyes, ship cockpits): promotes to 1K on Very Low (tier 0)
				//    and to 2K on Low (tier 1) while VRAM is healthy (panic == 0 && !highPressure).
				//  - PBR Aux (_rough/_metal/_ao/_gloss/_spec): +1 extra mip cap on native >= 1K maps
				//    to save ~20-30% texture VRAM while keeping albedo & normals razor-sharp.
				//  Never exempts during Emergency Purge (purge > 0).
				const bool promoteSignage = purge == 0 && tier == 0 && ((packed & kEntryProtectedBit) != 0u) &&
				                            g_protectSignageOnVeryLow.load(std::memory_order_relaxed);
				const bool promoteHero = purge == 0 && isHero &&
				                         (tier == 0 || (tier == 1 && panic == 0 && !g_vramHighPressure.load(std::memory_order_relaxed)));
				std::int32_t effectiveTier = tier;
				if (promoteHero) {
					effectiveTier = std::min<std::int32_t>(tier + 1, 2);
				} else if (promoteSignage) {
					effectiveTier = 1;
				}
				std::int32_t       capMin     = static_cast<std::int32_t>((packed >> (effectiveTier * 8)) & 0x0Fu);
				const std::int32_t baseCapMin = static_cast<std::int32_t>((packed >> (tier * 8)) & 0x0Fu);
				if (promoteHero && capMin < baseCapMin) {
					g_heroPromotedHits.fetch_add(1, std::memory_order_relaxed);
				} else if (promoteSignage && capMin < baseCapMin) {
					g_signagePromotedHits.fetch_add(1, std::memory_order_relaxed);
				} else if (isPbrAux && nativeBucket >= 1u) {
					const std::int32_t auxCap = std::min(capMin + 1, maxDeg);
					if (auxCap > capMin) {
						capMin = auxCap;
						g_pbrAuxCappedHits.fetch_add(1, std::memory_order_relaxed);
					}
				}
				desired = std::clamp(std::max(desired, capMin) + effectivePanic, 0, maxDeg);
				desired = applySmoothDowngrade(desired, capMin);
				return static_cast<std::uint32_t>(std::clamp(desired, 0, maxDeg));
			}

			// Uniform offset mode (Vanilla/High/Ultra, SmartCap disabled, or handle not yet seen)
			const std::int32_t userOff = g_userDegradeOffset.load(std::memory_order_relaxed);
			std::int32_t       floorDeg = std::max(0, userOff);
			desired += userOff + effectivePanic;
			if (isPbrAux && nativeBucket >= 2u) {
				const std::int32_t auxMin = std::min(1, maxDeg);
				floorDeg = std::max(floorDeg, auxMin);
				if (desired < auxMin) {
					desired = auxMin;
					g_pbrAuxCappedHits.fetch_add(1, std::memory_order_relaxed);
				}
			}
			desired = std::clamp(desired, 0, maxDeg);
			desired = applySmoothDowngrade(desired, floorDeg);
			return static_cast<std::uint32_t>(std::clamp(desired, 0, maxDeg));
		}

		// SmartCap-aware Swap-Mode Rebalancer helpers (called by surgical stubs in 0x142A48FE0):
		//  - Spot 1 (0x142A4916A): evaluates excess degrade above this texture's SmartCap/preset
		//    close-up floor (`minDeg = ComputeSmartDegrade(handle, 0, maxDeg)`), so already-capped
		//    4K textures (`curDeg <= minDeg`, excess == 0) never steal the swap slot from blurry
		//    close-up 1K/signage/world textures. Also gates donor-pair lock (`foundPair = 1`) on
		//    actual donor eligibility (`curDeg < maxDeg && curDeg < 2 && maxDeg >= 2`), matching
		//    0x142A492A0, and shields protected Hero & Signage textures from being sacrificed as
		//    donors while VRAM is not in panic. Returns bits 0..7 = excess, bit 8 (0x100) = canDonate.
		std::uint32_t __fastcall ComputeSwapRebalanceCandidate(
			std::uint32_t a_handle,
			std::uint32_t a_curDeg,
			std::uint32_t a_maxDeg) noexcept
		{
			const std::uint32_t curDeg    = a_curDeg & 0xFFu;
			const std::uint32_t maxDeg    = a_maxDeg & 0xFFu;
			const std::uint32_t minDeg    = ComputeSmartDegrade(a_handle, 0u, maxDeg);
			const std::uint32_t excess    = (curDeg > minDeg) ? (curDeg - minDeg) : 0u;
			bool shieldedDonor = false;
			if (a_handle < kMaxTrackedHandles && g_panicBoost.load(std::memory_order_relaxed) == 0) {
				const std::uint32_t packed = g_texCapTable[a_handle].load(std::memory_order_relaxed);
				if ((packed & kEntryValidBit) != 0u) {
					shieldedDonor = IsActiveHeroEntry(packed) ||
					                (((packed & kEntryProtectedBit) != 0u) && g_protectSignageOnVeryLow.load(std::memory_order_relaxed));
				}
			}
			const std::uint32_t canDonate = (!shieldedDonor && curDeg < maxDeg && curDeg < 2u && maxDeg >= 2u) ? 0x100u : 0u;
			return (excess & 0xFFu) | canDonate;
		}

		//  - Spot 2 (0x142A49338): replaces `xor bl, bl` (hardcoded Mip 0 upgrade target) with the
		//    winner's SmartCap/preset close-up floor `minDeg`, so close-up 1K/signage textures
		//    upgrade freely to Mip 0 in Swap Mode while capped 4K textures never overshoot their cap.
		std::uint32_t __fastcall ComputeSwapRebalanceMinDeg(
			std::uint32_t a_handle,
			std::uint32_t a_maxDeg) noexcept
		{
			const std::uint32_t minDeg = ComputeSmartDegrade(a_handle, 0u, a_maxDeg & 0xFFu);
			if (minDeg > 0u) {
				g_swapRebalanceClamped.fetch_add(1u, std::memory_order_relaxed);
			}
			return minDeg;
		}

		// -------------------------------------------------------------------------
		// Hook 1: BA2 texture commit (0x1424C2318 -> 0x1428FAF60)
		// Captures exact native (width, height) and per-chunk mip layout from BA2 headers.
		// -------------------------------------------------------------------------
		void Hook_BA2Commit(
			void*               a_texObjPtr,
			void*               a_buf,
			const std::uint8_t* a_ba2Header,
			const std::uint8_t* a_chunkInfo,
			std::uintptr_t      a_arg5,
			std::uintptr_t      a_arg6,
			std::uintptr_t      a_arg7,
			std::uintptr_t      a_arg8,
			std::uintptr_t      a_arg9,
			std::uintptr_t      a_arg10)
		{
			if (a_texObjPtr && a_ba2Header && a_chunkInfo && a_ba2Header[8] == 1) {
				const std::uint16_t dim0      = *reinterpret_cast<const std::uint16_t*>(a_ba2Header + 0);
				const std::uint16_t dim1      = *reinterpret_cast<const std::uint16_t*>(a_ba2Header + 2);
				const std::uint8_t  numChunks = std::min<std::uint8_t>(a_chunkInfo[0x14], 4);

				if (dim0 > 0 && dim1 > 0 && numChunks > 0) {
					const std::uint8_t* chunkMips = a_chunkInfo + 0x10;
					std::uint32_t       mip       = 0;
					std::uint8_t        min512    = 0xFF;
					std::uint8_t        min1K     = 0xFF;
					std::uint8_t        min2K     = 0xFF;

					for (std::uint8_t c = 0; c < numChunks; ++c) {
						const std::uint64_t w  = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(dim0) >> mip);
						const std::uint64_t h  = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(dim1) >> mip);
						const std::uint64_t px = w * h;
						if (min2K == 0xFF && px <= 2048ULL * 2048ULL) {
							min2K = c;
						}
						if (min1K == 0xFF && px <= 1024ULL * 1024ULL) {
							min1K = c;
						}
						if (min512 == 0xFF && px <= 512ULL * 512ULL) {
							min512 = c;
						}
						mip += chunkMips[c];
					}

					const std::uint8_t lastChunk = static_cast<std::uint8_t>(numChunks - 1);
					if (min2K == 0xFF) {
						min2K = lastChunk;
					}
					if (min1K == 0xFF) {
						min1K = lastChunk;
					}
					if (min512 == 0xFF) {
						min512 = lastChunk;
					}

					const std::uint8_t bucket = ClassifyPixelBucket(dim0, dim1);

					if (const auto* texObj = *reinterpret_cast<const std::uint8_t* const*>(a_texObjPtr)) {
						const TexIdKey key{
							*reinterpret_cast<const std::uint32_t*>(texObj + 0x08),
							*reinterpret_cast<const std::uint32_t*>(texObj + 0x0C),
							*reinterpret_cast<const std::uint32_t*>(texObj + 0x10)
						};
						const std::uint32_t handle = *reinterpret_cast<const std::uint32_t*>(texObj + 0x38);
						const auto packed = PackCapEntry(min512, min1K, min2K, bucket, true, false);
						std::unique_lock lock{ g_ba2MapMutex };
						g_ba2MetaByTexId[key] = PublishCapEntry(handle, key, packed);
					}
				}
			}

			g_origBA2Commit(a_texObjPtr, a_buf, a_ba2Header, a_chunkInfo, a_arg5, a_arg6, a_arg7, a_arg8, a_arg9, a_arg10);
		}

		void RecordHandleMetadata(std::uint32_t a_handle, const std::uint8_t* a_gpuRes) noexcept
		{
			if (a_handle >= kMaxTrackedHandles || g_exeBase == 0) {
				return;
			}

			const auto* blockTablePtr = *reinterpret_cast<const std::uint8_t* const*>(g_exeBase + kRvaTexBlockTable);
			if (!blockTablePtr) {
				return;
			}
			// Mirror UpgradeTextures: bits 23..45 bound handles, +0x20 marks occupied slots.
			const auto limits = *reinterpret_cast<const std::uint64_t*>(blockTablePtr + 0x38);
			if (a_handle >= ((limits >> 23) & 0x7FFFFFu)) {
				return;
			}
			const std::uint32_t blockIdx = a_handle >> 6;
			const std::uint32_t slot     = a_handle & 0x3Fu;
			const auto* occupied = *reinterpret_cast<const std::uint64_t* const*>(blockTablePtr + 0x20);
			if (!occupied || !(occupied[blockIdx] & (1ULL << slot))) {
				return;
			}
			const auto* blocks = *reinterpret_cast<const std::uint8_t* const* const*>(blockTablePtr + 0x48);
			if (!blocks) {
				return;
			}
			const auto*         block    = blocks[blockIdx];
			if (!block) {
				return;
			}

			// 1. Prefer exact BA2 chunk metadata captured by Hook_BA2Commit
			const auto*    idBase = block + 0x400 + static_cast<std::size_t>(slot) * 12;
			const TexIdKey key{
				*reinterpret_cast<const std::uint32_t*>(idBase + 0),
				*reinterpret_cast<const std::uint32_t*>(idBase + 4),
				*reinterpret_cast<const std::uint32_t*>(idBase + 8)
			};

			std::uint32_t packed = 0;
			{
				std::shared_lock lock{ g_ba2MapMutex };
				if (const auto it = g_ba2MetaByTexId.find(key); it != g_ba2MetaByTexId.end()) {
					packed = it->second;
				}
			}

			const std::uint8_t curDeg = block[0x300 + static_cast<std::size_t>(slot) * 4];
			const std::uint8_t maxDeg = block[0x301 + static_cast<std::size_t>(slot) * 4];

			if (packed != 0) {
				packed = (packed & ~kEntryCurDegMask) | ((static_cast<std::uint32_t>(curDeg) & 7u) << 29);
				PublishCapEntry(a_handle, key, packed);
				return;
			}

			// 2. Fallback for loose .dds mod textures: read loaded dimensions from gpuResource (+0x48/+0x4A)
			//    and reconstruct native dimensions via currentDegrade (+0x300).
			if (!a_gpuRes) {
				return;
			}
			const std::uint16_t curW = *reinterpret_cast<const std::uint16_t*>(a_gpuRes + 0x48);
			const std::uint16_t curH = *reinterpret_cast<const std::uint16_t*>(a_gpuRes + 0x4A);
			if (curW == 0 || curH == 0 || curDeg > 8) {
				return;
			}

			const std::uint64_t nativeW = std::min<std::uint64_t>(16384ULL, static_cast<std::uint64_t>(curW) << curDeg);
			const std::uint64_t nativeH = std::min<std::uint64_t>(16384ULL, static_cast<std::uint64_t>(curH) << curDeg);

			auto calcMinDeg = [&](std::uint64_t a_maxPixels) noexcept -> std::uint8_t {
				for (std::uint8_t d = 0; d <= maxDeg; ++d) {
					const std::uint64_t w = std::max<std::uint64_t>(1, nativeW >> d);
					const std::uint64_t h = std::max<std::uint64_t>(1, nativeH >> d);
					if (w * h <= a_maxPixels) {
						return d;
					}
				}
				return maxDeg;
			};

			const std::uint8_t  min512      = calcMinDeg(512ULL * 512ULL);
			const std::uint8_t  min1K       = calcMinDeg(1024ULL * 1024ULL);
			const std::uint8_t  min2K       = calcMinDeg(2048ULL * 2048ULL);
			const std::uint8_t  bucket      = ClassifyPixelBucket(nativeW, nativeH);
			PublishCapEntry(a_handle, key, PackCapEntry(min512, min1K, min2K, bucket, false, false, curDeg));
		}

		void Hook_BindTexDesc1(void* a_mgr, std::uint32_t a_handle, const std::uint8_t* a_gpuRes)
		{
			g_origBindTexDesc1(a_mgr, a_handle, a_gpuRes);
			RecordHandleMetadata(a_handle, a_gpuRes);
		}

		void Hook_BindTexDesc2(void* a_mgr, std::uint32_t a_handle, const std::uint8_t* a_gpuRes)
		{
			g_origBindTexDesc2(a_mgr, a_handle, a_gpuRes);
			RecordHandleMetadata(a_handle, a_gpuRes);
		}

		[[nodiscard]] std::string WideToAscii(const wchar_t* a_ws)
		{
			std::string out;
			if (!a_ws) {
				return out;
			}
			for (std::size_t i = 0; i < 512 && a_ws[i] != L'\0'; ++i) {
				const wchar_t ch = a_ws[i];
				out.push_back((ch >= 32 && ch <= 126) ? static_cast<char>(ch) : '?');
			}
			return out;
		}

		void EnsureDxgiAdapter()
		{
			std::call_once(g_dxgiInitOnce, []() {
				// Load dxgi.dll dynamically so STQC.dll has zero static DXGI IAT dependency
				// (improves compatibility with Linux/Proton vkd3d-proton/DXVK prefixes).
				using CreateDXGIFactory1Fn = HRESULT(WINAPI*)(REFIID, void**);
				HMODULE dxgiMod            = GetModuleHandleW(L"dxgi.dll");
				if (!dxgiMod) {
					dxgiMod = LoadLibraryW(L"dxgi.dll");
				}
				const auto createFactory1 =
					dxgiMod
						? reinterpret_cast<CreateDXGIFactory1Fn>(GetProcAddress(dxgiMod, "CreateDXGIFactory1"))
						: nullptr;

				Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
				if (!createFactory1 || FAILED(createFactory1(IID_PPV_ARGS(&factory))) || !factory) {
					REX::WARN("STQC: CreateDXGIFactory1 failed or unavailable — DXGI VRAM Watchdog disabled.");
					return;
				}

				Microsoft::WRL::ComPtr<IDXGIAdapter3> bestAdapter;
				DXGI_ADAPTER_DESC1                    bestDesc{};
				std::uint64_t                         bestDedicated = 0;
				std::uint64_t                         bestUsage     = 0;

				for (UINT idx = 0;; ++idx) {
					Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter1;
					if (factory->EnumAdapters1(idx, &adapter1) == DXGI_ERROR_NOT_FOUND) {
						break;
					}
					if (!adapter1) {
						continue;
					}

					DXGI_ADAPTER_DESC1 desc{};
					if (FAILED(adapter1->GetDesc1(&desc))) {
						continue;
					}
					if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
						continue;
					}

					Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter3;
					if (FAILED(adapter1.As(&adapter3)) || !adapter3) {
						continue;
					}

					DXGI_QUERY_VIDEO_MEMORY_INFO memInfo{};
					const std::uint64_t usage =
						SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memInfo))
							? memInfo.CurrentUsage
							: 0;

					const std::uint64_t dedicated = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
					if (!bestAdapter || dedicated > bestDedicated || (dedicated == bestDedicated && usage > bestUsage)) {
						bestAdapter   = adapter3;
						bestDesc      = desc;
						bestDedicated = dedicated;
						bestUsage     = usage;
					}
				}

				if (!bestAdapter) {
					REX::WARN("STQC: No hardware IDXGIAdapter3 found — DXGI VRAM Watchdog unavailable.");
					return;
				}

				g_dxgiAdapter3 = bestAdapter.Detach();
				g_dedicatedVramMB.store(bestDedicated / (1024ULL * 1024ULL), std::memory_order_release);
				g_dxgiReady.store(true, std::memory_order_release);

				DXGI_QUERY_VIDEO_MEMORY_INFO localInfo{};
				DXGI_QUERY_VIDEO_MEMORY_INFO nonLocalInfo{};
				std::uint64_t                budgetMB    = 0;
				std::uint64_t                usageMB     = 0;
				std::uint64_t                sharedMB    = 0;
				std::uint64_t                sharedBudg  = 0;
				std::uint64_t                availResMB  = 0;
				std::uint64_t                reservedMB  = 0;
				if (SUCCEEDED(g_dxgiAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &localInfo))) {
					budgetMB   = localInfo.Budget / (1024ULL * 1024ULL);
					usageMB    = localInfo.CurrentUsage / (1024ULL * 1024ULL);
					availResMB = localInfo.AvailableForReservation / (1024ULL * 1024ULL);
					// v3.1.2: Claim WDDM physical VRAM reservation floor (up to 85% of DXGI Budget,
					// strictly clamped to AvailableForReservation) so Windows VidMm protects Starfield's
					// dedicated VRAM floor before background/DWM allocations force System RAM demotion.
					const UINT64 targetRes = std::min<UINT64>(
						localInfo.AvailableForReservation,
						(localInfo.Budget * 85ULL) / 100ULL);
					if (targetRes >= 512ULL * 1024ULL * 1024ULL &&
					    SUCCEEDED(g_dxgiAdapter3->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, targetRes))) {
						g_lastReservedLocalBytes.store(targetRes, std::memory_order_relaxed);
						reservedMB = targetRes / (1024ULL * 1024ULL);
					}
				}
				if (SUCCEEDED(g_dxgiAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocalInfo))) {
					sharedMB   = nonLocalInfo.CurrentUsage / (1024ULL * 1024ULL);
					sharedBudg = nonLocalInfo.Budget / (1024ULL * 1024ULL);
				}

				REX::INFO(
					"STQC: DXGI VRAM Watchdog attached to '{}' (Dedicated: {} MB, Local: {}/{} MB, Reserved: {}/{} MB, Shared: {}/{} MB).",
					WideToAscii(bestDesc.Description),
					bestDedicated / (1024ULL * 1024ULL),
					usageMB,
					budgetMB,
					reservedMB,
					availResMB,
					sharedMB,
					sharedBudg);
			});
		}

		void RefreshDxgiVideoMemoryReservation() noexcept
		{
			if (!g_dxgiReady.load(std::memory_order_acquire) || !g_dxgiAdapter3) {
				return;
			}
			DXGI_QUERY_VIDEO_MEMORY_INFO localInfo{};
			if (FAILED(g_dxgiAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &localInfo))) {
				return;
			}
			const UINT64 targetRes = std::min<UINT64>(
				localInfo.AvailableForReservation,
				(localInfo.Budget * 85ULL) / 100ULL);
			if (targetRes < 512ULL * 1024ULL * 1024ULL) {
				return;
			}
			const auto prev = g_lastReservedLocalBytes.load(std::memory_order_relaxed);
			const auto diff = (targetRes >= prev) ? (targetRes - prev) : (prev - targetRes);
			if (diff >= 64ULL * 1024ULL * 1024ULL) {
				if (SUCCEEDED(g_dxgiAdapter3->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, targetRes))) {
					g_lastReservedLocalBytes.store(targetRes, std::memory_order_relaxed);
				}
			}
		}

		struct DxgiVramSnapshot
		{
			std::uint64_t localUsageMB{ 0 };
			std::uint64_t localBudgetMB{ 0 };
			std::uint64_t localPct{ 0 };
			std::uint64_t nonLocalUsageMB{ 0 };
			std::uint64_t nonLocalBudgetMB{ 0 };
			bool          valid{ false };
		};

		[[nodiscard]] DxgiVramSnapshot QueryDxgiVram() noexcept
		{
			DxgiVramSnapshot snap{};
			if (!g_dxgiReady.load(std::memory_order_acquire) || !g_dxgiAdapter3) {
				return snap;
			}

			DXGI_QUERY_VIDEO_MEMORY_INFO localInfo{};
			if (FAILED(g_dxgiAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &localInfo))) {
				return snap;
			}

			snap.localBudgetMB = localInfo.Budget / (1024ULL * 1024ULL);
			snap.localUsageMB  = localInfo.CurrentUsage / (1024ULL * 1024ULL);
			if (snap.localBudgetMB < 1024ULL) {
				return snap;
			}
			g_dxgiSyncLocalUsageBytes.store(localInfo.CurrentUsage, std::memory_order_relaxed);
			g_dxgiSyncLocalBudgetBytes.store(localInfo.Budget, std::memory_order_relaxed);
			g_dxgiSyncSampleMs.store(NowMs(), std::memory_order_release);
			snap.localPct = (snap.localUsageMB * 100ULL) / snap.localBudgetMB;

			DXGI_QUERY_VIDEO_MEMORY_INFO nonLocalInfo{};
			if (SUCCEEDED(g_dxgiAdapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocalInfo))) {
				snap.nonLocalUsageMB  = nonLocalInfo.CurrentUsage / (1024ULL * 1024ULL);
				snap.nonLocalBudgetMB = nonLocalInfo.Budget / (1024ULL * 1024ULL);
			}

			snap.valid = true;
			return snap;
		}

		struct EngineBudgetSnapshot
		{
			std::uint64_t effectiveBudgetMB{ 0 };
			std::uint64_t usageMB{ 0 };
			std::uint64_t underBudgetMB{ 0 };
			std::uint8_t  budgetState{ 0 };
			std::int64_t  pendingEvictBytes{ 0 };
			bool          valid{ false };
		};

		[[nodiscard]] EngineBudgetSnapshot ReadEngineBudgetSnapshot() noexcept
		{
			EngineBudgetSnapshot snap{};
			if (!g_pendingEvictPtr || !g_renderCorePtr) {
				return snap;
			}
			snap.pendingEvictBytes = _InterlockedCompareExchange64(g_pendingEvictPtr, 0, 0);
			const auto* renderCore = *g_renderCorePtr;
			if (!renderCore) {
				return snap;
			}
			const auto* budgetObj = *reinterpret_cast<const std::uint8_t* const*>(renderCore + 0xF8);
			if (!budgetObj) {
				return snap;
			}
			snap.effectiveBudgetMB = (*reinterpret_cast<const std::uint64_t*>(budgetObj + 0x08)) / (1024ULL * 1024ULL);
			snap.usageMB           = (*reinterpret_cast<const std::uint64_t*>(budgetObj + 0x10)) / (1024ULL * 1024ULL);
			snap.underBudgetMB     = (*reinterpret_cast<const std::uint64_t*>(budgetObj + 0x18)) / (1024ULL * 1024ULL);
			snap.budgetState       = *reinterpret_cast<const std::uint8_t*>(budgetObj + 0x28);
			snap.valid             = true;
			return snap;
		}

		// -------------------------------------------------------------------------
		// v3.1.2 Native GPU Pool Telemetry, Render-Thread Deep VRAM Purge & WDDM
		// Residency Re-Promotion (all SEH helpers are strictly POD / zero C++ dtors).
		// -------------------------------------------------------------------------
		struct GpuPoolTelemetry
		{
			std::uint64_t d3d12maBlockMB{ 0 };
			std::uint64_t d3d12maAllocMB{ 0 };
			std::uint32_t rgSlabs{ 0 };
			std::uint64_t rgMB{ 0 };
			std::uint32_t slSlabs{ 0 };
			std::uint64_t slMB{ 0 };
			std::uint32_t gpuMgrSlabs{ 0 };
			std::uint64_t gpuMgrMB{ 0 };
			bool          valid{ false };
		};

		// Only the render thread walks engine pools. Never hold this lock during an engine call.
		std::mutex g_poolSnapshotMutex;
		GpuPoolTelemetry g_poolSnapshot{};

		GpuPoolTelemetry GetPoolSnapshot()
		{
			std::scoped_lock lock{ g_poolSnapshotMutex };
			return g_poolSnapshot;
		}

		void PublishPoolSnapshot(const GpuPoolTelemetry& a_snapshot)
		{
			std::scoped_lock lock{ g_poolSnapshotMutex };
			g_poolSnapshot = a_snapshot;
		}

		struct RtPurgeStats
		{
			GpuPoolTelemetry before{};
			GpuPoolTelemetry after{};
			std::uint32_t    rgAllocators{ 0 };
			std::uint32_t    slAllocators{ 0 };
			std::uint32_t    gpuMgrAllocators{ 0 };
			std::uint32_t    prioRaisedHeaps{ 0 };
			bool             rgPurged{ false };
			bool             ok{ false };
		};

		struct StarfieldSpinlock
		{
			void* ptr{ nullptr };

			void Lock(void* a_lock) noexcept
			{
				if (a_lock && g_spinlockAcquire) {
					g_spinlockAcquire(a_lock);
					ptr = a_lock;
				}
			}

			void Unlock() noexcept
			{
				if (ptr) {
					_InterlockedExchangeAdd(reinterpret_cast<volatile long*>(ptr), -1);
					if (g_wakeByAddressSingle) {
						g_wakeByAddressSingle(ptr);
					}
					ptr = nullptr;
				}
			}
		};

		void InspectBlockAllocatorSEH(
			const std::uint8_t* a_alloc,
			std::uint32_t&      a_outSlabs,
			std::uint64_t&      a_outBytes) noexcept
		{
			if (!a_alloc) {
				return;
			}
			StarfieldSpinlock lock{};
			__try {
				if (*reinterpret_cast<const std::uint32_t*>(a_alloc + 0x20) != 1u) {
					return;  // Only D3D12_HEAP_TYPE_DEFAULT (LOCAL VRAM)
				}
				if (a_alloc[0xCA] != 0) {
					lock.Lock(const_cast<std::uint8_t*>(a_alloc + 0x50));
				}
				const auto* begin = *reinterpret_cast<const std::uint8_t* const*>(a_alloc + 0x00);
				const auto* end   = *reinterpret_cast<const std::uint8_t* const*>(a_alloc + 0x08);
				if (begin && end > begin) {
					const auto count = static_cast<std::size_t>(end - begin) / 0x20u;
					if (count <= 2048u) {
						for (std::size_t i = 0; i < count; ++i) {
							const auto* slab     = begin + i * 0x20u;
							const auto* d3dAlloc = *reinterpret_cast<const std::uint8_t* const*>(slab + 0x08);
							if (d3dAlloc) {
								const auto sz = *reinterpret_cast<const std::uint64_t*>(d3dAlloc + 0x08);
								if (sz <= (2ULL * 1024ULL * 1024ULL * 1024ULL)) {
									++a_outSlabs;
									a_outBytes += sz;
								}
							}
						}
					}
				}
				lock.Unlock();
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				lock.Unlock();
			}
		}

		void ReadGpuPoolTelemetrySEH(GpuPoolTelemetry& a_out) noexcept
		{
			a_out = GpuPoolTelemetry{};
			if (!g_renderCorePtr) {
				return;
			}
			StarfieldSpinlock slMapLock{};
			__try {
				const auto* renderCore = *g_renderCorePtr;
				if (!renderCore) {
					return;
				}
				const auto* devWrap = *reinterpret_cast<const std::uint8_t* const*>(renderCore + 0x30);
				if (!devWrap) {
					return;
				}

				// 1. D3D12MA::AllocatorPimpl LOCAL committed block bytes & live suballoc bytes
				const auto* d3d12maWrap = *reinterpret_cast<const std::uint8_t* const* const*>(devWrap + 0x420);
				if (d3d12maWrap && *d3d12maWrap) {
					const auto* pimpl     = *d3d12maWrap;
					a_out.d3d12maBlockMB  = (*reinterpret_cast<const std::uint64_t*>(pimpl + 0x00)) / (1024ULL * 1024ULL);
					a_out.d3d12maAllocMB  = (*reinterpret_cast<const std::uint64_t*>(pimpl + 0x20)) / (1024ULL * 1024ULL);
					a_out.valid           = true;
				}

				// 2. RenderGraphResourcePool BlockAllocators (RenderCore+0xE0 -> *ptr -> +0x10/+0x18)
				std::uint64_t rgBytes = 0;
				const auto* rgPoolPtr = *reinterpret_cast<const std::uint8_t* const* const*>(renderCore + 0xE0);
				if (rgPoolPtr && *rgPoolPtr) {
					const auto* rgPool  = *rgPoolPtr;
					const auto* buckets = *reinterpret_cast<const std::uint8_t* const*>(rgPool + 0x10);
					const auto  bCount  = *reinterpret_cast<const std::uint64_t*>(rgPool + 0x18);
					if (buckets && bCount > 0 && bCount <= 512u) {
						for (std::uint64_t i = 0; i < bCount; ++i) {
							const auto* entry = buckets + i * 0x18u;
							if (*reinterpret_cast<const std::uint32_t*>(entry + 0x10) == 0xFFFFFFFFu) {
								continue;
							}
							const auto* wrapper = *reinterpret_cast<const std::uint8_t* const* const*>(entry + 0x08);
							if (wrapper && *wrapper) {
								const auto* holder = reinterpret_cast<const std::uint8_t* const*>(*wrapper);
								if (holder && *holder) {
									InspectBlockAllocatorSEH(*holder, a_out.rgSlabs, rgBytes);
								}
							}
						}
					}
				}
				a_out.rgMB = rgBytes / (1024ULL * 1024ULL);

				// 3. Streamline BlockAllocators (RenderCore+0x180 -> *ptr + 0x50 hash map)
				std::uint64_t slBytes = 0;
				const auto* slMgrPtr  = *reinterpret_cast<const std::uint8_t* const* const*>(renderCore + 0x180);
				if (slMgrPtr && *slMgrPtr && g_spinlockAcquire && g_wakeByAddressSingle) {
					const auto* slMap = (*slMgrPtr) + 0x50;
					slMapLock.Lock(const_cast<std::uint8_t*>(slMap + 0x38));
					const auto* entries = *reinterpret_cast<const std::uint8_t* const*>(slMap + 0x18);
					const auto  eCount  = *reinterpret_cast<const std::uint64_t*>(slMap + 0x20);
					if (entries && eCount > 0 && eCount <= 256u) {
						for (std::uint64_t i = 0; i < eCount; ++i) {
							const auto* entry = entries + i * 0x20u;
							if (*reinterpret_cast<const std::uint32_t*>(entry + 0x18) == 0xFFFFFFFFu) {
								continue;
							}
							const auto* holder = *reinterpret_cast<const std::uint8_t* const* const*>(entry + 0x10);
							if (holder && *holder) {
								InspectBlockAllocatorSEH(*holder, a_out.slSlabs, slBytes);
							}
						}
					}
					slMapLock.Unlock();
				}
				a_out.slMB = slBytes / (1024ULL * 1024ULL);

				// 4. GlobalGpuMemoryManager (devWrap+0x430 -> +0x38..+0xA0) + devWrap+0x438
				std::uint64_t gmBytes = 0;
				const auto* alloc438  = *reinterpret_cast<const std::uint8_t* const*>(devWrap + 0x438);
				if (alloc438) {
					InspectBlockAllocatorSEH(alloc438, a_out.gpuMgrSlabs, gmBytes);
				}
				const auto* gpuMgr = *reinterpret_cast<const std::uint8_t* const*>(devWrap + 0x430);
				if (gpuMgr) {
					for (std::size_t off = 0x38; off <= 0xA0; off += 8) {
						const auto* blk = *reinterpret_cast<const std::uint8_t* const*>(gpuMgr + off);
						if (blk) {
							InspectBlockAllocatorSEH(blk, a_out.gpuMgrSlabs, gmBytes);
						}
					}
				}
				a_out.gpuMgrMB = gmBytes / (1024ULL * 1024ULL);
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				slMapLock.Unlock();
			}
		}

		void DrainBlockAllocatorEmptySlabsSEH(std::uint8_t* a_alloc, void* a_devWrap) noexcept
		{
			if (!a_alloc || !a_devWrap || !g_blockReleaseEmpty) {
				return;
			}
			__try {
				const std::uint8_t  useGrace = a_alloc[0xC9];
				const std::uint8_t  grace    = useGrace ? a_alloc[0xC8] : 0u;
				const std::uint32_t reps     = std::min<std::uint32_t>(static_cast<std::uint32_t>(grace) + 1u, 40u);
				for (std::uint32_t r = 0; r < reps; ++r) {
					g_blockReleaseEmpty(a_alloc, a_devWrap);
				}
			} __except (EXCEPTION_EXECUTE_HANDLER) {
			}
		}

		void CollectBlockAllocatorHeapsSEH(
			std::uint8_t*            a_alloc,
			D3D12_RESIDENCY_PRIORITY a_priority,
			ID3D12Pageable**         a_prioHeaps,
			D3D12_RESIDENCY_PRIORITY* a_prioVals,
			std::uint32_t&           a_prioCount,
			std::uint32_t            a_prioMax) noexcept
		{
			if (!a_alloc) {
				return;
			}
			StarfieldSpinlock lock{};
			__try {
				if (*reinterpret_cast<const std::uint32_t*>(a_alloc + 0x20) != 1u) {
					return;  // Only D3D12_HEAP_TYPE_DEFAULT (LOCAL VRAM)
				}
				if (a_alloc[0xCA] != 0) {
					lock.Lock(a_alloc + 0x50);
				}
				const auto* begin = *reinterpret_cast<const std::uint8_t* const*>(a_alloc + 0x00);
				const auto* end   = *reinterpret_cast<const std::uint8_t* const*>(a_alloc + 0x08);
				if (begin && end > begin) {
					const auto count = static_cast<std::size_t>(end - begin) / 0x20u;
					if (count <= 2048u) {
						for (std::size_t i = 0; i < count; ++i) {
							const auto* slab     = begin + i * 0x20u;
							const auto* d3dAlloc = *reinterpret_cast<const std::uint8_t* const*>(slab + 0x08);
							if (!d3dAlloc) {
								continue;
							}
							const std::uint32_t kind = *reinterpret_cast<const std::uint32_t*>(d3dAlloc + 0x4C) & 3u;
							IUnknown*           raw  = nullptr;
							if (kind == 1u) {
								const auto* block = *reinterpret_cast<const std::uint8_t* const*>(d3dAlloc + 0x30);
								if (block) {
									raw = *reinterpret_cast<IUnknown* const*>(block + 0x38);
								}
							} else if (kind == 2u) {
								raw = *reinterpret_cast<IUnknown* const*>(d3dAlloc + 0x40);
							}
							if (!raw) {
								continue;
							}

							ID3D12Pageable* verified = nullptr;
							if (FAILED(raw->QueryInterface(__uuidof(ID3D12Pageable), reinterpret_cast<void**>(&verified))) || !verified) {
								continue;
							}

							// Add unique entry to priority batch (transfers COM ref if stored)
							bool dupPrio = false;
							for (std::uint32_t k = 0; k < a_prioCount; ++k) {
								if (a_prioHeaps[k] == verified) {
									if (static_cast<std::uint32_t>(a_priority) > static_cast<std::uint32_t>(a_prioVals[k])) {
										a_prioVals[k] = a_priority;
									}
									dupPrio = true;
									break;
								}
							}
							bool keptRef = false;
							if (!dupPrio && a_prioCount < a_prioMax) {
								a_prioHeaps[a_prioCount] = verified;
								a_prioVals[a_prioCount]  = a_priority;
								++a_prioCount;
								keptRef = true;
							}

							if (!keptRef) {
								verified->Release();
							}
						}
					}
				}
				lock.Unlock();
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				lock.Unlock();
			}
		}

		[[nodiscard]] bool BlockAllocatorNeedsResidencyBoostSEH(
			const std::uint8_t* a_alloc,
			std::uint32_t       a_targetPrio) noexcept
		{
			if (!a_alloc) {
				return false;
			}
			bool              needsBoost = false;
			StarfieldSpinlock lock{};
			__try {
				if (*reinterpret_cast<const std::uint32_t*>(a_alloc + 0x20) != 1u) {
					return false;  // Only D3D12_HEAP_TYPE_DEFAULT (LOCAL VRAM)
				}
				if (a_alloc[0xCA] != 0) {
					if (!g_spinlockAcquire) {
						return false;
					}
					lock.Lock(const_cast<std::uint8_t*>(a_alloc + 0x50));
				}
				const auto* begin = *reinterpret_cast<const std::uint8_t* const*>(a_alloc + 0x00);
				const auto* end   = *reinterpret_cast<const std::uint8_t* const*>(a_alloc + 0x08);
				if (begin && end > begin) {
					const auto count = static_cast<std::size_t>(end - begin) / 0x20u;
					if (count <= 2048u) {
						for (std::size_t i = 0; i < count; ++i) {
							const auto* slab     = begin + i * 0x20u;
							const auto* d3dAlloc = *reinterpret_cast<const std::uint8_t* const*>(slab + 0x08);
							if (d3dAlloc && *reinterpret_cast<const std::uint32_t*>(slab + 0x18) < a_targetPrio) {
								needsBoost = true;
								break;
							}
						}
					}
				}
				lock.Unlock();
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				lock.Unlock();
				return false;
			}
			return needsBoost;
		}

		void BoostHotSlabsResidencySEH() noexcept
		{
			if (!g_renderCorePtr || !g_blockSetResPrio) {
				return;
			}
			constexpr std::uint32_t kHighPrio = 0xA0010000u;  // D3D12_RESIDENCY_PRIORITY_HIGH
			StarfieldSpinlock slMapLock{};
			__try {
				const auto* renderCore = *g_renderCorePtr;
				if (!renderCore) {
					return;
				}
				auto* devWrap = *reinterpret_cast<std::uint8_t* const*>(renderCore + 0x30);
				if (!devWrap) {
					return;
				}

				// Elevate RenderGraph DEFAULT slabs to D3D12_RESIDENCY_PRIORITY_HIGH (0xA0010000).
				// Starfield's 0x142AE2150 checks `slab->prio <= targetPrio` (`JA` skips only strictly
				// greater), NOT `<`, so calling it when slabs are already HIGH heap-allocates two
				// vectors and fires a kernel ID3D12Device1::SetResidencyPriority syscall every 5s.
				// Pre-check slab->prio < HIGH so steady-state ticks make zero syscalls.
				const auto* rgPoolPtr = *reinterpret_cast<const std::uint8_t* const* const*>(renderCore + 0xE0);
				if (rgPoolPtr && *rgPoolPtr) {
					const auto* rgPool  = *rgPoolPtr;
					const auto* buckets = *reinterpret_cast<const std::uint8_t* const*>(rgPool + 0x10);
					const auto  bCount  = *reinterpret_cast<const std::uint64_t*>(rgPool + 0x18);
					if (buckets && bCount > 0 && bCount <= 512u) {
						for (std::uint64_t i = 0; i < bCount; ++i) {
							const auto* entry = buckets + i * 0x18u;
							if (*reinterpret_cast<const std::uint32_t*>(entry + 0x10) == 0xFFFFFFFFu) {
								continue;
							}
							const auto* wrapper = *reinterpret_cast<const std::uint8_t* const* const*>(entry + 0x08);
							if (wrapper && *wrapper) {
								const auto* holder = reinterpret_cast<std::uint8_t* const*>(*wrapper);
								if (holder && *holder && BlockAllocatorNeedsResidencyBoostSEH(*holder, kHighPrio)) {
									g_blockSetResPrio(*holder, devWrap, kHighPrio);
								}
							}
						}
					}
				}

				// Elevate Streamline DEFAULT slabs to D3D12_RESIDENCY_PRIORITY_HIGH (0xA0010000).
				// Lock order matches EndOfFrameTrim (0x1429110C0): slMapLock -> alloc+0x50.
				const auto* slMgrPtr = *reinterpret_cast<const std::uint8_t* const* const*>(renderCore + 0x180);
				if (slMgrPtr && *slMgrPtr && g_spinlockAcquire && g_wakeByAddressSingle) {
					const auto* slMap = (*slMgrPtr) + 0x50;
					slMapLock.Lock(const_cast<std::uint8_t*>(slMap + 0x38));
					const auto* entries = *reinterpret_cast<const std::uint8_t* const*>(slMap + 0x18);
					const auto  eCount  = *reinterpret_cast<const std::uint64_t*>(slMap + 0x20);
					if (entries && eCount > 0 && eCount <= 256u) {
						for (std::uint64_t i = 0; i < eCount; ++i) {
							const auto* entry = entries + i * 0x20u;
							if (*reinterpret_cast<const std::uint32_t*>(entry + 0x18) == 0xFFFFFFFFu) {
								continue;
							}
							const auto* holder = *reinterpret_cast<std::uint8_t* const* const*>(entry + 0x10);
							if (holder && *holder && BlockAllocatorNeedsResidencyBoostSEH(*holder, kHighPrio)) {
								g_blockSetResPrio(*holder, devWrap, kHighPrio);
							}
						}
					}
					slMapLock.Unlock();
				}
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				slMapLock.Unlock();
			}
		}

		// v3.2 P1: Asymmetric WDDM Residency Priority for GlobalGpuMemoryManager (gm) DEFAULT slabs.
		// RenderGraph & Streamline slabs stay HIGH (0xA0010000). Under >=85% VRAM pressure (or
		// Panic / OverBudget), cold texture/mesh slabs in devWrap+0x430 (+0x38..+0xA0) are demoted
		// to LOW (0x50000000) so Windows VidMm always pages cold textures before Render Targets or
		// DLSS/FG buffers. When pressure clears (<=76%), previously demoted LOW slabs restore to
		// NORMAL (0x78000000). Zero kernel syscalls when slabs already match the target state.
		void UpdateAsymmetricGmResidencySEH(bool a_demoteToLow, std::uint32_t& a_outChanged) noexcept
		{
			a_outChanged = 0;
			if (!g_renderCorePtr) {
				return;
			}

			constexpr std::uint32_t  kPrioLow  = static_cast<std::uint32_t>(D3D12_RESIDENCY_PRIORITY_LOW);
			constexpr std::uint32_t  kPrioNorm = static_cast<std::uint32_t>(D3D12_RESIDENCY_PRIORITY_NORMAL);
			const std::uint32_t      target    = a_demoteToLow ? kPrioLow : kPrioNorm;
			const D3D12_RESIDENCY_PRIORITY targetEnum =
				a_demoteToLow ? D3D12_RESIDENCY_PRIORITY_LOW : D3D12_RESIDENCY_PRIORITY_NORMAL;

			ID3D12Device1*           dev1      = nullptr;
			ID3D12Pageable*          heaps[512]{};
			D3D12_RESIDENCY_PRIORITY vals[512]{};
			std::uint32_t            count     = 0;

			__try {
				const auto* renderCore = *g_renderCorePtr;
				if (!renderCore) {
					return;
				}
				auto* devWrap = *reinterpret_cast<std::uint8_t* const*>(renderCore + 0x30);
				if (!devWrap) {
					return;
				}
				const auto* gpuMgr = *reinterpret_cast<const std::uint8_t* const*>(devWrap + 0x430);
				if (!gpuMgr) {
					return;
				}

				for (std::size_t off = 0x38; off <= 0xA0 && count < 512u; off += 8) {
					auto* blk = *reinterpret_cast<std::uint8_t* const*>(gpuMgr + off);
					if (!blk || *reinterpret_cast<const std::uint32_t*>(blk + 0x20) != 1u) {
						continue;  // Only D3D12_HEAP_TYPE_DEFAULT (LOCAL VRAM)
					}
					StarfieldSpinlock lock{};
					__try {
						if (blk[0xCA] != 0) {
							if (!g_spinlockAcquire) {
								continue;
							}
							lock.Lock(blk + 0x50);
						}
						auto*       begin = *reinterpret_cast<std::uint8_t**>(blk + 0x00);
						const auto* end   = *reinterpret_cast<const std::uint8_t* const*>(blk + 0x08);
						if (begin && end > begin) {
							const auto slabCount = static_cast<std::size_t>(end - begin) / 0x20u;
							if (slabCount <= 2048u) {
								for (std::size_t i = 0; i < slabCount && count < 512u; ++i) {
									auto*       slab     = begin + i * 0x20u;
									const auto* d3dAlloc = *reinterpret_cast<const std::uint8_t* const*>(slab + 0x08);
									if (!d3dAlloc) {
										continue;
									}
									auto*               prioPtr = reinterpret_cast<std::uint32_t*>(slab + 0x18);
									const std::uint32_t curPrio = *prioPtr;
									// When demoting: touch any slab != LOW.
									// When restoring: only touch slabs previously demoted to LOW
									// so healthy gameplay makes zero syscalls on vanilla slabs.
									const bool needsChange = a_demoteToLow ? (curPrio != kPrioLow) : (curPrio == kPrioLow);
									if (!needsChange) {
										continue;
									}

									const std::uint32_t kind = *reinterpret_cast<const std::uint32_t*>(d3dAlloc + 0x4C) & 3u;
									IUnknown*           raw  = nullptr;
									if (kind == 1u) {
										const auto* block = *reinterpret_cast<const std::uint8_t* const*>(d3dAlloc + 0x30);
										if (block) {
											raw = *reinterpret_cast<IUnknown* const*>(block + 0x38);
										}
									} else if (kind == 2u) {
										raw = *reinterpret_cast<IUnknown* const*>(d3dAlloc + 0x40);
									}
									if (!raw) {
										continue;
									}

									ID3D12Pageable* verified = nullptr;
									if (FAILED(raw->QueryInterface(__uuidof(ID3D12Pageable), reinterpret_cast<void**>(&verified))) || !verified) {
										continue;
									}

									bool dup = false;
									for (std::uint32_t k = 0; k < count; ++k) {
										if (heaps[k] == verified) {
											dup = true;
											break;
										}
									}
									if (!dup && count < 512u) {
										heaps[count] = verified;
										vals[count]  = targetEnum;
										++count;
										*prioPtr = target;
									} else {
										verified->Release();
										if (dup) {
											*prioPtr = target;
										}
									}
								}
							}
						}
						lock.Unlock();
					} __except (EXCEPTION_EXECUTE_HANDLER) {
						lock.Unlock();
					}
				}

				if (count > 0) {
					auto* rawDev = *reinterpret_cast<IUnknown* const*>(devWrap + 0x418);
					if (rawDev && SUCCEEDED(rawDev->QueryInterface(__uuidof(ID3D12Device1), reinterpret_cast<void**>(&dev1))) && dev1) {
						if (SUCCEEDED(dev1->SetResidencyPriority(count, heaps, vals))) {
							a_outChanged = count;
						}
					}
				}
			} __except (EXCEPTION_EXECUTE_HANDLER) {
			}

			for (std::uint32_t i = 0; i < count; ++i) {
				if (heaps[i]) {
					heaps[i]->Release();
				}
			}
			if (dev1) {
				dev1->Release();
			}
		}

		// v3.2 P1: Instant DXGI Budget Sync (hooks 0x14291D7F2 -> 0x1429D3B40 in GPUBudgetManager::Update).
		// Eliminates two native blind spots in 0x1429D3B40:
		//  1. 10 MB/frame slew-rate limit on DAT_1461FAD08 (50-60 frame lag on sudden budget drops).
		//  2. 30-allocation D3D12MA cache blind spot for external VRAM spikes (DLSS-G / Streamline / DWM).
		void __fastcall Hook_QueryGpuMemoryStats(void* a_devWrap, std::uint64_t* a_outStats) noexcept
		{
			if (!g_origQueryGpuMemStats) {
				return;
			}
			g_origQueryGpuMemStats(a_devWrap, a_outStats);

			if (!a_outStats || !g_dxgiReady.load(std::memory_order_acquire)) {
				return;
			}
			const auto sampleMs = g_dxgiSyncSampleMs.load(std::memory_order_acquire);
			const auto nowMs    = NowMs();
			if (sampleMs == 0 || nowMs < sampleMs || (nowMs - sampleMs) > 2000ULL) {
				return;
			}
			const auto sampleAgeMs = nowMs - sampleMs;
			const auto realBudget  = g_dxgiSyncLocalBudgetBytes.load(std::memory_order_relaxed);
			const auto realUsage   = g_dxgiSyncLocalUsageBytes.load(std::memory_order_relaxed);
			if (realBudget < 512ULL * 1024ULL * 1024ULL) {
				return;
			}

			constexpr std::uint64_t kSyncThresholdBytes = 64ULL * 1024ULL * 1024ULL;
			// Snap smoothed Local Budget downward immediately when real DXGI Budget drops >= 64 MB
			// (upward recovery remains smoothly damped by the engine's 10 MB/frame slew-rate).
			if (a_outStats[6] >= realBudget + kSyncThresholdBytes) {
				a_outStats[6] = realBudget;
				if (g_smoothedBudgetPtr) {
					*g_smoothedBudgetPtr = realBudget;
				}
				g_dxgiBudgetSyncDrops.fetch_add(1u, std::memory_order_relaxed);
			}
			// Surface external Local VRAM usage spikes >= 64 MB without waiting for 30 D3D12MA allocs.
			// Under nvSTFix physical clamp, require a fresh (<=150 ms) DXGI sample so transient
			// menu spikes already freed by nvSTFix never linger in a_outStats[1].
			const bool usageFreshEnough =
				!g_nvstfixPhysicalClampActive.load(std::memory_order_relaxed) || (sampleAgeMs <= 150ULL);
			if (usageFreshEnough && realUsage >= a_outStats[1] + kSyncThresholdBytes) {
				a_outStats[1] = realUsage;
				g_dxgiUsageSyncSpikes.fetch_add(1u, std::memory_order_relaxed);
			}
		}

		void ExecuteRenderThreadDeepPurgeSEH(RtPurgeStats& a_out) noexcept
		{
			a_out = RtPurgeStats{};
			if (!g_renderCorePtr || !g_flushGpuQueues) {
				return;
			}

			ReadGpuPoolTelemetrySEH(a_out.before);

			std::uint8_t*            deferredImpl = nullptr;
			std::uint8_t             prevImm      = 0;
			bool                     immModified  = false;
			StarfieldSpinlock        slMapLock{};
			ID3D12Device1*           dev1         = nullptr;
			ID3D12Pageable*          prioHeaps[512]{};
			D3D12_RESIDENCY_PRIORITY prioVals[512]{};
			std::uint32_t            prioCount    = 0;

			__try {
				const auto* renderCore = *g_renderCorePtr;
				if (!renderCore) {
					return;
				}
				auto* cmdQueueMgr   = *reinterpret_cast<void* const*>(renderCore + 0x28);
				auto* devWrap       = *reinterpret_cast<std::uint8_t* const*>(renderCore + 0x30);
				auto* deferredQueue = *reinterpret_cast<void* const*>(renderCore + 0xC0);
				auto* rgPoolPtr     = *reinterpret_cast<std::uint8_t* const* const*>(renderCore + 0xE0);
				auto* slMgrPtr      = *reinterpret_cast<std::uint8_t* const* const*>(renderCore + 0x180);
				if (!cmdQueueMgr || !devWrap) {
					return;
				}

				// Step 1: Synchronously wait for Graphics + Compute + Copy GPU queues to go 100% idle.
				g_flushGpuQueues(cmdQueueMgr, 0x7u);

				// Step 2: Drain all pending 3-frame DeferredReleaseQueue items (evicted textures + torn-down FG/upscaler buffers).
				if (deferredQueue && g_deferredReleaseProcess) {
					g_deferredReleaseProcess(deferredQueue);
				}

				// Step 3: InvalidateRenderGraphs + RenderGraphResourcePool::PurgeAll in synchronous immediate-destroy
				// mode (DeferredReleaseQueueImpl+0x1C4 = 1) so 100% of cached/WDDM-demoted RenderGraph textures,
				// buffers, RTVs, and DSVs release back to their BlockAllocators BEFORE the next frame renders.
				if (rgPoolPtr && *rgPoolPtr && g_invalidateRenderGraphs && g_rgPoolPurgeAll) {
					if (deferredQueue) {
						deferredImpl = *reinterpret_cast<std::uint8_t**>(deferredQueue);
						if (deferredImpl) {
							prevImm             = deferredImpl[0x1C4];
							deferredImpl[0x1C4] = 1;
							immModified         = true;
						}
					}
					g_invalidateRenderGraphs();
					g_rgPoolPurgeAll(const_cast<std::uint8_t*>(*rgPoolPtr));
					if (immModified && deferredImpl) {
						deferredImpl[0x1C4] = prevImm;
						immModified         = false;
					}
					a_out.rgPurged = true;
				}

				// Step 4: Zero-grace empty-slab destruction across ALL 4 GPU pool subsystems so empty
				// 16/64/128 MB ID3D12Heap slabs are Release()d immediately instead of reused while demoted.
				if (rgPoolPtr && *rgPoolPtr) {
					const auto* rgPool  = *rgPoolPtr;
					const auto* buckets = *reinterpret_cast<const std::uint8_t* const*>(rgPool + 0x10);
					const auto  bCount  = *reinterpret_cast<const std::uint64_t*>(rgPool + 0x18);
					if (buckets && bCount > 0 && bCount <= 512u) {
						for (std::uint64_t i = 0; i < bCount; ++i) {
							const auto* entry = buckets + i * 0x18u;
							if (*reinterpret_cast<const std::uint32_t*>(entry + 0x10) == 0xFFFFFFFFu) {
								continue;
							}
							const auto* wrapper = *reinterpret_cast<const std::uint8_t* const* const*>(entry + 0x08);
							if (wrapper && *wrapper) {
								auto* holder = reinterpret_cast<std::uint8_t* const*>(*wrapper);
								if (holder && *holder) {
									++a_out.rgAllocators;
									DrainBlockAllocatorEmptySlabsSEH(*holder, devWrap);
									CollectBlockAllocatorHeapsSEH(
										*holder,
										D3D12_RESIDENCY_PRIORITY_HIGH,
										prioHeaps,
										prioVals,
										prioCount,
										512u);
								}
							}
						}
					}
				}

				if (slMgrPtr && *slMgrPtr && g_spinlockAcquire && g_wakeByAddressSingle) {
					const auto* slMap = (*slMgrPtr) + 0x50;
					slMapLock.Lock(const_cast<std::uint8_t*>(slMap + 0x38));
					const auto* entries = *reinterpret_cast<const std::uint8_t* const*>(slMap + 0x18);
					const auto  eCount  = *reinterpret_cast<const std::uint64_t*>(slMap + 0x20);
					if (entries && eCount > 0 && eCount <= 256u) {
						for (std::uint64_t i = 0; i < eCount; ++i) {
							const auto* entry = entries + i * 0x20u;
							if (*reinterpret_cast<const std::uint32_t*>(entry + 0x18) == 0xFFFFFFFFu) {
								continue;
							}
							const auto* holder = *reinterpret_cast<std::uint8_t* const* const*>(entry + 0x10);
							if (holder && *holder) {
								++a_out.slAllocators;
								DrainBlockAllocatorEmptySlabsSEH(*holder, devWrap);
								CollectBlockAllocatorHeapsSEH(
									*holder,
									D3D12_RESIDENCY_PRIORITY_HIGH,
									prioHeaps,
									prioVals,
									prioCount,
									512u);
							}
						}
					}
					slMapLock.Unlock();
				}

				auto* alloc438 = *reinterpret_cast<std::uint8_t* const*>(devWrap + 0x438);
				if (alloc438) {
					++a_out.gpuMgrAllocators;
					DrainBlockAllocatorEmptySlabsSEH(alloc438, devWrap);
					CollectBlockAllocatorHeapsSEH(
						alloc438,
						D3D12_RESIDENCY_PRIORITY_HIGH,
						prioHeaps,
						prioVals,
						prioCount,
						512u);
				}

				const auto* gpuMgr = *reinterpret_cast<const std::uint8_t* const*>(devWrap + 0x430);
				if (gpuMgr) {
					for (std::size_t off = 0x38; off <= 0xA0; off += 8) {
						auto* blk = *reinterpret_cast<std::uint8_t* const*>(gpuMgr + off);
						if (blk) {
							++a_out.gpuMgrAllocators;
							DrainBlockAllocatorEmptySlabsSEH(blk, devWrap);
							CollectBlockAllocatorHeapsSEH(
								blk,
								g_demoteColdTexturesToLow.load(std::memory_order_acquire)
									? D3D12_RESIDENCY_PRIORITY_LOW
									: D3D12_RESIDENCY_PRIORITY_NORMAL,
								prioHeaps,
								prioVals,
								prioCount,
								512u);
						}
					}
				}

				// Step 5: Priority hints only. STQC cannot guarantee re-residency of engine-owned heaps.
				auto* rawDev = *reinterpret_cast<IUnknown* const*>(devWrap + 0x418);
				if (rawDev && SUCCEEDED(rawDev->QueryInterface(__uuidof(ID3D12Device1), reinterpret_cast<void**>(&dev1))) && dev1) {
					if (prioCount > 0) {
						if (SUCCEEDED(dev1->SetResidencyPriority(prioCount, prioHeaps, prioVals))) {
							a_out.prioRaisedHeaps = prioCount;
						}
					}
				}

				a_out.ok = true;
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				if (immModified && deferredImpl) {
					deferredImpl[0x1C4] = prevImm;
				}
				slMapLock.Unlock();
			}

			for (std::uint32_t i = 0; i < prioCount; ++i) {
				if (prioHeaps[i]) {
					prioHeaps[i]->Release();
				}
			}
			if (dev1) {
				dev1->Release();
			}

			ReadGpuPoolTelemetrySEH(a_out.after);
		}

		struct ProcessRamMB
		{
			std::uint64_t workingSetMB{ 0 };
			std::uint64_t privateMB{ 0 };
		};

		[[nodiscard]] ProcessRamMB QueryProcessRamMB() noexcept
		{
			ProcessRamMB out{};
			PROCESS_MEMORY_COUNTERS_EX pmc{};
			pmc.cb = sizeof(pmc);
			if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
				out.workingSetMB = pmc.WorkingSetSize / (1024ULL * 1024ULL);
				out.privateMB    = pmc.PrivateUsage / (1024ULL * 1024ULL);
			}
			return out;
		}

		// Fixes Bethesda's Streamline teardown leak in SetDLSSFrameGenerationLoaded (0x142A2ED80)
		// and SetDLSSLoaded (0x1429883F0): both call 0x142A6EE90 and then IMMEDIATELY call
		// slSetFeatureLoaded(1000/0, 0). With DeferredReleaseQueueImpl+0x1C4 == 0, 0x142A6EE90
		// defers slFreeResources for 3 frames — after the feature is already unloaded — leaking
		// ~384 MB of Streamline slabs on every toggle/purge. Flushing GPU queues and setting +0x1C4=1
		// runs slFreeResources synchronously right before slSetFeatureLoaded unloads the feature.
		void __fastcall Hook_ReleaseStreamlineViewport(void* a_viewportData) noexcept
		{
			if (!g_origReleaseSlViewport) {
				return;
			}
			// v3.3.7: When nvSTFix's Streamline shim is active, delegate Streamline viewport
			// teardown cleanly to nvSTFix (which blocks slSetFeatureLoaded(false), eagerly frees
			// superseded DLSS-G viewports, and deduplicates deferred slFreeResources) without
			// injecting a redundant synchronous FlushQueues(0x7) stall or mutating +0x1C4.
			if (g_nvstfixShimActive.load(std::memory_order_acquire)) {
				g_origReleaseSlViewport(a_viewportData);
				return;
			}
			std::uint8_t* deferredImpl = nullptr;
			std::uint8_t  prevImm      = 0;
			bool          immModified  = false;
			__try {
				if (g_renderCorePtr && *g_renderCorePtr) {
					const auto* renderCore    = *g_renderCorePtr;
					auto*       cmdQueueMgr   = *reinterpret_cast<void* const*>(renderCore + 0x28);
					auto*       deferredQueue = *reinterpret_cast<void* const*>(renderCore + 0xC0);
					if (cmdQueueMgr && g_flushGpuQueues) {
						g_flushGpuQueues(cmdQueueMgr, 0x7u);
					}
					if (deferredQueue) {
						if (g_deferredReleaseProcess) {
							g_deferredReleaseProcess(deferredQueue);
						}
						deferredImpl = *reinterpret_cast<std::uint8_t**>(deferredQueue);
						if (deferredImpl) {
							prevImm             = deferredImpl[0x1C4];
							deferredImpl[0x1C4] = 1;
							immModified         = true;
						}
					}
				}
				g_origReleaseSlViewport(a_viewportData);
				if (immModified && deferredImpl) {
					deferredImpl[0x1C4] = prevImm;
					immModified         = false;
					g_slSyncFreeCount.fetch_add(1u, std::memory_order_relaxed);
				}
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				if (immModified && deferredImpl) {
					deferredImpl[0x1C4] = prevImm;
				}
			}
		}

		[[nodiscard]] bool IsRenderThreadPurgePending() noexcept
		{
			return g_rtPurgeReqSeq.load(std::memory_order_acquire) !=
			       g_rtPurgeDoneSeq.load(std::memory_order_acquire);
		}

		void RequestRenderThreadDeepPurge(const char* a_label, std::uint64_t a_now) noexcept
		{
			g_rtPurgeLabel       = a_label;
			g_purgeRtWaitStartMs = a_now;
			g_rtPurgeReqSeq.fetch_add(1u, std::memory_order_release);
		}

		void Hook_EndOfFrameTrim(void* a_ctx)
		{
			if (g_origEndOfFrameTrim) {
				g_origEndOfFrameTrim(a_ctx);
			}

			const auto reqSeq  = g_rtPurgeReqSeq.load(std::memory_order_acquire);
			const auto doneSeq = g_rtPurgeDoneSeq.load(std::memory_order_relaxed);
			if (reqSeq != doneSeq) {
				// Defer rather than waiting for a tick which may itself need the render thread.
				std::unique_lock gate{ g_streamerGate, std::try_to_lock };
				if (!gate.owns_lock() ||
				    reqSeq != g_rtPurgeReqSeq.load(std::memory_order_acquire) ||
				    reqSeq == g_rtPurgeDoneSeq.load(std::memory_order_acquire)) {
					return;
				}
				const auto label = g_rtPurgeLabel.load(std::memory_order_acquire);
				const auto vramBefore = QueryDxgiVram();
				RtPurgeStats stats{};
				ExecuteRenderThreadDeepPurgeSEH(stats);
				PublishPoolSnapshot(stats.after);
				g_rtPurgeDoneSeq.store(reqSeq, std::memory_order_release);
				gate.unlock();
				const auto vramAfter = QueryDxgiVram();

				REX::INFO(
					"STQC: [RT-PURGE {}] ok={} rgPurged={} | Local {}->{} MB (Budget {} MB, {}%) | Shared {}->{} MB | d3d12ma {}/{} -> {}/{} MB | rgSlabs {}({}MB)->{}({}MB) slSlabs {}({}MB)->{}({}MB) gmSlabs {}({}MB)->{}({}MB) | prioUp={}",
					label,
					stats.ok,
					stats.rgPurged,
					vramBefore.localUsageMB,
					vramAfter.localUsageMB,
					vramAfter.localBudgetMB,
					vramAfter.localPct,
					vramBefore.nonLocalUsageMB,
					vramAfter.nonLocalUsageMB,
					stats.before.d3d12maBlockMB,
					stats.before.d3d12maAllocMB,
					stats.after.d3d12maBlockMB,
					stats.after.d3d12maAllocMB,
					stats.before.rgSlabs,
					stats.before.rgMB,
					stats.after.rgSlabs,
					stats.after.rgMB,
					stats.before.slSlabs,
					stats.before.slMB,
					stats.after.slSlabs,
					stats.after.slMB,
					stats.before.gpuMgrSlabs,
					stats.before.gpuMgrMB,
					stats.after.gpuMgrSlabs,
					stats.after.gpuMgrMB,
					stats.prioRaisedHeaps);
				return;
			}

			// Proactive WDDM residency protection: every 5s during gameplay (or immediately on
			// pressure transitions), keep RenderGraph & Streamline slabs HIGH and apply asymmetric
			// LOW/NORMAL priority to cold GlobalGpuMemoryManager texture/mesh slabs.
			// When nvSTFix is actively managing D3D12 residency (RT/DS/SL HIGH + textures MINIMUM
			// at creation time), STQC yields both gm slab demotion and hot-slab periodic scans to
			// nvSTFix (eliminating slMapLock spinlock contention on the render thread every 5s).
			if (!g_isLoadingMenuOpen.load(std::memory_order_acquire) &&
			    !g_isMainMenuOpen.load(std::memory_order_acquire) &&
			    g_maxSeenHandle.load(std::memory_order_relaxed) >= 128u) {
				const auto now            = NowMs();
				const auto last           = g_lastProactivePrioBoostMs.load(std::memory_order_relaxed);
				const bool nvstHandlesHot = g_nvstfixResPrioActive.load(std::memory_order_acquire);
				const bool nvstHandlesGm  = g_nvstfixDemoteTexActive.load(std::memory_order_acquire);
				const bool wantDemote     = g_demoteColdTexturesToLow.load(std::memory_order_acquire);
				const bool stateFlip      = !nvstHandlesGm && (wantDemote != g_lastAppliedGmDemote.load(std::memory_order_relaxed));
				const bool periodic       = (last == 0 || (now - last) >= 5000ULL);
				if (stateFlip || periodic) {
					if (periodic) {
						g_lastProactivePrioBoostMs.store(now, std::memory_order_relaxed);
						if (!nvstHandlesHot) {
							BoostHotSlabsResidencySEH();
						}
					}
					if (!nvstHandlesGm) {
						std::uint32_t gmChanged = 0;
						UpdateAsymmetricGmResidencySEH(wantDemote, gmChanged);
						g_lastAppliedGmDemote.store(wantDemote, std::memory_order_relaxed);
						if (gmChanged > 0) {
							g_gmResidencyChanges.fetch_add(1u, std::memory_order_relaxed);
							if (stateFlip && g_vramWatchdogDebugLog.load(std::memory_order_relaxed)) {
								REX::DEBUG(
									"STQC: Asymmetric WDDM residency -> gm={} ({} slabs updated).",
									wantDemote ? "LOW" : "NORMAL",
									gmChanged);
							}
						}
					}
					static std::uint64_t lastSample = 0;
					if (periodic && g_vramWatchdogDebugLog.load(std::memory_order_relaxed) &&
					    (lastSample == 0 || now - lastSample >= 30000ULL)) {
						GpuPoolTelemetry sample{};
						ReadGpuPoolTelemetrySEH(sample);
						PublishPoolSnapshot(sample);
						lastSample = now;
					}
				}
			}
		}

		// Lock-free atomic self-heal for Starfield.exe's unsigned underflow / corruption bug in
		// g_pendingEvictionBytes (0x145FC2D20), which CheckBudget::Tick (0x142A47D25) compares using
		// UNSIGNED `jbe` — if it ever underflows (<0) or wraps huge (>4 GB), budgetState==3 skips
		// DegradeTextures permanently until restart.
		void HealCorruptPendingEvictFast(std::uint64_t a_now) noexcept
		{
			if (!g_pendingEvictPtr) {
				return;
			}
			const auto raw = _InterlockedCompareExchange64(g_pendingEvictPtr, 0, 0);
			constexpr std::int64_t kMaxSanePendingBytes = 4LL * 1024LL * 1024LL * 1024LL;  // 4 GB
			if (raw < 0 || raw > kMaxSanePendingBytes) {
				if (_InterlockedCompareExchange64(g_pendingEvictPtr, 0, raw) == raw) {
					const auto count = g_pendingEvictHeals.fetch_add(1, std::memory_order_relaxed) + 1;
					const auto prev  = g_lastPendingHealLogMs.load(std::memory_order_relaxed);
					if (prev == 0 || (a_now - prev) >= 3000ULL) {
						g_lastPendingHealLogMs.store(a_now, std::memory_order_relaxed);
						REX::WARN(
							"STQC: [EvictionGuard] Healed corrupt engine pendingEvictBytes (raw=0x{:016X}, {} MB -> 0 MB | heals={}) — prevented permanent budgetState=3 VRAM eviction lockup.",
							static_cast<std::uint64_t>(raw),
							raw / (1024LL * 1024LL),
							count);
					}
				}
			}
		}

		// v3.1.1: Writes a Display INI setting AND invokes Starfield's real OnDisplaySettingChanged
		// callback (0x14083CF60) atomically on Starfield's Main Thread via SFSE::TaskInterface.
		// Required because Starfield's per-frame loop never re-reads uiFrameGenerationTech:Display
		// directly — only 0x14083CF60 updates view->frameGenTech, triggers Streamline DLSS-G swapchain
		// teardown/recreate (0x142A2ED80), resets upscaler history (0x142988070), and invalidates RenderGraphs.
		template <class T>
		bool WriteDisplaySettingAndNotify(std::string_view a_key, T a_value) noexcept
		{
			auto* s = FindEngineSetting(a_key);
			if (!s || !s->Is<T>()) {
				return false;
			}
			const auto fn = g_onDisplaySettingChanged;
			if (fn) {
				if (const auto* tasks = SFSE::GetTaskInterface()) {
					g_purgePendingMainTasks.fetch_add(1, std::memory_order_acq_rel);
					tasks->AddTask([s, a_value, fn]() {
						s->SetValue(a_value);
						fn(s);
						g_purgePendingMainTasks.fetch_sub(1, std::memory_order_acq_rel);
					});
					return true;
				}
			}
			return s->SetValue(a_value);
		}

		void RestoreWatchdogIgnoreBudgetIfNeeded() noexcept
		{
			if (g_purgeActive.load(std::memory_order_acquire)) {
				return;
			}
			if (g_watchdogSuspendedIgnoreBudget.exchange(false, std::memory_order_acq_rel)) {
				WriteEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, true);
			}
		}

		// GPUBudgetManager::Update (0x14291D6E0) overwrites uiMinimumFreeBudget:Textures every
		// frame with 128/64/32 MB whenever bEnableMemoryPosturing:LOD != 0, silently defeating
		// STQC's VRAM policies and Emergency Purge freeBudget overrides.
		void DisableMemoryPosturingLocked(std::string_view a_context) noexcept
		{
			constexpr auto key = "bEnableMemoryPosturing:LOD"sv;
			if (ReadEngineSettingHook<bool>(key, false) && WriteEngineSettingHook<bool>(key, false)) {
				g_restoreMemoryPosturing = true;
				REX::WARN(
					"STQC: Disabled bEnableMemoryPosturing:LOD (was 1, {}) to prevent Starfield from overwriting uiMinimumFreeBudget:Textures every frame.",
					a_context);
			}
		}

		void __fastcall Hook_SwapModeRebalance(void* a_self, void* a_lodState)
		{
			const auto relief = g_panicBoost.load(std::memory_order_relaxed) +
			                    g_purgeBoost.load(std::memory_order_relaxed);

			// Only suppress Swap-Mode Rebalance while Watchdog panic or Emergency Purge is actively
			// evacuating VRAM. During normal Swap Mode (engState=2), 0x142A48FE0 runs with our
			// SmartCap-aware Spot 1 & Spot 2 hooks so close-up kiosks/consoles/flags upgrade freely
			// without ever promoting capped 4K textures above their SmartCap floor.
			if (relief > 0) {
				g_swapRebalanceBlocked.fetch_add(1u, std::memory_order_relaxed);
				return;
			}

			if (g_origSwapModeRebalance) {
				g_origSwapModeRebalance(a_self, a_lodState);
			}
		}

		// -------------------------------------------------------------------------
		// v3.0.0NV Adjustment 1: Passive DLSS / NVIDIA Override Runtime Detector
		// Resolves the Unicode version APIs dynamically. CommonLib still imports
		// the ANSI version APIs independently. Inspects loaded
		// modules for nvngx_dlss.dll, ProgramData\NVIDIA\NGX\models\dlss\*.bin,
		// and sl.dlss.dll / sl.interposer.dll.
		// -------------------------------------------------------------------------
		bool ReadModuleFileVersionDynamic(
			const wchar_t* a_path,
			std::uint32_t& a_outMajor,
			std::uint32_t& a_outMinor,
			std::uint32_t& a_outPatch) noexcept
		{
			a_outMajor = 0;
			a_outMinor = 0;
			a_outPatch = 0;
			const ModuleVersion version{ a_path };
			const auto* ffi = version.FixedInfo();
			if (!ffi) {
				return false;
			}

			a_outMajor = HIWORD(ffi->dwFileVersionMS);
			a_outMinor = LOWORD(ffi->dwFileVersionMS);
			a_outPatch = HIWORD(ffi->dwFileVersionLS);
			return true;
		}

		[[nodiscard]] std::wstring ToLowerWide(const wchar_t* a_ws)
		{
			std::wstring out;
			if (!a_ws) {
				return out;
			}
			for (const wchar_t* p = a_ws; *p != L'\0'; ++p) {
				wchar_t c = *p;
				if (c >= L'A' && c <= L'Z') {
					c = static_cast<wchar_t>(c + (L'a' - L'A'));
				}
				out.push_back(c);
			}
			return out;
		}

		NvSTFixRuntimeInfo RefreshNvSTFixInteropImpl(bool a_logDetails) noexcept
		{
			NvSTFixRuntimeInfo info{};

			// Probe nvSTFix.dll & export pointer once; subsequent ticks stay 100% lock-free / zero-Win32.
			if (!g_nvstfixModuleProbed.load(std::memory_order_acquire)) {
				HMODULE nvstMod = GetModuleHandleW(L"nvSTFix.dll");
				if (nvstMod) {
					g_nvstfixModuleFound.store(true, std::memory_order_release);
					const auto fn = reinterpret_cast<PFN_nvSTFix_GetInteropInfo>(
						GetProcAddress(nvstMod, "nvSTFix_GetInteropInfo"));
					g_nvstfixGetInteropFn.store(fn, std::memory_order_release);
				}
				g_nvstfixModuleProbed.store(true, std::memory_order_release);
			}

			info.detected = g_nvstfixModuleFound.load(std::memory_order_acquire);
			if (const auto getInterop = g_nvstfixGetInteropFn.load(std::memory_order_acquire)) {
				NvSTFixInteropAbiV2 abi{};
				abi.structSize = sizeof(abi);
				if (getInterop(&abi) && abi.apiVersion >= 1u) {
					info.interopAvailable     = true;
					info.apiVersion           = abi.apiVersion;
					info.physicalClampActive  = (abi.physicalClampActive != 0u);
					info.residencyPrioActive  = (abi.residencyPrioActive != 0u);
					info.demoteTexturesActive = (abi.demoteTexturesActive != 0u);
					info.physicalReserveMiB   = abi.physicalReserveMiB;

					if (abi.apiVersion >= 2u && abi.structSize >= sizeof(NvSTFixInteropAbiV2)) {
						info.shimActive            = (abi.shimActive != 0u);
						info.streamline214Active   = (abi.streamline214Active != 0u);
						info.dlssgActive           = (abi.dlssgActive != 0u);
						info.dlssgRetainActive     = (abi.dlssgRetainActive != 0u);
						info.uiRecompositionActive = (abi.uiRecompositionActive != 0u);
						info.nvmlTelemetryValid    = (abi.nvmlTelemetryValid != 0u);
						info.physUsedMiB           = abi.physUsedMiB;
						info.physTotalMiB          = abi.physTotalMiB;
						info.physFreeMiB           = abi.physFreeMiB;
						info.demotedMiB            = abi.demotedMiB;
						info.effectiveBudgetMiB    = abi.effectiveBudgetMiB;
						info.effectiveOtherMiB     = abi.effectiveOtherMiB;
					} else {
						// API v1 fallback (nvSTFix v0.4.6..v0.5.3): infer active NVIDIA shim from
						// active hooks so inert non-NVIDIA installs keep STQC in standalone mode.
						info.shimActive        = info.physicalClampActive || info.residencyPrioActive;
						info.dlssgRetainActive = info.shimActive;
					}
				}
			}

			{
				std::scoped_lock lock{ g_nvstfixInfoMutex };
				g_cachedNvSTFixInfo = info;
			}
			g_nvstfixPhysicalClampActive.store(info.physicalClampActive, std::memory_order_release);
			g_nvstfixResPrioActive.store(info.residencyPrioActive, std::memory_order_release);
			g_nvstfixDemoteTexActive.store(info.demoteTexturesActive, std::memory_order_release);
			g_nvstfixShimActive.store(info.shimActive, std::memory_order_release);
			g_nvstfixStreamline214Active.store(info.streamline214Active, std::memory_order_release);
			g_nvstfixDlssgRetainActive.store(info.dlssgRetainActive, std::memory_order_release);
			g_nvstfixUiRecompActive.store(info.uiRecompositionActive, std::memory_order_release);

			if (a_logDetails && info.detected && !g_nvstfixInitialLogEmitted.exchange(true, std::memory_order_acq_rel)) {
				if (info.interopAvailable) {
					REX::INFO(
						"STQC: nvSTFix.dll native interop v{} active (shim={}, sl214={}, dlssgRetain={}, uiRecomp={}, physicalClamp={}, reserve={} MiB, residencyPrio={}, demoteTex={}) — "
						"coordinating VRAM margins, Watchdog ramp, MenuDecay, KeepUpscaler, FG Damper, and WDDM residency.",
						info.apiVersion,
						info.shimActive,
						info.streamline214Active,
						info.dlssgRetainActive,
						info.uiRecompositionActive,
						info.physicalClampActive,
						info.physicalReserveMiB,
						info.residencyPrioActive,
						info.demoteTexturesActive);
				} else {
					REX::WARN(
						"STQC: Legacy nvSTFix.dll detected without nvSTFix_GetInteropInfo export — update nvSTFix to v0.4.6+ (v0.5.4+ recommended) for full automatic interop.");
				}
			}
			return info;
		}

		DlssRuntimeInfo RefreshDlssRuntimeInfoImpl(bool a_logDetails) noexcept
		{
			DlssRuntimeInfo info{};
			info.upscalingTech      = ReadEngineSettingHook<std::uint32_t>("uiUpscalingTechnique:Display"sv, 0u);
			info.frameGenTech       = ReadEngineSettingHook<std::uint32_t>("uiFrameGenerationTech:Display"sv, 0u);
			info.dlssActive         = (info.upscalingTech == 4u);
			info.dlssFrameGenActive = (info.frameGenTech == 1u);
			info.fsr3FrameGenActive = (info.frameGenTech == 2u);
			info.anyFrameGenActive  = (info.frameGenTech == 1u || info.frameGenTech == 2u);

			std::string optiModule;
			std::string dlssSourcePath;
			bool        haveOverrideVersion = false;
			bool        haveSlDlssVersion   = false;
			bool        haveDlssgOverride   = false;

			const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
			if (snap != INVALID_HANDLE_VALUE) {
				MODULEENTRY32W me{};
				me.dwSize = sizeof(me);
				if (Module32FirstW(snap, &me)) {
					do {
						const auto modName = ToLowerWide(me.szModule);
						const auto exePath = ToLowerWide(me.szExePath);

						// 1. Streamline version (prefer sl.dlss.dll, fallback sl.interposer.dll)
						if (modName == L"sl.dlss.dll" || (!haveSlDlssVersion && modName == L"sl.interposer.dll")) {
							std::uint32_t maj = 0, min = 0, pat = 0;
							if (ReadModuleFileVersionDynamic(me.szExePath, maj, min, pat)) {
								info.slMajor = maj;
								info.slMinor = min;
								info.slPatch = pat;
								if (modName == L"sl.dlss.dll") {
									haveSlDlssVersion = true;
								}
							}
						}

						// 2. DLSS Super Resolution runtime binary:
						//    - Standard/swapped nvngx_dlss.dll
						//    - NVIDIA App / Driver OTA override in ProgramData\NVIDIA\NGX\models\dlss\...\*.bin
						//    Explicitly exclude dlssd (Ray Reconstruction) and dlssg (Frame Generation).
						const bool isNotRrOrFg =
							(modName.find(L"dlssg") == std::wstring::npos) &&
							(modName.find(L"dlssd") == std::wstring::npos) &&
							(exePath.find(L"\\dlssg\\") == std::wstring::npos) &&
							(exePath.find(L"\\dlssd\\") == std::wstring::npos);
						const bool isNgxOverridePath =
							isNotRrOrFg &&
							((exePath.find(L"\\nvidia\\ngx\\models\\dlss\\") != std::wstring::npos) ||
							 (exePath.find(L"\\programdata\\nvidia\\ngx\\") != std::wstring::npos &&
							  exePath.find(L"dlss") != std::wstring::npos));
						const bool isLocalDlssDll = (modName == L"nvngx_dlss.dll");

						if (isNgxOverridePath || isLocalDlssDll) {
							info.dlssModuleLoaded = true;
							std::uint32_t maj = 0, min = 0, pat = 0;
							const bool    gotVer = ReadModuleFileVersionDynamic(me.szExePath, maj, min, pat);

							if (isNgxOverridePath) {
								info.driverOverrideActive = true;
								if (gotVer && (!haveOverrideVersion || maj >= info.dlssMajor)) {
									info.dlssMajor      = maj;
									info.dlssMinor      = min;
									info.dlssPatch      = pat;
									haveOverrideVersion = true;
									dlssSourcePath      = WideToAscii(me.szExePath);
								} else if (dlssSourcePath.empty()) {
									dlssSourcePath = WideToAscii(me.szExePath);
								}
							} else if (!haveOverrideVersion) {
								if (gotVer) {
									info.dlssMajor = maj;
									info.dlssMinor = min;
									info.dlssPatch = pat;
								}
								dlssSourcePath = WideToAscii(me.szExePath);
							}
						}
						// 3. DLSS Frame Generation runtime binary (nvngx_dlssg.dll / NGX models\dlssg\ override)
						const bool isDlssgNgxOverride =
							(exePath.find(L"\\nvidia\\ngx\\models\\dlssg\\") != std::wstring::npos);
						const bool isLocalDlssgDll = (modName == L"nvngx_dlssg.dll");
						if (isDlssgNgxOverride || isLocalDlssgDll) {
							std::uint32_t maj = 0, min = 0, pat = 0;
							const bool    gotVer = ReadModuleFileVersionDynamic(me.szExePath, maj, min, pat);
							if (isDlssgNgxOverride) {
								info.dlssgDriverOverrideActive = true;
								if (gotVer && (!haveDlssgOverride || maj >= info.dlssgMajor)) {
									info.dlssgMajor   = maj;
									info.dlssgMinor   = min;
									info.dlssgPatch   = pat;
									haveDlssgOverride = true;
								}
							} else if (!haveDlssgOverride && gotVer) {
								info.dlssgMajor = maj;
								info.dlssgMinor = min;
								info.dlssgPatch = pat;
							}
						}
						// 4. Intel XeSS runtime binary (libxess.dll)
						if (modName == L"libxess.dll") {
							info.xessModuleLoaded = true;
							std::uint32_t maj = 0, min = 0, pat = 0;
							if (ReadModuleFileVersionDynamic(me.szExePath, maj, min, pat)) {
								info.xessMajor = maj;
								info.xessMinor = min;
								info.xessPatch = pat;
							}
						}
						// 5. Only loaded modules count; an INI can outlive the installation.
						if (!info.optiScalerDetected && ModuleVersion::IsOptiScaler(modName, me.szExePath)) {
							info.optiScalerDetected = true;
							optiModule = WideToAscii(me.szModule);
						}
					} while (Module32NextW(snap, &me));
				}
				CloseHandle(snap);
			}

			info.isDlss4Transformer = (info.dlssMajor >= 310u);
			info.isLegacyStreamline = (info.slMajor > 0u) && (info.slMajor < 2u || (info.slMajor == 2u && info.slMinor <= 2u));

			bool stateChanged = false;
			{
				std::scoped_lock lock{ g_dlssInfoMutex };
				stateChanged =
					(g_cachedDlssInfo.upscalingTech != info.upscalingTech) ||
					(g_cachedDlssInfo.frameGenTech != info.frameGenTech) ||
					(g_cachedDlssInfo.dlssModuleLoaded != info.dlssModuleLoaded) ||
					(g_cachedDlssInfo.driverOverrideActive != info.driverOverrideActive) ||
					(g_cachedDlssInfo.optiScalerDetected != info.optiScalerDetected) ||
					(g_cachedDlssInfo.xessModuleLoaded != info.xessModuleLoaded) ||
					(g_cachedDlssInfo.dlssMajor != info.dlssMajor) ||
					(g_cachedDlssInfo.dlssMinor != info.dlssMinor) ||
					(g_cachedDlssInfo.dlssgMajor != info.dlssgMajor) ||
					(g_cachedDlssInfo.slMajor != info.slMajor) ||
					(g_cachedDlssInfo.slMinor != info.slMinor) ||
					(g_cachedDlssInfo.xessMajor != info.xessMajor) ||
					(g_cachedDlssInfo.xessMinor != info.xessMinor);
				g_cachedDlssInfo = info;
			}
			g_dlssFgActiveCached.store(info.anyFrameGenActive, std::memory_order_release);
			g_fsr3FgActiveCached.store(info.fsr3FrameGenActive, std::memory_order_release);
			g_streamlineModernDetected.store(
				info.slMajor > 2u || (info.slMajor == 2u && info.slMinor > 2u),
				std::memory_order_release);
			g_lastDlssRefreshMs.store(NowMs(), std::memory_order_relaxed);

			if (a_logDetails || stateChanged || !g_dlssInitialLogEmitted.exchange(true, std::memory_order_acq_rel)) {
				const char* sourceTag =
					info.driverOverrideActive ? "NVIDIA DRIVER OVERRIDE" :
					info.isDlss4Transformer   ? "DLSS4 SWAPPED DLL" :
					info.dlssModuleLoaded     ? "LOCAL DLL" : "NOT LOADED YET";
				const char* mismatchTag =
					(info.dlssActive && (info.driverOverrideActive || info.isDlss4Transformer) && info.isLegacyStreamline)
						? " [LEGACY SL2.2 + DLSS4/OVERRIDE MISMATCH]"
						: "";
				const auto optiTag = info.optiScalerDetected ? " | optiscaler=true (" + optiModule + ")" : std::string{};
				const char* fgName  =
					info.dlssFrameGenActive ? "DLSS-G" :
					info.fsr3FrameGenActive ? "FSR3-FG" : "Off";
				const std::string dlssgTag =
					(info.dlssgMajor > 0u)
						? std::format(" | nvngx_dlssg={}.{}.{} ({})",
							  info.dlssgMajor,
							  info.dlssgMinor,
							  info.dlssgPatch,
							  info.dlssgDriverOverrideActive ? "NVIDIA DRIVER OVERRIDE" : "LOCAL DLL")
						: std::string{};
				const std::string xessTag =
					(info.xessModuleLoaded && (info.upscalingTech == 32u || info.xessMajor > 0u))
						? std::format(" | libxess={}.{}.{}{}",
							  info.xessMajor,
							  info.xessMinor,
							  info.xessPatch,
							  (info.upscalingTech == 32u && info.xessMajor == 1u && info.xessMinor <= 2u)
							      ? " [LEGACY XeSS 1.2]"
							      : "")
						: std::string{};
				REX::INFO(
					"STQC v{}: [Upscaler] tech={}[{}] (dlss={}, fg={}[{}]){} | nvngx_dlss={}.{}.{} ({}){}{} | streamline={}.{}.{}{}{}",
					Version::DISPLAY,
					info.upscalingTech,
					info.UpscalerName(),
					info.dlssActive,
					info.anyFrameGenActive,
					fgName,
					optiTag,
					info.dlssMajor,
					info.dlssMinor,
					info.dlssPatch,
					sourceTag,
					dlssgTag,
					xessTag,
					info.slMajor,
					info.slMinor,
					info.slPatch,
					mismatchTag,
					dlssSourcePath.empty() ? "" : (" | path=" + dlssSourcePath));
			}

			return info;
		}

		// v3.3.7: Returns true when active nvSTFix or updated Streamline (>2.2.0) requires
		// protecting DLSS/DLSS-G from live OnDisplaySettingChanged teardown during Emergency Purge.
		[[nodiscard]] bool IsStreamlinePurgeProtected() noexcept
		{
			return g_nvstfixShimActive.load(std::memory_order_acquire) ||
			       g_nvstfixStreamline214Active.load(std::memory_order_acquire) ||
			       g_streamlineModernDetected.load(std::memory_order_acquire);
		}

		// v3.3.7: In iKeepUpscalerInMenus=2 (Auto), delegate NVIDIA DLSS/DLSS-G menu handling
		// cleanly to nvSTFix (which keeps DLSS-G warm in eOff with 0 ms rebuild and zero leak),
		// while preserving Auto protection for FSR2/FSR3/XeSS/FSR3-FG/OptiScaler and standalone setups.
		[[nodiscard]] bool ShouldAutoKeepUpscalerInMenus(const DlssRuntimeInfo& a_dlss) noexcept
		{
			if (!a_dlss.NeedsOverrideProtection()) {
				return false;
			}
			if (g_nvstfixShimActive.load(std::memory_order_acquire) && !a_dlss.optiScalerDetected) {
				const bool nvidiaStreamlineOnly =
					(a_dlss.upscalingTech == 4u || a_dlss.upscalingTech <= 2u) &&
					(a_dlss.frameGenTech != 2u);
				if (nvidiaStreamlineOnly) {
					return false;
				}
			}
			return true;
		}

		bool UpdateMenuUpscalerLocked(bool a_keep) noexcept
		{
			constexpr auto key = "bTempMenusCanDisableUpscalers:Display"sv;
			if (a_keep) {
				if (!ReadEngineSettingHook(key, true)) {
					return true;
				}
				if (WriteEngineSettingHook(key, false)) {
					g_restoreMenuUpscaler = true;
					return true;
				}
			} else if (g_restoreMenuUpscaler && WriteEngineSettingHook(key, true)) {
				g_restoreMenuUpscaler = false;
			}
			return false;
		}

		// Re-checks lazily loaded DLSS/NGX override modules during gameplay and enforces
		// Auto KeepUpscalerInMenus (Adjustment #2) as soon as DLSS 4 / Driver Override loads.
		void PollDlssAutoGuard(std::uint64_t a_now) noexcept
		{
			if (g_isLoadingMenuOpen.load(std::memory_order_acquire) ||
			    g_purgeActive.load(std::memory_order_acquire)) {
				return;
			}

			const auto last = g_lastDlssRefreshMs.load(std::memory_order_relaxed);
			if (last != 0 && (a_now - last) < 5000ULL) {
				return;
			}

			const std::uint32_t liveUpscaler = ReadEngineSettingHook<std::uint32_t>("uiUpscalingTechnique:Display"sv, 0u);
			const std::uint32_t liveFg       = ReadEngineSettingHook<std::uint32_t>("uiFrameGenerationTech:Display"sv, 0u);
			DlssRuntimeInfo     cached{};
			{
				std::scoped_lock lock{ g_dlssInfoMutex };
				cached = g_cachedDlssInfo;
			}

			// Serialized by g_vramMutex. A loaded stock DLSS 3 DLL is a final result.
			// Bound retries for wrappers that never load nvngx_dlss.dll, too.
			static unsigned missingModuleRetries = 0;
			const bool changed = liveUpscaler != cached.upscalingTech || liveFg != cached.frameGenTech;
			if (changed || cached.dlssModuleLoaded || liveUpscaler != 4u) {
				missingModuleRetries = 0;
			}
			const bool needRescan = changed ||
				(liveUpscaler == 4u && !cached.dlssModuleLoaded && missingModuleRetries < 3);

			if (!needRescan) {
				g_lastDlssRefreshMs.store(a_now, std::memory_order_relaxed);
				return;
			}

			if (!changed) {
				++missingModuleRetries;
			}
			const auto updated = RefreshDlssRuntimeInfoImpl(false);
			if (g_keepUpscalerMode.load(std::memory_order_relaxed) == 2) {
				UpdateMenuUpscalerLocked(ShouldAutoKeepUpscalerInMenus(updated));
			}
		}

		// v3.3 Camera-Aware 1st-Person vs 3rd-Person probe (SEH-guarded against future layout shifts)
		int ProbePlayerCameraStateRawSEH(const RE::PlayerCamera* a_cam) noexcept
		{
			if (!a_cam) {
				return -2;
			}
			__try {
				const void* cur = a_cam->currentState;
				if (!cur) {
					return -2;
				}
				for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(RE::CameraState::kTotal); ++i) {
					if (a_cam->cameraStates[i] == cur) {
						return static_cast<int>(i);
					}
				}
				return -1;
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				return -3;
			}
		}

		void ApplyCameraReachScaleLocked(float a_effectiveScale) noexcept
		{
			if (!g_cameraBaseCurvesValid) {
				return;
			}
			if (std::abs(a_effectiveScale - g_appliedCameraReachScale) <= 0.005f) {
				return;
			}
			static constexpr std::string_view kScreenKeys[4] = {
				"fTextureDegradeScreenSize0:LOD"sv,
				"fTextureDegradeScreenSize1:LOD"sv,
				"fTextureDegradeScreenSize2:LOD"sv,
				"fTextureDegradeScreenSize3:LOD"sv
			};
			static constexpr std::string_view kDistKeys[4] = {
				"fLODDegradeDistance0:LOD"sv,
				"fLODDegradeDistance1:LOD"sv,
				"fLODDegradeDistance2:LOD"sv,
				"fLODDegradeDistance3:LOD"sv
			};
			const float scale      = std::clamp(a_effectiveScale, 0.35f, 3.00f);
			const bool  smooth     = g_smoothTransitionsEnabled.load(std::memory_order_relaxed);
			const float totalReach = g_cameraBaseReachScale * scale;
			std::array<float, 4> effScreen{};
			std::array<float, 4> effDist{};
			if (smooth && totalReach < 1.0f && g_cameraBaseReachScale <= 1.05f) {
				ComputeDistanceReachCurve(totalReach, true, effScreen, effDist);
			} else {
				for (std::size_t i = 0; i < 4; ++i) {
					effScreen[i] = std::clamp(g_cameraBaseScreenSize[i] / scale, 0.004f, 0.80f);
					effDist[i]   = std::clamp(g_cameraBaseLodDist[i] * scale, 2.0f, 400.0f);
				}
			}
			for (std::size_t i = 0; i < 4; ++i) {
				(void)WriteEngineSettingHook<float>(kScreenKeys[i], effScreen[i]);
				(void)WriteEngineSettingHook<float>(kDistKeys[i], effDist[i]);
			}
			g_appliedCameraReachScale = scale;
		}

		void PollCameraState(std::uint64_t a_pct, std::uint8_t a_engState, std::int32_t a_panicBoost, bool a_purgeActive) noexcept
		{
			if (!g_cameraAwareEnabled.load(std::memory_order_relaxed) ||
			    g_cameraProbeDisabled.load(std::memory_order_relaxed)) {
				return;
			}
			if (g_isMainMenuOpen.load(std::memory_order_acquire) ||
			    g_isLoadingMenuOpen.load(std::memory_order_acquire) ||
			    g_maxSeenHandle.load(std::memory_order_relaxed) < 64u) {
				return;
			}

			RE::PlayerCamera* cam = nullptr;
			try {
				if constexpr (RE::ID::PlayerCamera::Singleton.id() != 0) {
					cam = RE::PlayerCamera::GetSingleton();
				}
			} catch (...) {
				g_cameraProbeDisabled.store(true, std::memory_order_release);
				REX::WARN("STQC: PlayerCamera singleton unavailable in Address Library — disabling camera-aware mode safely.");
				return;
			}

			const int stateIdx = ProbePlayerCameraStateRawSEH(cam);
			if (stateIdx == -3) {
				g_cameraProbeDisabled.store(true, std::memory_order_release);
				REX::WARN("STQC: PlayerCamera read fault — disabling camera-aware mode safely.");
				return;
			}

			std::scoped_lock lock{ g_cameraReachMutex };
			if (stateIdx == -1) {
				++g_cameraUnknownPolls;
				if (g_cameraUnknownPolls >= 20u) {
					g_cameraProbeDisabled.store(true, std::memory_order_release);
					REX::WARN("STQC: PlayerCamera state layout unrecognized — disabling camera-aware mode safely.");
				}
				return;
			}
			if (stateIdx >= 0) {
				g_cameraUnknownPolls = 0;
			}

			const bool prevThird = g_cameraInThirdPerson.load(std::memory_order_relaxed);
			bool       nextThird = prevThird;
			if (stateIdx == static_cast<int>(RE::CameraState::kFirstPerson) ||
			    stateIdx == static_cast<int>(RE::CameraState::kIronSights)) {
				nextThird = false;
			} else if (stateIdx == static_cast<int>(RE::CameraState::kThirdPerson) ||
			           stateIdx == static_cast<int>(RE::CameraState::kAutoVanity) ||
			           stateIdx == static_cast<int>(RE::CameraState::kVehicle) ||
			           stateIdx == static_cast<int>(RE::CameraState::kFlight) ||
			           stateIdx == static_cast<int>(RE::CameraState::kPhotoMode)) {
				nextThird = true;
			}

			if (nextThird != prevThird) {
				g_cameraInThirdPerson.store(nextThird, std::memory_order_release);
			}

			const bool nvstClamp = g_nvstfixPhysicalClampActive.load(std::memory_order_acquire);
			const bool vramTight = a_purgeActive || a_panicBoost > 0 || a_engState == 3 ||
			                       (nvstClamp ? (a_pct >= 90ULL) : (a_pct >= 88ULL));
			const bool vramRelax = !a_purgeActive && a_panicBoost == 0 && a_engState != 3 &&
			                       (nvstClamp ? (a_pct <= 84ULL) : (a_pct <= 82ULL));
			if (vramTight) {
				g_cameraVramClamped = true;
			} else if (vramRelax) {
				g_cameraVramClamped = false;
			}

			const float desiredScale   = nextThird ? g_thirdPersonReachScale : g_firstPersonReachScale;
			const float effectiveScale = g_cameraVramClamped ? std::min(desiredScale, 1.0f) : desiredScale;
			ApplyCameraReachScaleLocked(effectiveScale);

			if (nextThird != prevThird && g_cameraDebugLog.load(std::memory_order_relaxed)) {
				REX::DEBUG(
					"STQC: [Camera] Switched to {} (reach={:.2f}x{}, hero={}).",
					nextThird ? "3rd-Person" : "1st-Person",
					effectiveScale,
					(g_cameraVramClamped && desiredScale > 1.0f) ? " [VRAM-clamped]" : "",
					nextThird ? "Faces+Cockpits+Spacesuits/Apparel" : "Faces+Cockpits+Weapons");
			}
		}

		struct MeshLodStatsSnapshot
		{
			bool          valid{ false };
			std::uint32_t totalValid{ 0 };
			std::uint32_t multiLod{ 0 };
			std::uint32_t deg[4]{ 0, 0, 0, 0 };
		};

		[[nodiscard]] MeshLodStatsSnapshot ReadMeshLodStatsSEH(const std::uint8_t* const* a_tablePtr) noexcept
		{
			MeshLodStatsSnapshot snap{};
			if (!a_tablePtr) {
				return snap;
			}
			__try {
				const std::uint8_t* mgr = *a_tablePtr;
				if (!mgr) {
					return snap;
				}
				const std::uint64_t rawCap = *reinterpret_cast<const std::uint64_t*>(mgr + 0x38);
				const std::uint32_t cap    = static_cast<std::uint32_t>((rawCap >> 23) & 0x7FFFFFu);
				if (cap == 0u || cap > 262144u) {
					return snap;
				}
				const auto* masks  = *reinterpret_cast<const std::uint64_t* const*>(mgr + 0x20);
				const auto* chunks = *reinterpret_cast<const std::uint8_t* const* const*>(mgr + 0x48);
				if (!masks || !chunks) {
					return snap;
				}
				const std::uint32_t numChunks = (cap + 63u) / 64u;
				for (std::uint32_t c = 0u; c < numChunks; ++c) {
					std::uint64_t mask = masks[c];
					if (mask == 0ULL) {
						continue;
					}
					const std::uint8_t* chunk = chunks[c];
					if (!chunk) {
						continue;
					}
					while (mask != 0ULL) {
						unsigned long bitIdx = 0;
						_BitScanForward64(&bitIdx, mask);
						mask &= (mask - 1ULL);
						const std::uint32_t idx = c * 64u + static_cast<std::uint32_t>(bitIdx);
						if (idx >= cap) {
							break;
						}
						const std::uint8_t curLod = chunk[static_cast<std::size_t>(bitIdx) * 4u + 0x300u];
						const std::uint8_t maxLod = chunk[static_cast<std::size_t>(bitIdx) * 4u + 0x301u];
						++snap.totalValid;
						if (maxLod > 0u) {
							++snap.multiLod;
							++snap.deg[curLod < 3u ? curLod : 3u];
						}
					}
				}
				snap.valid = true;
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				snap = {};
			}
			return snap;
		}

		void ApplyMeshThresholdTierLocked(std::int32_t a_tier, const char* a_reason) noexcept
		{
			if (!g_meshLodThresholdsPtr || !g_meshBaseCaptured) {
				return;
			}
			const auto& bR    = g_meshBaseRenderSize;
			const auto& bM    = g_meshBaseThresholds;
			const float scale = g_meshPreStreamScale;

			// Adjust render cross-fade thresholds R[0..3] (fMeshLODScreenSize0..3:LOD) AND streaming
			// thresholds M[0..3] = scale * R[0..3] in lockstep so Starfield ALWAYS pre-streams the
			// next mesh LOD BEFORE its dithered cross-fade starts (no abrupt tree/foliage snapping).
			// Close-up R[0]/M[0] remain 100% vanilla in T1 and T2.
			std::array<float, 4> r = bR;
			if (a_tier == 1) {
				// T1 Proactive: close-up 100% vanilla; gently tighten distant/offscreen LOD 1/2/3.
				r[0] = bR[0];
				r[1] = std::min(r[0] * 0.62f, bR[1] * 1.15f);
				r[2] = std::min(r[1] * 0.65f, bR[2] * 1.35f);
				r[3] = std::min(r[2] * 0.65f, bR[3] * 1.60f);
			} else if (a_tier == 2) {
				// T2 Elevated VRAM: close-up STILL 100% vanilla (0.20 / 0.15); firmer far/mid-far trim.
				r[0] = bR[0];
				r[1] = std::min(r[0] * 0.70f, bR[1] * 1.30f);
				r[2] = std::min(r[1] * 0.70f, bR[2] * 1.70f);
				r[3] = std::min(r[2] * 0.70f, bR[3] * 2.20f);
			} else if (a_tier >= 3) {
				// T3 Emergency (sustained physical overshoot / Watchdog panic only):
				// mild +8% nudge on R[0] (still keeps close-up stairs/trees at LOD 0), firmer distant eviction.
				r[0] = std::min(0.22f, bR[0] * 1.08f);
				r[1] = std::min(r[0] * 0.74f, bR[1] * 1.45f);
				r[2] = std::min(r[1] * 0.74f, bR[2] * 2.00f);
				r[3] = std::min(r[2] * 0.74f, bR[3] * 2.60f);
			}

			// Enforce strict descending order R[0] >= R[1] >= R[2] >= R[3] >= baseR[3].
			r[0] = std::max(r[0], bR[0]);
			r[1] = std::clamp(r[1], bR[1], r[0]);
			r[2] = std::clamp(r[2], bR[2], r[1]);
			r[3] = std::clamp(r[3], bR[3], r[2]);

			std::array<float, 4> m = bM;
			if (a_tier > 0) {
				for (std::size_t i = 0; i < 4; ++i) {
					m[i] = std::max(bM[i], r[i] * scale);
				}
				m[1] = std::clamp(m[1], bM[1], m[0]);
				m[2] = std::clamp(m[2], bM[2], m[1]);
				m[3] = std::clamp(m[3], bM[3], m[2]);
			}

			// Write render fade rings (fMeshLODScreenSize0..3:LOD) first so cross-fade stays synced.
			for (std::size_t i = 0; i < 4; ++i) {
				if (g_meshRenderSettings[i] && g_meshRenderSettings[i]->Is<float>()) {
					g_meshRenderSettings[i]->SetValue(r[i]);
				}
			}
			g_meshLodThresholdsPtr[0] = m[0];
			g_meshLodThresholdsPtr[1] = m[1];
			g_meshLodThresholdsPtr[2] = m[2];
			g_meshLodThresholdsPtr[3] = m[3];
			g_meshGuardAppliedTier.store(a_tier, std::memory_order_release);

			if (g_meshGuardDebugLog.load(std::memory_order_relaxed)) {
				REX::DEBUG(
					"STQC: SafeMeshVramGuard -> T{} ({}) R=[{:.4f}, {:.4f}, {:.4f}, {:.4f}] M=[{:.4f}, {:.4f}, {:.4f}, {:.4f}].",
					a_tier,
					a_reason ? a_reason : "update",
					r[0],
					r[1],
					r[2],
					r[3],
					m[0],
					m[1],
					m[2],
					m[3]);
			}
		}

		void UpdateMeshVramGuard(
			std::uint64_t a_now,
			std::uint64_t a_usageMB,
			std::uint64_t a_budgetMB,
			std::uint64_t a_pct,
			std::uint8_t  a_engState,
			std::int32_t  a_panicBoost,
			bool          a_purgeActive) noexcept
		{
			if (!g_meshLodThresholdsPtr) {
				return;
			}
			std::unique_lock lock{ g_meshGuardMutex, std::try_to_lock };
			if (!lock.owns_lock()) {
				return;
			}
			if (!g_meshBaseCaptured) {
				const float m0 = g_meshLodThresholdsPtr[0];
				const float m1 = g_meshLodThresholdsPtr[1];
				const float m2 = g_meshLodThresholdsPtr[2];
				const float m3 = g_meshLodThresholdsPtr[3];
				if (!(m0 > 0.001f && m0 < 1.0f && m3 > 0.0f && m0 >= m1 && m1 >= m2 && m2 >= m3)) {
					return;
				}
				static constexpr std::array<std::string_view, 4> kMeshKeys = {
					"fMeshLODScreenSize0:LOD"sv,
					"fMeshLODScreenSize1:LOD"sv,
					"fMeshLODScreenSize2:LOD"sv,
					"fMeshLODScreenSize3:LOD"sv
				};
				std::array<float, 4> rVals{};
				bool                 allRenderFound = true;
				for (std::size_t i = 0; i < 4; ++i) {
					auto* s = FindEngineSetting(kMeshKeys[i]);
					if (s && s->Is<float>()) {
						g_meshRenderSettings[i] = s;
						rVals[i]                = s->GetValue(0.0f);
					} else {
						allRenderFound = false;
					}
				}
				if (allRenderFound && rVals[0] > m0 && rVals[0] < 1.0f && rVals[3] > 0.0f &&
				    rVals[0] >= rVals[1] && rVals[1] >= rVals[2] && rVals[2] >= rVals[3]) {
					g_meshBaseRenderSize = rVals;
					g_meshPreStreamScale = std::clamp(m0 / rVals[0], 0.50f, 0.90f);
				} else {
					g_meshPreStreamScale = 0.75f;
					for (std::size_t i = 0; i < 4; ++i) {
						g_meshBaseRenderSize[i] = g_meshLodThresholdsPtr[i] / g_meshPreStreamScale;
					}
				}
				g_meshBaseThresholds = { m0, m1, m2, m3 };
				g_meshBaseCaptured   = true;
				REX::INFO(
					"STQC: SafeMeshVramGuard captured vanilla thresholds R=[{:.4f}, {:.4f}, {:.4f}, {:.4f}] M=[{:.4f}, {:.4f}, {:.4f}, {:.4f}] (scale={:.3f}, synced={}, active={}).",
					g_meshBaseRenderSize[0],
					g_meshBaseRenderSize[1],
					g_meshBaseRenderSize[2],
					g_meshBaseRenderSize[3],
					m0,
					m1,
					m2,
					m3,
					g_meshPreStreamScale,
					allRenderFound,
					g_meshGuardRequested.load(std::memory_order_relaxed));
			}

			const std::int32_t curTier = g_meshGuardAppliedTier.load(std::memory_order_relaxed);
			if (!g_meshGuardRequested.load(std::memory_order_acquire)) {
				g_meshGuardT3Polls = 0;
				if (curTier != 0) {
					ApplyMeshThresholdTierLocked(0, "disabled");
				}
				return;
			}

			// Anti-oscillation tiering:
			//  - T1: healthy VRAM (proactive distant trim, 100% vanilla close-up)
			//  - T2: elevated VRAM / normal engine budget state 2 or 3 (100% vanilla close-up)
			//  - T3: emergency ONLY (Watchdog panic, purge, or sustained physical overshoot >= budget+128 MB)
			// Long 8s downward hold prevents visible LOD pulsing while standing still in cities.
			const bool nvstClamp = g_nvstfixPhysicalClampActive.load(std::memory_order_acquire);
			const bool rawT3 = a_purgeActive ||
			                   a_panicBoost > 0 ||
			                   (nvstClamp
			                        ? (a_budgetMB > 0 && a_usageMB >= a_budgetMB + 128ULL)
			                        : (a_pct >= 96ULL));
			if (rawT3) {
				++g_meshGuardT3Polls;
			} else {
				g_meshGuardT3Polls = 0;
			}
			const bool wantT3 = a_purgeActive || a_panicBoost > 0 || g_meshGuardT3Polls >= 3u;
			const bool wantT2 = (a_engState >= 2) || (nvstClamp ? (a_pct >= 90ULL) : (a_pct >= 84ULL));

			const std::int32_t desiredTier = wantT3 ? 3 : (wantT2 ? 2 : 1);
			std::int32_t       nextTier    = curTier;

			if (desiredTier > curTier) {
				nextTier              = desiredTier;
				g_meshGuardLastStepMs = a_now;
			} else if (desiredTier < curTier) {
				const bool heldEnough = (a_now - g_meshGuardLastStepMs) >= 8000ULL;
				const bool clearMargin =
					(curTier == 3)
						? (!rawT3 && (a_budgetMB == 0 || a_usageMB <= a_budgetMB))
						: (a_engState == 1 && (nvstClamp ? (a_pct <= 82ULL) : (a_pct <= 76ULL)));
				if (heldEnough && clearMargin) {
					nextTier              = curTier - 1;
					g_meshGuardLastStepMs = a_now;
				}
			}

			if (nextTier != curTier) {
				const char* reason =
					(nextTier == 3) ? "EmergencyVRAM" :
					(nextTier == 2) ? "ElevatedVRAM" : "Proactive";
				ApplyMeshThresholdTierLocked(nextTier, reason);
			}
		}

		void UpdateWarmOffscreenCache(
			std::uint64_t a_now,
			std::uint64_t a_usageMB,
			std::uint64_t a_budgetMB,
			std::uint64_t a_pct,
			std::uint8_t  a_engState,
			std::int32_t  a_panicBoost,
			bool          a_purgeActive) noexcept
		{
			constexpr std::uint64_t kWarmCacheMinBudgetMB = 13000ULL;  // 16 GB+ GPUs only
			const bool              requested             = g_warmOffscreenRequested.load(std::memory_order_relaxed);
			const bool              inLoading             = g_isLoadingMenuOpen.load(std::memory_order_acquire);
			const std::int32_t      curWarm               = g_offscreenMaxDeg.load(std::memory_order_relaxed);

			std::int32_t nextWarm = curWarm;

			if (!requested ||
			    a_budgetMB < kWarmCacheMinBudgetMB ||
			    inLoading ||
			    a_purgeActive ||
			    a_panicBoost > 0 ||
			    a_engState == 3 ||
			    a_pct >= 90ULL) {
				nextWarm = kOffscreenWarmOff;
			} else if (a_pct >= 84ULL || a_engState == 2) {
				if (curWarm < 2) {
					nextWarm = 2;  // Gently step down Full Warm (Mip 1) -> Med Warm (Mip 2)
				} else if (curWarm == kOffscreenWarmOff && a_pct <= 80ULL && (a_now - g_warmCacheLastStepMs) >= 3000ULL) {
					nextWarm = 2;
				}
			} else {
				// engState == 1 (under budget) and pct < 84%
				const bool heldEnough = (g_warmCacheLastStepMs == 0) || ((a_now - g_warmCacheLastStepMs) >= 3000ULL);
				if (a_pct <= 76ULL && heldEnough) {
					nextWarm = 1;  // Full Warm: keep off-screen textures at Mip 1 (half-res)
				} else if (curWarm == kOffscreenWarmOff && a_pct <= 80ULL && heldEnough) {
					nextWarm = 2;  // Med Warm: keep off-screen textures at Mip 2
				}
			}

			if (nextWarm != curWarm) {
				g_offscreenMaxDeg.store(nextWarm, std::memory_order_relaxed);
				g_warmCacheLastStepMs = a_now;
				if (g_vramWatchdogDebugLog.load(std::memory_order_relaxed)) {
					const char* modeStr =
						(nextWarm == 1) ? "Mip 1 (Full Warm)" :
						(nextWarm == 2) ? "Mip 2 (Med Warm)" : "Off (Vanilla Mip 3)";
					REX::DEBUG(
						"STQC: High-VRAM WarmOffscreenCache -> {} (Local {}/{} MB, {}% | engState={}).",
						modeStr,
						a_usageMB,
						a_budgetMB,
						a_pct,
						static_cast<int>(a_engState));
				}
			}
		}

		void RefreshDecayGateLocked() noexcept
		{
			g_surgicalDecayEnabled = g_menuLagFixEnabled.load(std::memory_order_relaxed) &&
				!g_menuDecayYielding.load(std::memory_order_relaxed) &&
				!g_purgeActive.load(std::memory_order_acquire);
		}

		void PollVramWatchdog() noexcept
		{
			if (!g_dxgiReady.load(std::memory_order_acquire)) {
				return;
			}

			const auto now  = NowMs();
			const auto last = g_lastVramPollMs.load(std::memory_order_relaxed);
			const std::uint64_t pollIntervalMs =
				g_nvstfixPhysicalClampActive.load(std::memory_order_relaxed) ? 100ULL : kVramPollIntervalMs;
			if (now - last < pollIntervalMs) {
				return;
			}

			std::unique_lock lock{ g_vramMutex, std::try_to_lock };
			if (!lock.owns_lock()) {
				return;
			}
			if (now - g_lastVramPollMs.load(std::memory_order_relaxed) < pollIntervalMs) {
				return;
			}
			g_lastVramPollMs.store(now, std::memory_order_relaxed);

			// Detect leaked/frozen positive pendingEvictBytes (>=32 MB unchanged for >=3000 ms while
			// engine is in budgetState==3 OverBudget). D3D12's 3-frame release queue drains within a
			// few frames; a frozen counter permanently blocks CheckBudget::Tick from degrading textures.
			HealCorruptPendingEvictFast(now);
			if (g_pendingEvictPtr) {
				const auto eng = ReadEngineBudgetSnapshot();
				constexpr std::int64_t kStuckThresholdBytes = 32LL * 1024LL * 1024LL;
				if (eng.valid && eng.budgetState == 3 && eng.pendingEvictBytes >= kStuckThresholdBytes) {
					if (eng.pendingEvictBytes != g_lastPendingEvictObserved) {
						g_lastPendingEvictObserved = eng.pendingEvictBytes;
						g_pendingEvictStuckSinceMs = now;
					} else if (g_pendingEvictStuckSinceMs != 0 && (now - g_pendingEvictStuckSinceMs) >= 3000ULL) {
						if (_InterlockedCompareExchange64(g_pendingEvictPtr, 0, eng.pendingEvictBytes) == eng.pendingEvictBytes) {
							const auto count = g_pendingEvictHeals.fetch_add(1, std::memory_order_relaxed) + 1;
							g_lastPendingEvictObserved = 0;
							g_pendingEvictStuckSinceMs = 0;
							REX::WARN(
								"STQC: [EvictionGuard] Reset stuck engine pendingEvictBytes ({} MB unchanged for >=3s while OverBudget state=3, usage={} MB > effBudget={} MB | heals={}) — texture eviction unfrozen.",
								eng.pendingEvictBytes / (1024LL * 1024LL),
								eng.usageMB,
								eng.effectiveBudgetMB,
								count);
						}
					}
				} else {
					g_lastPendingEvictObserved = eng.pendingEvictBytes;
					g_pendingEvictStuckSinceMs = (eng.pendingEvictBytes >= kStuckThresholdBytes) ? now : 0;
				}
			}

			// Periodic v2.0 SmartCap telemetry every 30s when debug logging is active
			if (g_vramWatchdogDebugLog.load(std::memory_order_relaxed) &&
			    g_smartCapHooksInstalled.load(std::memory_order_relaxed)) {
				const auto lastStats = g_lastStatsLogMs.load(std::memory_order_relaxed);
				if (lastStats == 0 || (now - lastStats) >= 30000ULL) {
					if (g_maxSeenHandle.load(std::memory_order_relaxed) > 0) {
						g_lastStatsLogMs.store(now, std::memory_order_relaxed);
						EngineHooks::LogSmartCapStats("Periodic"sv);
					}
				}
			}

			const auto vram = QueryDxgiVram();
			if (!vram.valid) {
				return;
			}

			// Refresh live nvSTFix C-ABI v2 telemetry right after QueryDxgiVram() (which just updated
			// nvSTFix's 100 ms NVML cache). Pure lock-free atomic loads on the nvSTFix side.
			NvSTFixRuntimeInfo nvst{};
			if (g_nvstfixGetInteropFn.load(std::memory_order_acquire)) {
				nvst = RefreshNvSTFixInteropImpl(false);
			}

			const std::uint64_t budgetMB = vram.localBudgetMB;
			const std::uint64_t usageMB  = vram.localUsageMB;
			const std::uint64_t pct      = vram.localPct;
			const std::uint64_t sharedMB = vram.nonLocalUsageMB;

			// Proportional DXGI margins: preserve proven 8 GB floors (256 / 384 / 768 MB) while
			// scaling cleanly on 16-20 GB GPUs (~460 / 920 / 1480 MB on 16 GB) so 4K menu spikes
			// never oscillate in a 95-99% panic loop.
			// v3.3.7: When nvSTFix actively clamps DXGI Budget to physical free VRAM, budgetMB already
			// sits `physicalReserveMiB` (~600 MiB) below the physical wall and native TextureStreamer
			// State 3 already trims above `budgetMB - 128 MB`. Use a gentle +1 -> +2 cap (NEVER +3)
			// plus API v2 WDDM demotion telemetry so GlobalGpuMemoryManager (gm) slabs never fragment.
			const bool          nvstClamp              = g_nvstfixPhysicalClampActive.load(std::memory_order_acquire);
			const std::uint32_t v2DemotedMB            = nvst.nvmlTelemetryValid ? nvst.demotedMiB : 0u;
			const std::uint64_t panicMarginMB          = std::max<std::uint64_t>(256ULL, budgetMB / 32ULL);
			const std::uint64_t safeRecoveryMarginMB   = std::max<std::uint64_t>(384ULL, budgetMB / 16ULL);
			const std::uint64_t plentyRecoveryMarginMB = std::max<std::uint64_t>(768ULL, budgetMB / 10ULL);

			const bool overCliff = nvstClamp
			                           ? ((usageMB >= budgetMB + 128ULL) ||
			                              (sharedMB >= 1024ULL && pct >= 90ULL) ||
			                              (v2DemotedMB >= 256u && pct >= 96ULL))
			                           : ((usageMB + panicMarginMB >= budgetMB) ||
			                              (sharedMB >= 1024ULL && pct >= 75ULL));
			const bool overCliffStage2 = nvstClamp
			                                 ? ((usageMB >= budgetMB + 256ULL) ||
			                                    (sharedMB >= 1024ULL && pct >= 90ULL) ||
			                                    (v2DemotedMB >= 512u && pct >= 98ULL))
			                                 : overCliff;

			const auto engSnap  = ReadEngineBudgetSnapshot();
			const auto engState = engSnap.valid ? engSnap.budgetState : static_cast<std::uint8_t>(1);
			g_lastEngBudgetState.store(engState, std::memory_order_relaxed);
			PollDlssAutoGuard(now);
			std::unique_lock budgetLock{ g_purgeMutex, std::try_to_lock };
			if (!budgetLock.owns_lock()) {
				return;
			}

			if (!g_vramWatchdogEnabled.load(std::memory_order_relaxed)) {
				g_panicBoost.store(0, std::memory_order_relaxed);
				RestoreWatchdogIgnoreBudgetIfNeeded();
				g_overCliffPolls     = 0;
				g_underRecoveryPolls = 0;
				const bool highPressOff =
					nvstClamp
						? ((pct >= 92ULL) || (budgetMB > 192ULL && usageMB + 192ULL >= budgetMB) || engState == 3 || v2DemotedMB >= 128u)
						: (pct >= 90ULL);
				g_vramHighPressure.store(highPressOff, std::memory_order_release);
				const bool          in3DPreview   = g_is3DPreviewMenuOpen.load(std::memory_order_acquire);
				const std::uint64_t yieldEnterPct = nvstClamp ? (in3DPreview ? 88ULL : 94ULL) : (in3DPreview ? 85ULL : 93ULL);
				const bool          nowYielding   = (pct >= yieldEnterPct) || (nvstClamp && (engState == 3 || v2DemotedMB >= 128u));
				g_menuDecayYielding.store(nowYielding, std::memory_order_release);
				const bool purgeActive = g_purgeActive.load(std::memory_order_acquire);
				if (pct >= 85ULL || engState == 3) {
					g_demoteColdTexturesToLow.store(true, std::memory_order_release);
				} else if (pct <= 76ULL && engState != 3) {
					g_demoteColdTexturesToLow.store(false, std::memory_order_release);
				}
				RefreshDecayGateLocked();
				UpdateWarmOffscreenCache(now, usageMB, budgetMB, pct, engState, 0, purgeActive);
				UpdateMeshVramGuard(now, usageMB, budgetMB, pct, engState, 0, purgeActive);
				PollCameraState(pct, engState, 0, purgeActive);
				return;
			}

			const auto boost = g_panicBoost.load(std::memory_order_relaxed);

			if (overCliff) {
				++g_overCliffPolls;
				g_underRecoveryPolls = 0;

				const std::uint32_t neededStage1Polls = nvstClamp ? 3u : 2u;
				const std::int32_t  stage1Boost       = nvstClamp ? 1 : 2;
				const std::int32_t  stage2Boost       = nvstClamp ? 2 : 3;
				const std::uint64_t stage2DelayMs     = nvstClamp ? 3000ULL : 2500ULL;

				if (boost == 0 && g_overCliffPolls >= neededStage1Polls) {
					g_panicBoost.store(stage1Boost, std::memory_order_relaxed);
					g_lastStepMs = now;
					bool suspendedIgnore = false;
					if (ReadEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, false)) {
						if (WriteEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, false)) {
							g_watchdogSuspendedIgnoreBudget.store(true, std::memory_order_release);
							suspendedIgnore = true;
						}
					}
					REX::WARN(
						"STQC: VRAM Watchdog PANIC Stage 1 (Local {}/{} MB, {}% | Shared {} MB | demoted={} MB) — adding +{} emergency mip relief{} to prevent 1 FPS WDDM paging.",
						usageMB,
						budgetMB,
						pct,
						sharedMB,
						v2DemotedMB,
						stage1Boost,
						suspendedIgnore ? " + temporarily suspending bIgnoreGPUBudget" : "");
				} else if (boost == stage1Boost && overCliffStage2 && (now - g_lastStepMs) >= stage2DelayMs) {
					g_panicBoost.store(stage2Boost, std::memory_order_relaxed);
					g_lastStepMs = now;
					if (ReadEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, false)) {
						if (WriteEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, false)) {
							g_watchdogSuspendedIgnoreBudget.store(true, std::memory_order_release);
						}
					}
					REX::WARN(
						"STQC: VRAM Watchdog PANIC Stage 2 (Local {}/{} MB, {}% | Shared {} MB | demoted={} MB) — escalating emergency mip relief to +{}.",
						usageMB,
						budgetMB,
						pct,
						sharedMB,
						v2DemotedMB,
						stage2Boost);
				}
			} else {
				g_overCliffPolls = 0;

				if (boost > 0) {
					const auto holdMs     = static_cast<std::uint64_t>(g_vramWatchdogHoldMs.load(std::memory_order_relaxed));
					const bool heldEnough = (now - g_lastStepMs) >= holdMs;
					const bool plentyFree = nvstClamp
					                            ? (usageMB + 64ULL <= budgetMB && v2DemotedMB < 128u)
					                            : (usageMB + plentyRecoveryMarginMB <= budgetMB);
					const bool safeFree   = nvstClamp
					                            ? (usageMB <= budgetMB + 64ULL && v2DemotedMB < 256u)
					                            : (usageMB + safeRecoveryMarginMB <= budgetMB);

					if (heldEnough && plentyFree) {
						g_panicBoost.store(0, std::memory_order_relaxed);
						RestoreWatchdogIgnoreBudgetIfNeeded();
						g_underRecoveryPolls = 0;
						g_lastStepMs         = now;
						REX::INFO(
							"STQC: VRAM Watchdog recovered (Local {}/{} MB, {}% | Shared {} MB) — emergency mip relief cleared.",
							usageMB,
							budgetMB,
							pct,
							sharedMB);
					} else if (heldEnough && safeFree) {
						++g_underRecoveryPolls;
						if (g_underRecoveryPolls >= 2) {
							const std::int32_t nextBoost = nvstClamp ? (boost > 1 ? boost - 1 : 0) : (boost > 2 ? 2 : 0);
							g_panicBoost.store(nextBoost, std::memory_order_relaxed);
							if (nextBoost == 0) {
								RestoreWatchdogIgnoreBudgetIfNeeded();
							}
							g_underRecoveryPolls = 0;
							g_lastStepMs         = now;
							REX::INFO(
								"STQC: VRAM Watchdog stepping down (Local {}/{} MB, {}% | Shared {} MB) — emergency relief now +{}.",
								usageMB,
								budgetMB,
								pct,
								sharedMB,
								nextBoost);
						}
					} else {
						g_underRecoveryPolls = 0;
					}
				}
			}

			const auto currentBoost = g_panicBoost.load(std::memory_order_relaxed);
			const bool highPressure =
				(nvstClamp
					 ? ((pct >= 92ULL) || (budgetMB > 192ULL && usageMB + 192ULL >= budgetMB) || engState == 3 || v2DemotedMB >= 128u)
					 : (pct >= 90ULL)) ||
				(currentBoost > 0);
			g_vramHighPressure.store(highPressure, std::memory_order_release);

			// v3.3.7: Under nvSTFix physical clamp, yield MenuDecayFix preventively at 88%/94% (or
			// immediately on engState=3 / WDDM demotion) so world-texture locks never delay native
			// eviction near the physical VRAM ceiling.
			const bool          in3DPreview    = g_is3DPreviewMenuOpen.load(std::memory_order_acquire);
			const std::uint64_t yieldEnterPct  = nvstClamp ? (in3DPreview ? 88ULL : 94ULL) : (in3DPreview ? 85ULL : 93ULL);
			const std::uint64_t yieldResumePct = nvstClamp ? (in3DPreview ? 82ULL : 88ULL) : (in3DPreview ? 78ULL : 90ULL);
			const bool          forceYield     = (currentBoost > 0) || (nvstClamp && (engState == 3 || v2DemotedMB >= 128u));
			const bool          wasYielding    = g_menuDecayYielding.load(std::memory_order_relaxed);
			bool                nowYielding    = wasYielding;
			if (!wasYielding) {
				g_menuDecayResumePolls = 0;
				nowYielding            = (pct >= yieldEnterPct || forceYield);
			} else {
				if (forceYield || pct >= yieldResumePct) {
					g_menuDecayResumePolls = 0;
					nowYielding            = true;
				} else {
					++g_menuDecayResumePolls;
					const std::uint32_t neededPolls = in3DPreview ? 2u : 1u;
					if (g_menuDecayResumePolls >= neededPolls) {
						g_menuDecayResumePolls = 0;
						nowYielding            = false;
					}
				}
			}
			if (nowYielding != wasYielding) {
				g_menuDecayYielding.store(nowYielding, std::memory_order_release);
				if (g_menuLagDebugLog.load(std::memory_order_relaxed) &&
				    g_menuLagFixEnabled.load(std::memory_order_relaxed) &&
				    g_menuDecayHookInstalled.load(std::memory_order_acquire)) {
					if (nowYielding) {
						REX::DEBUG(
							"STQC: MenuDecayFix yielding world-texture lock under {} VRAM pressure (Local {}/{} MB, {}% >= {}% | panic=+{}) so 3D menu previews load freely.",
							in3DPreview ? "3D-preview menu" : "high",
							usageMB,
							budgetMB,
							pct,
							yieldEnterPct,
							currentBoost);
					} else {
						REX::DEBUG(
							"STQC: MenuDecayFix resumed world-texture guard (Local {}/{} MB, {}%).",
							usageMB,
							budgetMB,
							pct);
					}
				}
			}
			const bool purgeActive = g_purgeActive.load(std::memory_order_acquire);
			if (pct >= 85ULL || currentBoost > 0 || engState == 3) {
				g_demoteColdTexturesToLow.store(true, std::memory_order_release);
			} else if (pct <= 76ULL && currentBoost == 0 && engState != 3) {
				g_demoteColdTexturesToLow.store(false, std::memory_order_release);
			}
			RefreshDecayGateLocked();
			UpdateWarmOffscreenCache(now, usageMB, budgetMB, pct, engState, currentBoost, purgeActive);
			UpdateMeshVramGuard(now, usageMB, budgetMB, pct, engState, currentBoost, purgeActive);
			PollCameraState(pct, engState, currentBoost, purgeActive);
		}

		[[nodiscard]] bool IsGameWindowForeground() noexcept
		{
			const HWND fg = GetForegroundWindow();
			if (!fg) {
				return false;
			}
			DWORD fgPid = 0;
			GetWindowThreadProcessId(fg, &fgPid);
			return fgPid == GetCurrentProcessId();
		}

		void RestoreFgDamperIfActive() noexcept
		{
			g_fgDamperUntilMs.store(0, std::memory_order_release);
			if (g_fgDamperActive) {
				WriteEngineSettingHook<std::uint32_t>("uiMaximumIncreasePerIterationScreenSize:Textures"sv, g_fgDamperOrigMaxInc);
				g_fgDamperActive = false;
			}
		}

		void PollFgDamper(std::uint64_t a_now) noexcept
		{
			if (!g_fgDamperUntilMs.load(std::memory_order_acquire) && !g_fgDamperActive) {
				return;
			}

			std::unique_lock lock{ g_purgeMutex, std::try_to_lock };
			if (!lock.owns_lock() || g_purgeStage != PurgeStage::Idle) {
				return;
			}

			const auto curUntil      = g_fgDamperUntilMs.load(std::memory_order_acquire);
			const bool nvstHandlesFg = g_nvstfixShimActive.load(std::memory_order_acquire) &&
			                           !g_fsr3FgActiveCached.load(std::memory_order_acquire);
			const bool vramPressured = g_vramHighPressure.load(std::memory_order_acquire) ||
			                           g_panicBoost.load(std::memory_order_relaxed) > 0 ||
			                           g_lastEngBudgetState.load(std::memory_order_relaxed) == 3;
			const bool wantActive    = (curUntil != 0 && a_now < curUntil) && !nvstHandlesFg && !vramPressured;

			if (wantActive && !g_fgDamperActive) {
				g_fgDamperOrigMaxInc = ReadEngineSettingHook<std::uint32_t>("uiMaximumIncreasePerIterationScreenSize:Textures"sv, 64u);
				const std::uint32_t dampedInc = std::min<std::uint32_t>(g_fgDamperOrigMaxInc, 34u);
				// v3.3.7: NEVER throttle uiMinimumDecreasePerIterationScreenSize — eviction must stay
				// at full preset speed (512 MB/iter) so VRAM spikes clear immediately.
				WriteEngineSettingHook<std::uint32_t>("uiMaximumIncreasePerIterationScreenSize:Textures"sv, dampedInc);
				g_fgDamperActive = true;
				if (g_menuLagDebugLog.load(std::memory_order_relaxed)) {
					REX::DEBUG(
						"STQC: [FG Damper] Softening texture uploads (+{} -> +{} MB/iter for {} ms; eviction untouched) while Frame Generation settles.",
						g_fgDamperOrigMaxInc,
						dampedInc,
						curUntil - a_now);
				}
			} else if (!wantActive && g_fgDamperActive) {
				WriteEngineSettingHook<std::uint32_t>("uiMaximumIncreasePerIterationScreenSize:Textures"sv, g_fgDamperOrigMaxInc);
				g_fgDamperActive = false;
				g_fgDamperUntilMs.store(0, std::memory_order_release);
				if (g_menuLagDebugLog.load(std::memory_order_relaxed)) {
					REX::DEBUG(
						"STQC: [FG Damper] Restored preset texture upload speed (+{} MB/iter).",
						g_fgDamperOrigMaxInc);
				}
			} else if (!wantActive && curUntil != 0) {
				g_fgDamperUntilMs.store(0, std::memory_order_release);
			}
		}

		void StartEmergencyPurgeLocked(std::uint64_t a_now, std::string_view a_triggerReason, bool a_isAutoTrigger) noexcept
		{
			// Restore any active post-menu FG damper FIRST so Purge snapshots the real preset speeds.
			RestoreFgDamperIfActive();
			RefreshDxgiVideoMemoryReservation();

			const auto vram             = QueryDxgiVram();
			const auto ramBefore        = QueryProcessRamMB();
			const auto engBefore        = ReadEngineBudgetSnapshot();
			g_purgeStartLocalMB         = vram.localUsageMB;
			g_purgeStartBudgetMB        = vram.localBudgetMB;
			g_purgeStartSharedMB        = vram.nonLocalUsageMB;
			g_purgeStartRamWsMB         = ramBefore.workingSetMB;
			g_purgeStartRamPrivMB       = ramBefore.privateMB;
			g_purgeWasAutoTrigger       = a_isAutoTrigger;
			g_purgeOrigMinDecrease      = ReadEngineSettingHook<std::uint32_t>("uiMinimumDecreasePerIterationScreenSize:Textures"sv, 512u);
			g_purgeOrigMinFreeBudget    = ReadEngineSettingHook<std::uint32_t>("uiMinimumFreeBudget:Textures"sv, 768u);
			g_purgeModifiedMinFree      = false;
			g_purgeOrigIgnoreBudget     = ReadEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, false);
			g_purgeModifiedIgnoreBudget = false;
			g_purgeOrigUpscaler         = ReadEngineSettingHook<std::uint32_t>("uiUpscalingTechnique:Display"sv, 0u);
			g_purgeOrigFrameGen         = ReadEngineSettingHook<std::uint32_t>("uiFrameGenerationTech:Display"sv, 0u);
			g_purgeOrigResScale         = ReadEngineSettingHook<float>("fRenderResolutionScaleFactor:Display"sv, 1.0f);
			g_purgeOrigRecompile        = ReadEngineSettingHook<bool>("bAlwaysRecompile:RenderGraph"sv, false);
			g_purgeModifiedUpscaler     = false;
			g_purgeModifiedFrameGen     = false;
			g_purgeHadFrameGen          = false;
			g_purgeFgHitchSeen          = false;
			g_purgeFgRepulseCount       = 0;
			g_purgeModifiedResScale     = false;
			g_purgeStageRtDone          = false;
			g_purgeDlssInfo             = RefreshDlssRuntimeInfoImpl(false);

			const std::int32_t dlssStrat = g_purgeDlssStrategy.load(std::memory_order_relaxed);
			// v3.3.7: Under nvSTFix or updated Streamline (>2.2.0), never call OnDisplaySettingChanged
			// to toggle DLSS/DLSS-G (Stage 2 upscaler reset leaks ~250 MB VRAM + ~200 MB RAM priv
			// per cycle and risks teardown CTD). Force Safe Nudge automatically for NVIDIA DLSS/DLSS-G.
			const bool forcedStreamlineSafeNudge =
				IsStreamlinePurgeProtected() && (g_purgeOrigUpscaler == 4u || g_purgeOrigFrameGen == 1u);
			g_purgeUseSafeNudge = forcedStreamlineSafeNudge || (dlssStrat == 2 && g_purgeOrigUpscaler > 2u);

			// Ordered Frame Generation teardown: disable FG (DLSS-G=1 or FSR3-FG=2) FIRST during
			// Stage 1 via Starfield's real OnDisplaySettingChanged callback (0x14083CF60) so FG
			// swapchain/buffers actually tear down and drain cleanly before Stage 2 touches upscaler.
			if (!g_purgeUseSafeNudge && dlssStrat != 0 && g_purgeOrigFrameGen > 0u) {
				if (WriteDisplaySettingAndNotify<std::uint32_t>("uiFrameGenerationTech:Display"sv, 0u)) {
					g_purgeModifiedFrameGen = true;
					g_purgeHadFrameGen      = true;
				}
			}

			// Drop uiMinimumFreeBudget to 0 during Purge so CheckBudget::Tick takes the budgetState==2
			// fast path (which reads uiMinimumDecreasePerIterationScreenSize = 2048 MB) instead of
			// budgetState==3 (which ignores uiMinimumDecrease and gates eviction on pendingEvictBytes).
			// Only zero pendingEvictBytes if it is actually corrupt (<0 / >4 GB) OR if VRAM is truly
			// >=100% of DXGI budget (where budgetState==3 remains active even with freeBudget=0), so
			// legitimate in-flight D3D12 deferred texture frees are never disturbed unnecessarily.
			const std::int64_t pendingMB      = engBefore.valid ? (engBefore.pendingEvictBytes / (1024LL * 1024LL)) : 0LL;
			bool               clearedPending = false;
			if (g_pendingEvictPtr) {
				constexpr std::int64_t kMaxSanePendingBytes = 4LL * 1024LL * 1024LL * 1024LL;
				const bool             corrupt = (engBefore.pendingEvictBytes < 0) || (engBefore.pendingEvictBytes > kMaxSanePendingBytes);
				const bool             hardOverBudget =
					engBefore.valid &&
					engBefore.budgetState == 3 &&
					vram.valid &&
					vram.localUsageMB >= vram.localBudgetMB &&
					engBefore.pendingEvictBytes > 0;
				if (corrupt || hardOverBudget) {
					// Do not erase fresh eviction accounting published since the snapshot.
					clearedPending = _InterlockedCompareExchange64(g_pendingEvictPtr, 0,
						engBefore.pendingEvictBytes) == engBefore.pendingEvictBytes;
				}
			}
			if (g_purgeOrigIgnoreBudget) {
				if (WriteEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, false)) {
					g_purgeModifiedIgnoreBudget = true;
				}
			}
			DisableMemoryPosturingLocked("EmergencyPurge"sv);
			const bool rtPurgeReady = g_rtPurgeHookInstalled.load(std::memory_order_acquire);
			// Avoid +6 mip mass texture eviction: degrading all ~8,500 textures to Mip 3 scatters
			// tiny 16-64 KB pins across every GlobalGpuMemoryManager (gm) BlockAllocator slab,
			// shattering the B-tree free list so re-streaming allocates +30..50 permanent extra slabs
			// (+1.0-1.5 GB VRAM + WDDM RAM commit) and triggers a massive BA2 decompression spike.
			// When VRAM is healthy (<88%) and RT-Purge is available, skip texture eviction entirely;
			// under genuine VRAM saturation (>=88% or fallback mode), apply gentle +2 mip relief.
			const std::int32_t purgeMipBoost =
				(!rtPurgeReady || !vram.valid || vram.localPct >= 88ULL) ? 2 : 0;
			g_purgeFlushedTextures = (purgeMipBoost > 0);
			if (g_purgeFlushedTextures && g_purgeOrigMinFreeBudget > 0u) {
				if (WriteEngineSettingHook<std::uint32_t>("uiMinimumFreeBudget:Textures"sv, 0u)) {
					g_purgeModifiedMinFree = true;
				}
			}

			g_purgeActive.store(true, std::memory_order_release);
			g_purgeBoost.store(purgeMipBoost, std::memory_order_relaxed);
			RefreshDecayGateLocked();
			g_consecutiveSlowTicks.store(0, std::memory_order_relaxed);
			if (g_purgeFlushedTextures) {
				WriteEngineSettingHook<std::uint32_t>(
					"uiMinimumDecreasePerIterationScreenSize:Textures"sv,
					std::max<std::uint32_t>(g_purgeOrigMinDecrease, 1024u));
			}
			if (!rtPurgeReady) {
				WriteEngineSettingHook<bool>("bAlwaysRecompile:RenderGraph"sv, true);
			}

			g_purgeStage        = PurgeStage::FlushingTextures;
			g_purgeStageStartMs = a_now;
			g_purgeStageTicks   = 0;
			g_purgeTotalStages  = g_purgeModifiedFrameGen ? 4u : 3u;

			const char* dlssModeStr =
				forcedStreamlineSafeNudge ? "SafeNudge(nvSTFix/SL2.14-guard)" :
				g_purgeUseSafeNudge       ? "SafeNudge(opt-in)" :
				g_purgeModifiedFrameGen   ? "Ordered4Stage(FG->Upscaler->FG->Tex)" : "StandardReset";

			REX::WARN(
				"STQC: [EMERGENCY PURGE] Stage 1/{} ({} | {} | syncCb={} rtPurge={}) — {} (+{} mip, freeBudget {}->{} MB, pendingEvict={} MB{}, budgetState={}) + RenderGraph pool purge (Local {}/{} MB ({}%), Shared {} MB, RAM ws={}MB priv={}MB, upscaler={}[{}], fg={})...",
				g_purgeTotalStages,
				a_triggerReason,
				dlssModeStr,
				g_onDisplaySettingChanged != nullptr,
				rtPurgeReady,
				g_purgeFlushedTextures ? "Gentle texture relief" : "Preserving textures (VRAM <88%)",
				purgeMipBoost,
				g_purgeOrigMinFreeBudget,
				g_purgeModifiedMinFree ? 0u : g_purgeOrigMinFreeBudget,
				pendingMB,
				clearedPending ? " [cleared]" : "",
				engBefore.valid ? static_cast<int>(engBefore.budgetState) : -1,
				vram.localUsageMB,
				vram.localBudgetMB,
				vram.localPct,
				vram.nonLocalUsageMB,
				ramBefore.workingSetMB,
				ramBefore.privateMB,
				g_purgeOrigUpscaler,
				g_purgeDlssInfo.UpscalerName(),
				g_purgeOrigFrameGen);
		}

		void FinishEmergencyPurgeLocked(std::uint64_t a_now) noexcept
		{
			g_purgeBoost.store(0, std::memory_order_relaxed);
			g_purgeActive.store(false, std::memory_order_release);
			g_panicBoost.store(0, std::memory_order_relaxed);
			if (g_purgeFlushedTextures) {
				WriteEngineSettingHook<std::uint32_t>("uiMinimumDecreasePerIterationScreenSize:Textures"sv, g_purgeOrigMinDecrease);
				g_purgeFlushedTextures = false;
			}
			if (g_purgeModifiedMinFree) {
				WriteEngineSettingHook<std::uint32_t>("uiMinimumFreeBudget:Textures"sv, g_purgeOrigMinFreeBudget);
				g_purgeModifiedMinFree = false;
			}
			if (g_purgeModifiedIgnoreBudget) {
				WriteEngineSettingHook<bool>("bIgnoreGPUBudget:Textures"sv, g_purgeOrigIgnoreBudget);
				g_purgeModifiedIgnoreBudget = false;
			} else {
				RestoreWatchdogIgnoreBudgetIfNeeded();
			}

			RefreshDecayGateLocked();

			g_purgeStage        = PurgeStage::Idle;
			g_purgeStageRtDone  = false;
			g_rtPurgeDoneSeq.store(g_rtPurgeReqSeq.load(std::memory_order_acquire), std::memory_order_release);
			g_lastPurgeFinishMs = a_now;
			g_consecutiveSlowTicks.store(0, std::memory_order_relaxed);
			if (g_purgeHadFrameGen) {
				const bool nvstHandlesFg = g_nvstfixShimActive.load(std::memory_order_acquire) &&
				                           !g_fsr3FgActiveCached.load(std::memory_order_acquire);
				if (!nvstHandlesFg) {
					// v3.3.7: Gently damp uploads (+34 MB/iter; eviction untouched) for 2.0s after Stage 4/4.
					g_fgDamperUntilMs.store(a_now + 2000ULL, std::memory_order_release);
				}
				g_purgeHadFrameGen = false;
			}

			const auto vram  = QueryDxgiVram();
			const auto ram   = QueryProcessRamMB();
			const auto eng   = ReadEngineBudgetSnapshot();
			const auto pools = GetPoolSnapshot();
			REX::INFO(
				"STQC: [EMERGENCY PURGE] Complete! Local {} -> {} MB (Budget {} MB, {}%) | Shared {} -> {} MB | RAM ws {}->{}MB priv {}->{}MB | d3d12ma={}/{}MB rg={}({}) sl={}({}) gm={}({}) | state={} pendingEvict={} MB | slSyncFree={}.",
				g_purgeStartLocalMB,
				vram.localUsageMB,
				vram.localBudgetMB,
				vram.localPct,
				g_purgeStartSharedMB,
				vram.nonLocalUsageMB,
				g_purgeStartRamWsMB,
				ram.workingSetMB,
				g_purgeStartRamPrivMB,
				ram.privateMB,
				pools.d3d12maBlockMB,
				pools.d3d12maAllocMB,
				pools.rgMB,
				pools.rgSlabs,
				pools.slMB,
				pools.slSlabs,
				pools.gpuMgrMB,
				pools.gpuMgrSlabs,
				eng.valid ? static_cast<int>(eng.budgetState) : -1,
				eng.valid ? (eng.pendingEvictBytes / (1024LL * 1024LL)) : 0LL,
				g_slSyncFreeCount.load(std::memory_order_relaxed));
		}

		// -------------------------------------------------------------------------
		// v2.1.1 Emergency GPU / VRAM / RenderGraph / Upscaler Purge (Hotkey F10 + Auto-Lockup)
		//
		// Recovers in-game from stuck 100% GPU / 1 FPS menu lockups without restarting:
		//  Stage 1: Flush all streamed textures (+6 mip, -2048 MB/iter) + bAlwaysRecompile:RenderGraph=1;
		//           wait until VRAM drops >=256 MB OR >=4 frames (completing iNumFlushReleaseFrames=3)
		//  Stage 2: Pulse uiUpscalingTechnique:Display (DLSS/FSR/XeSS -> CAS) or fRenderResolutionScaleFactor
		//           while VRAM is freshly cleared so stuck DLSS/RT heaps are destroyed & freed
		//  Stage 3: Restore upscaler + RenderGraph in clean Dedicated Local VRAM, hold briefly,
		//           then release texture flush so presets stream back smoothly.
		// -------------------------------------------------------------------------
		void PollEmergencyPurge(bool a_autoTrigger, std::uint64_t a_tickGap) noexcept
		{
			if (!g_dxgiReady.load(std::memory_order_acquire)) {
				return;
			}

			std::unique_lock lock{ g_purgeMutex, std::try_to_lock };
			if (!lock.owns_lock()) {
				return;
			}

			const auto now = NowMs();

			if (g_purgeStage == PurgeStage::Idle) {
				const std::int32_t vk = g_purgeHotkeyVK.load(std::memory_order_relaxed);
				if (g_isLoadingMenuOpen.load(std::memory_order_acquire)) {
					g_purgeKeyWasDown = vk > 0 && (GetAsyncKeyState(vk) & 0x8000) != 0;
					return;
				}

				// 1. Check manual hotkey (3s cooldown)
				if (vk > 0 && vk <= 255) {
					if (!IsGameWindowForeground()) {
						(void)GetAsyncKeyState(vk);
						g_purgeKeyWasDown = false;
					} else {
						const SHORT keyState   = GetAsyncKeyState(vk);
						const bool  isDown     = (keyState & 0x8000) != 0;
						const bool  trigger    = !g_purgeKeyWasDown && isDown;
						g_purgeKeyWasDown      = isDown;

						if (trigger && (g_lastPurgeFinishMs == 0 || (now - g_lastPurgeFinishMs) >= 3000ULL)) {
							char reasonBuf[32]{};
							std::snprintf(reasonBuf, sizeof(reasonBuf), "Hotkey VK=0x%X", static_cast<unsigned>(vk));
							StartEmergencyPurgeLocked(now, reasonBuf, false);
							return;
						}
					}
				}

				// 2. Check automatic lockup recovery (leaky-bucket slow-frame score >=4, strict 20s cooldown)
				// v3.3.7: Automatically suppressed when nvSTFix or Streamline > 2.2.0 is active so live
				// upscaler/FG teardown can never trigger memory leaks or CTDs (manual F10 remains available
				// in Safe Nudge mode).
				if (a_autoTrigger && g_autoPurgeOnLockup.load(std::memory_order_relaxed)) {
					if (IsStreamlinePurgeProtected()) {
						g_consecutiveSlowTicks.store(0, std::memory_order_relaxed);
						if (!g_autoPurgeSuppressLogged.exchange(true, std::memory_order_acq_rel)) {
							REX::INFO(
								"STQC: Auto Emergency Purge suppressed automatically because nvSTFix / Streamline > 2.2.0 is active (manual hotkey remains available in Safe Nudge mode).");
						}
					} else if (g_lastPurgeFinishMs == 0 || (now - g_lastPurgeFinishMs) >= 20000ULL) {
						StartEmergencyPurgeLocked(now, "Auto-Lockup >=4 slow frames"sv, true);
					}
				}
				return;
			}

			const auto elapsed = now - g_purgeStageStartMs;

			// Wait for any dispatched Main-Thread DisplaySettingSync callback (0x14083CF60) or
			// Render-Thread Deep VRAM Purge pass to finish before advancing stages.
			if (g_purgePendingMainTasks.load(std::memory_order_acquire) > 0u && elapsed < 4000ULL) {
				return;
			}
			if (IsRenderThreadPurgePending()) {
				if ((now - g_purgeRtWaitStartMs) < 3500ULL) {
					return;
				}
				// The tick owns the shared gate: this request cannot be executing.
				// Retire it before changing stages so it cannot run after the reset.
				g_rtPurgeDoneSeq.store(g_rtPurgeReqSeq.load(std::memory_order_acquire), std::memory_order_release);
				REX::WARN("STQC: Timed out waiting for render-thread purge; skipped this pass.");
			}

			++g_purgeStageTicks;

			if (g_purgeStage == PurgeStage::FlushingTextures) {
				const auto vram = QueryDxgiVram();
				const bool vramDropped =
					vram.valid &&
					g_purgeStartLocalMB > 256ULL &&
					(vram.localUsageMB + 256ULL <= g_purgeStartLocalMB);
				const bool fgBudgetReclaimed =
					vram.valid &&
					g_purgeStartBudgetMB > 0ULL &&
					(vram.localBudgetMB >= g_purgeStartBudgetMB + 200ULL);
				const bool fgVramCleared =
					vram.valid &&
					g_purgeStartLocalMB > 512ULL &&
					(vram.localUsageMB + 512ULL <= g_purgeStartLocalMB);

				// Ensure D3D12's 3-frame deferred release queue (iNumFlushReleaseFrames=3) has actually
				// freed memory BEFORE Stage 2 resets upscaler/RenderGraph.
				// When FG was turned off in Stage 1/4, wait until DXGI confirms FG actually released its
				// buffers (budget expands >=+200 MB or Local drops >=512 MB) before proceeding to Stage 2.
				bool flushReady = false;
				if (g_purgeModifiedFrameGen) {
					const bool fgCleared = fgBudgetReclaimed || fgVramCleared || (!g_purgeFlushedTextures && vramDropped);
					const std::uint64_t fgFallbackMs = g_purgeFlushedTextures ? 3500ULL : 1200ULL;
					flushReady =
						(elapsed >= 600ULL && g_purgeStageTicks >= 3u && fgCleared) ||
						(elapsed >= fgFallbackMs && g_purgeStageTicks >= 4u) ||
						(elapsed >= 6000ULL && g_purgeStageTicks >= 2u);
				} else {
					flushReady =
						(elapsed >= 600ULL && g_purgeStageTicks >= 2u && vramDropped) ||
						(elapsed >= 600ULL && g_purgeStageTicks >= 4u) ||
						(elapsed >= 2500ULL && g_purgeStageTicks >= 2u);
				}

				if (flushReady) {
					// v3.1.2 Pass 1: Run Render-Thread Deep Purge (GPU queue flush + DeferredRelease drain +
					// RenderGraphResourcePool::PurgeAll + zero-grace empty-slab destruction + residency hints)
					// BEFORE Stage 2 resets the upscaler so all freed texture/FG/RG slabs are reclaimed immediately.
					if (g_rtPurgeHookInstalled.load(std::memory_order_acquire) && !g_purgeStageRtDone) {
						g_purgeStageRtDone = true;
						RequestRenderThreadDeepPurge("Stage1->2", now);
						return;
					}

					const auto vramPostRt = QueryDxgiVram();
					std::uint32_t tempUpscaler = g_purgeOrigUpscaler;
					if (g_purgeUseSafeNudge) {
						// Safe Nudge (opt-in): rebuild RenderGraph/RT heaps without tearing down upscaler context.
						const float nudged = (g_purgeOrigResScale > 0.55f)
						                         ? std::clamp(g_purgeOrigResScale - 0.05f, 0.50f, 0.95f)
						                         : std::clamp(g_purgeOrigResScale + 0.05f, 0.55f, 1.00f);
						if (WriteDisplaySettingAndNotify<float>("fRenderResolutionScaleFactor:Display"sv, nudged)) {
							g_purgeModifiedResScale = true;
						}
					} else if (g_purgeOrigUpscaler > 2u) {
						// Switch DLSS/FSR2/FSR3/XeSS -> CAS (2) via OnDisplaySettingChanged to tear down
						// stuck upscaler context, reset temporal history, and invalidate RenderGraphs.
						if (WriteDisplaySettingAndNotify<std::uint32_t>("uiUpscalingTechnique:Display"sv, 2u)) {
							g_purgeModifiedUpscaler = true;
							tempUpscaler            = 2u;
						}
					} else if (g_purgeOrigResScale > 0.55f) {
						const float nudged = std::clamp(g_purgeOrigResScale - 0.05f, 0.50f, 0.95f);
						if (WriteDisplaySettingAndNotify<float>("fRenderResolutionScaleFactor:Display"sv, nudged)) {
							g_purgeModifiedResScale = true;
						}
					}

					g_purgeStage        = PurgeStage::ResettingUpscaler;
					g_purgeStageStartMs = now;
					g_purgeStageTicks   = 0;
					g_purgeStageRtDone  = false;

					REX::WARN(
						"STQC: [EMERGENCY PURGE] Stage 2/{} ({}) — Resetting upscaler/RT heaps in cleared VRAM (Local {}/{} MB ({}%), Shared {} MB | upscaler {} -> {}, fgOff={}, resScaleNudge={})...",
						g_purgeTotalStages,
						g_purgeUseSafeNudge ? "Safe Nudge" : "Full Reset",
						vramPostRt.localUsageMB,
						vramPostRt.localBudgetMB,
						vramPostRt.localPct,
						vramPostRt.nonLocalUsageMB,
						g_purgeOrigUpscaler,
						tempUpscaler,
						g_purgeModifiedFrameGen,
						g_purgeModifiedResScale);
				}
				return;
			}

			if (g_purgeStage == PurgeStage::ResettingUpscaler) {
				// v3.1.1: ALL temporal upscalers (DLSS=4, FSR2=8, FSR3=16, XeSS=32) use double-deferred
				// D3D12 destruction (render thread -> 3-frame GPU ring = 4 frames). Hold at least 5 ticks
				// so the old context is 100% destroyed before Stage 3 creates a fresh one (prevents XeSS 1.2
				// async-pipeline overlap and DLSS/FSR3 VRAM double-allocation).
				const bool isXeSS = (g_purgeOrigUpscaler == 32u);
				const bool needsExtendedDrain =
					g_purgeModifiedFrameGen ||
					g_purgeDlssInfo.optiScalerDetected ||
					(g_purgeOrigUpscaler > 2u);
				const std::uint64_t minStage2Ms    = isXeSS ? 1400ULL : (needsExtendedDrain ? 1000ULL : 600ULL);
				const std::uint32_t minStage2Ticks = needsExtendedDrain ? 5u : 2u;

				if ((elapsed >= minStage2Ms && g_purgeStageTicks >= minStage2Ticks) ||
				    (elapsed >= 3500ULL && g_purgeStageTicks >= 3u)) {
					// v3.1.2 Pass 2: Drain the destroyed upscaler/CAS RenderGraph slabs & reprioritize
					// surviving heaps right BEFORE Stage 3 recreates DLSS/FSR/XeSS in clean VRAM.
					if (g_rtPurgeHookInstalled.load(std::memory_order_acquire) && !g_purgeStageRtDone) {
						g_purgeStageRtDone = true;
						RequestRenderThreadDeepPurge("Stage2->3", now);
						return;
					}

					if (g_purgeModifiedUpscaler) {
						WriteDisplaySettingAndNotify<std::uint32_t>("uiUpscalingTechnique:Display"sv, g_purgeOrigUpscaler);
						g_purgeModifiedUpscaler = false;
					}
					if (g_purgeModifiedResScale) {
						WriteDisplaySettingAndNotify<float>("fRenderResolutionScaleFactor:Display"sv, g_purgeOrigResScale);
						g_purgeModifiedResScale = false;
					}
					if (!g_rtPurgeHookInstalled.load(std::memory_order_acquire)) {
						WriteEngineSettingHook<bool>("bAlwaysRecompile:RenderGraph"sv, g_purgeOrigRecompile);
					}

					const auto vram     = QueryDxgiVram();
					g_purgeStage        = PurgeStage::RestoringPipeline;
					g_purgeStageStartMs = now;
					g_purgeStageTicks   = 0;
					g_purgeStageRtDone  = false;

					REX::INFO(
						"STQC: [EMERGENCY PURGE] Stage 3/{} — Restored upscaler ({}[{}]) & RenderGraph in fresh VRAM (Local {}/{} MB ({}%), Shared {} MB | fgPendingRestore={}) — stabilizing before re-streaming textures...",
						g_purgeTotalStages,
						g_purgeOrigUpscaler,
						g_purgeDlssInfo.UpscalerName(),
						vram.localUsageMB,
						vram.localBudgetMB,
						vram.localPct,
						vram.nonLocalUsageMB,
						g_purgeModifiedFrameGen);
				}
				return;
			}

			if (g_purgeStage == PurgeStage::RestoringPipeline) {
				if (g_purgeHadFrameGen && a_tickGap >= 400ULL && a_tickGap < 10000ULL) {
					g_purgeFgHitchSeen = true;
				}
				if (elapsed >= 700ULL && g_purgeStageTicks >= 3u) {
					if (g_purgeModifiedFrameGen) {
						const auto vramPreFg = QueryDxgiVram();
						if (vramPreFg.valid && (vramPreFg.localUsageMB + 380ULL > vramPreFg.localBudgetMB)) {
							const std::uint64_t availMB =
								(vramPreFg.localBudgetMB > vramPreFg.localUsageMB)
									? (vramPreFg.localBudgetMB - vramPreFg.localUsageMB)
									: 0ULL;
							REX::WARN(
								"STQC: [EMERGENCY PURGE] Stage 4/4 VRAM advisory — Local {}/{} MB ({}%) leaves only {} MB free before FG (+~390 MB); background GPU apps may be shrinking DXGI budget.",
								vramPreFg.localUsageMB,
								vramPreFg.localBudgetMB,
								vramPreFg.localPct,
								availMB);
						}
						// Stage 4/4: Restore Frame Generation via OnDisplaySettingChanged while g_purgeBoost (+6 mip)
						// STILL holds textures low so DLSS-G / FSR3-FG allocates its swapchain/OF buffers
						// cleanly in cleared VRAM BEFORE textures stream back!
						WriteDisplaySettingAndNotify<std::uint32_t>("uiFrameGenerationTech:Display"sv, g_purgeOrigFrameGen);
						g_purgeModifiedFrameGen = false;

						const auto vram     = QueryDxgiVram();
						g_purgeStage        = PurgeStage::RestoringFrameGen;
						g_purgeStageStartMs = now;
						g_purgeStageTicks   = 0;
						g_purgeStageRtDone  = false;

						REX::INFO(
							"STQC: [EMERGENCY PURGE] Stage 4/4 — Restored Frame Generation ({}) in cleared VRAM (Local {}/{} MB ({}%), Shared {} MB) — holding textures briefly while FG settles...",
							g_purgeOrigFrameGen,
							vram.localUsageMB,
							vram.localBudgetMB,
							vram.localPct,
							vram.nonLocalUsageMB);
						return;
					}

					FinishEmergencyPurgeLocked(now);
				}
				return;
			}

			if (g_purgeStage == PurgeStage::RestoringFrameGen) {
				if (g_purgeHadFrameGen && a_tickGap >= 400ULL && a_tickGap < 10000ULL) {
					g_purgeFgHitchSeen = true;
				}
				// Hold textures low (1500 ms / 4 ticks) after restoring FG so optical flow & swapchain pacing lock cleanly.
				if ((elapsed >= 1500ULL && g_purgeStageTicks >= 4u) ||
				    (elapsed >= 3000ULL && g_purgeStageTicks >= 2u)) {
					if (g_purgeHadFrameGen && g_purgeFgHitchSeen && g_purgeFgRepulseCount < 1u) {
						const auto vram = QueryDxgiVram();
						// v3.1.2: Gate Stage 4b/4 strictly on real VRAM headroom (<94% & >=350 MB free).
						// When VRAM is saturated (>=94%), a >=400 ms tick is WDDM PCIe paging, NOT FG desync —
						// cycling SwapChain 0x142A2ED80 again under saturated VRAM fragments heaps and worsens demotion.
						const bool vramCleanForRepulse =
							vram.valid &&
							vram.localPct < 94ULL &&
							(vram.localUsageMB + 350ULL <= vram.localBudgetMB);
						if (vramCleanForRepulse) {
							++g_purgeFgRepulseCount;
							g_purgeFgHitchSeen = false;
							WriteDisplaySettingAndNotify<std::uint32_t>("uiFrameGenerationTech:Display"sv, 0u);

							g_purgeStage        = PurgeStage::RepulsingFrameGen;
							g_purgeStageStartMs = now;
							g_purgeStageTicks   = 0;
							g_purgeStageRtDone  = false;

							REX::WARN(
								"STQC: [EMERGENCY PURGE] Stage 4b/4 (Auto FG Re-Pulse) — Detected >=400 ms hitch during FG restore; cycling Frame Generation ({} -> 0 -> {}) in cleared VRAM (Local {}/{} MB ({}%))...",
								g_purgeOrigFrameGen,
								g_purgeOrigFrameGen,
								vram.localUsageMB,
								vram.localBudgetMB,
								vram.localPct);
							return;
						}
						REX::WARN(
							"STQC: [EMERGENCY PURGE] Skipping Stage 4b/4 FG Re-Pulse — VRAM is tight (Local {}/{} MB, {}%); avoiding extra SwapChain rebuild under WDDM pressure.",
							vram.localUsageMB,
							vram.localBudgetMB,
							vram.localPct);
					}
					FinishEmergencyPurgeLocked(now);
				}
				return;
			}

			if (g_purgeStage == PurgeStage::RepulsingFrameGen) {
				if ((elapsed >= 1000ULL && g_purgeStageTicks >= 4u) ||
				    (elapsed >= 3000ULL && g_purgeStageTicks >= 2u)) {
					WriteDisplaySettingAndNotify<std::uint32_t>("uiFrameGenerationTech:Display"sv, g_purgeOrigFrameGen);

					const auto vram     = QueryDxgiVram();
					g_purgeStage        = PurgeStage::RestoringFrameGen;
					g_purgeStageStartMs = now;
					g_purgeStageTicks   = 0;

					REX::INFO(
						"STQC: [EMERGENCY PURGE] Stage 4b/4 — Re-enabled Frame Generation ({}) in clean VRAM (Local {}/{} MB ({}%)) — settling before releasing textures...",
						g_purgeOrigFrameGen,
						vram.localUsageMB,
						vram.localBudgetMB,
						vram.localPct);
				}
			}
		}

		void RefreshMenuDecayCooldownFlag() noexcept
		{
			if (!g_menuLagFixEnabled.load(std::memory_order_relaxed) ||
			    g_menuDecayYielding.load(std::memory_order_acquire)) {
				g_menuDecayCooldownFlag = 0;
				return;
			}
			if (g_isMenuPaused.load(std::memory_order_acquire)) {
				g_menuDecayCooldownFlag = 1;
				return;
			}
			const auto resumeAt = g_resumeAtTickMs.load(std::memory_order_acquire);
			if (resumeAt != 0) {
				if (NowMs() < resumeAt) {
					g_menuDecayCooldownFlag = 1;
					return;
				}
				g_resumeAtTickMs.store(0, std::memory_order_release);
			}
			g_menuDecayCooldownFlag = 0;
		}

		[[nodiscard]] bool ShouldPauseStreamer() noexcept
		{
			if (!g_menuLagFixEnabled.load(std::memory_order_relaxed)) {
				return false;
			}
			// Never pause during LoadingMenu, MainMenu, PhotoMode, Emergency Purge, or under
			// VRAM pressure/panic/yield so eviction and scene transitions always run unimpeded.
			if (g_isLoadingMenuOpen.load(std::memory_order_acquire) ||
			    g_isMainMenuOpen.load(std::memory_order_acquire) ||
			    g_isPhotoModeOpen.load(std::memory_order_acquire) ||
			    g_purgeActive.load(std::memory_order_acquire) ||
			    g_vramHighPressure.load(std::memory_order_acquire) ||
			    g_menuDecayYielding.load(std::memory_order_acquire) ||
			    g_panicBoost.load(std::memory_order_relaxed) > 0) {
				return false;
			}
			// When the surgical SortLODs texture-decay hook is active, NEVER pause 3D preview
			// menus (Inventory, Data, Container, Barter, ShipBuilder, Chargen, Map, etc.) so
			// 3D previews continue upgrading smoothly to full resolution.
			// However, DO pause ScreenSizeBasedLOD during pure PauseMenu (ESC / System /
			// Settings) and its brief post-close cooldown: PauseMenu has no 3D previews and
			// temporarily disables DLSS/upscalers (e.g. 1280x800 -> 2560x1600), which otherwise
			// causes ScreenSizeBasedLOD to see 4x pixels behind the blurred menu and promote
			// ~1,000 world textures + meshes (+500-600 MiB VRAM spike) that immediately evict
			// again once the menu closes.
			if (g_menuDecayHookInstalled.load(std::memory_order_acquire)) {
				if (g_isPauseOnlyMenuOpen.load(std::memory_order_acquire)) {
					return true;
				}
				const auto pauseCooldownUntil = g_pauseOnlyCooldownUntilMs.load(std::memory_order_acquire);
				if (pauseCooldownUntil != 0) {
					if (NowMs() < pauseCooldownUntil) {
						return true;
					}
					g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
				}
				return false;
			}
			// Fallback legacy PauseMenu full-pause (used only if surgical SortLODs hook didn't match).
			if (g_isMenuPaused.load(std::memory_order_acquire)) {
				return true;
			}
			const auto resumeAt = g_resumeAtTickMs.load(std::memory_order_acquire);
			if (resumeAt != 0) {
				if (NowMs() < resumeAt) {
					return true;
				}
				g_resumeAtTickMs.store(0, std::memory_order_release);
			}
			return false;
		}

		void Hook_ScreenSizeBasedLOD_Tick(StreamerTickPayload* a_payload)
		{
			g_lastTickThreadId.store(GetCurrentThreadId(), std::memory_order_relaxed);
			const auto    tickNow        = NowMs();
			const auto    prevTick       = g_lastTickMs.exchange(tickNow, std::memory_order_relaxed);
			std::uint64_t lastTickGap    = 0;
			bool          autoPurgeReady = false;
			if (prevTick != 0 && tickNow > prevTick && g_dxgiReady.load(std::memory_order_acquire)) {
				const auto tickGap    = tickNow - prevTick;
				lastTickGap           = tickGap;
				const bool inLoading  = g_isLoadingMenuOpen.load(std::memory_order_acquire);
				const bool inMainMenu = g_isMainMenuOpen.load(std::memory_order_acquire);
				const bool inMenu     = g_isMenuPaused.load(std::memory_order_acquire);
				const bool worldReady = g_maxSeenHandle.load(std::memory_order_relaxed) >= 128u;

				// v3.0.4NV Leaky-bucket lockup detector:
				// Ignore MainMenu idle ticks (~16.6s), loading screens, open pause/inventory menus,
				// active Purges, and >=10s alt-tab/settings stalls.
				// A single 350-390 ms frame during a 1-3 FPS lockup no longer wipes the counter;
				// score increments on ticks >=280 ms (+2 if >=900 ms) and decays -1 only on healthy <120 ms ticks.
				if (inLoading || inMainMenu || inMenu || !worldReady || tickGap >= 10000ULL ||
				    g_purgeActive.load(std::memory_order_acquire)) {
					g_consecutiveSlowTicks.store(0, std::memory_order_relaxed);
				} else if (tickGap >= 280ULL) {
					const std::uint32_t add = (tickGap >= 900ULL) ? 2u : 1u;
					std::uint32_t       cur = g_consecutiveSlowTicks.load(std::memory_order_relaxed);
					std::uint32_t       nxt = 0;
					do {
						nxt = std::min<std::uint32_t>(cur + add, 8u);
					} while (!g_consecutiveSlowTicks.compare_exchange_weak(cur, nxt, std::memory_order_relaxed));
					if (nxt >= 4u) {
						autoPurgeReady = true;
					}
				} else if (tickGap < 120ULL) {
					std::uint32_t cur = g_consecutiveSlowTicks.load(std::memory_order_relaxed);
					while (cur > 0u &&
					       !g_consecutiveSlowTicks.compare_exchange_weak(cur, cur - 1u, std::memory_order_relaxed)) {
					}
				}

				if (tickGap >= 400ULL &&
				    !inLoading &&
				    !inMainMenu &&
				    worldReady &&
				    g_vramWatchdogDebugLog.load(std::memory_order_relaxed)) {
					const auto lastHitch = g_lastHitchLogMs.load(std::memory_order_relaxed);
					if (lastHitch == 0 || (tickNow - lastHitch) >= 2000ULL) {
						g_lastHitchLogMs.store(tickNow, std::memory_order_relaxed);
						const auto  vram = QueryDxgiVram();
						std::string menuSnap;
						{
							std::scoped_lock lock{ g_menuMutex };
							menuSnap = g_openPauseMenus.empty()
							               ? (g_lastOpenedMenuName.empty() ? "None" : ("closed:" + g_lastOpenedMenuName))
							               : g_lastOpenedMenuName;
						}
						REX::WARN(
							"STQC: HITCH DETECTED (tickGap={} ms, menu='{}', local={}/{} MB ({}%), shared={} MB, panic=+{})",
							tickGap,
							menuSnap,
							vram.localUsageMB,
							vram.localBudgetMB,
							vram.localPct,
							vram.nonLocalUsageMB,
							g_panicBoost.load(std::memory_order_relaxed));
					}
				}
			}

			const std::uint32_t tickMs32 = static_cast<std::uint32_t>(tickNow);
			g_smoothTickMs.store(tickMs32 ? tickMs32 : 1u, std::memory_order_relaxed);

			std::shared_lock gate{ g_streamerGate, std::try_to_lock };
			if (gate.owns_lock()) {
				HealCorruptPendingEvictFast(tickNow);
				PollVramWatchdog();
				PollEmergencyPurge(autoPurgeReady, lastTickGap);
				PollFgDamper(tickNow);
				RefreshMenuDecayCooldownFlag();
			}
			if (!gate.owns_lock() || ShouldPauseStreamer()) {
				if (gate.owns_lock()) {
					g_skippedTicks.fetch_add(1, std::memory_order_relaxed);
				}
				// CRITICAL: mirror the epilogue of 0x142A4BAE0 so the streamer's
				// active-task refcount stays balanced and shutdown never spins.
				if (a_payload && a_payload->activeTaskCount) {
					_InterlockedDecrement(a_payload->activeTaskCount);
				}
				return;
			}

			g_origScreenSizeTick(a_payload);
		}

		class MenuLagSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			static MenuLagSink& GetSingleton() noexcept
			{
				static MenuLagSink instance;
				return instance;
			}

			RE::BSEventNotifyControl ProcessEvent(
				const RE::MenuOpenCloseEvent& a_event,
				RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				const char* rawName = a_event.menuName.c_str();
				if (!rawName || rawName[0] == '\0') {
					return RE::BSEventNotifyControl::kContinue;
				}

				const std::string_view name{ rawName };
				if (name == "LoadingMenu"sv) {
					g_isLoadingMenuOpen.store(a_event.opening, std::memory_order_release);
					if (a_event.opening) {
						g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
					}
					return RE::BSEventNotifyControl::kContinue;
				}
				if (name == "MainMenu"sv) {
					g_isMainMenuOpen.store(a_event.opening, std::memory_order_release);
					if (a_event.opening) {
						g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
					}
					return RE::BSEventNotifyControl::kContinue;
				}
				if (name == "PhotoModeMenu"sv) {
					g_isPhotoModeOpen.store(a_event.opening, std::memory_order_release);
					if (a_event.opening) {
						g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
					}
					return RE::BSEventNotifyControl::kContinue;
				}

				const bool surgical = g_menuDecayHookInstalled.load(std::memory_order_acquire);
				if (surgical ? !IsDecayGuardedMenu(name) : !IsPauseOnlyMenu(name)) {
					return RE::BSEventNotifyControl::kContinue;
				}

				const bool dbg     = g_menuLagDebugLog.load(std::memory_order_relaxed);
				const bool enabled = g_menuLagFixEnabled.load(std::memory_order_relaxed);

				std::scoped_lock lock{ g_menuMutex };
				const bool       yielding = g_menuDecayYielding.load(std::memory_order_acquire);
				if (a_event.opening) {
					const bool wasEmpty = g_openPauseMenus.empty();
					g_openPauseMenus.emplace(name);
					g_lastOpenedMenuName.assign(name);
					g_isMenuPaused.store(true, std::memory_order_release);
					const bool pauseOnly = (g_openPauseMenus.size() == 1u) && (g_openPauseMenus.count("PauseMenu") != 0u);
					g_isPauseOnlyMenuOpen.store(pauseOnly, std::memory_order_release);
					if (IsHeavy3DPreviewMenu(name)) {
						g_is3DPreviewMenuOpen.store(true, std::memory_order_release);
					}
					g_resumeAtTickMs.store(0, std::memory_order_release);
					g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
					if (surgical && enabled) {
						g_menuDecayCooldownFlag = yielding ? 0 : 1;
					}
					if (wasEmpty) {
						g_skippedTicks.store(0, std::memory_order_relaxed);
						g_menuDecaySessionStart = ReadMenuDecayPreservedCount();
						if (dbg && enabled) {
							const auto vram = QueryDxgiVram();
							if (surgical) {
								if (yielding) {
									REX::DEBUG(
										"STQC: MenuDecayFix bypassed while yielding under VRAM pressure (opened '{}' | local={}/{} MB ({}%), shared={} MB).",
										name,
										vram.localUsageMB,
										vram.localBudgetMB,
										vram.localPct,
										vram.nonLocalUsageMB);
								} else if (pauseOnly) {
									REX::DEBUG(
										"STQC: MenuDecayFix paused ScreenSizeBasedLOD during '{}' (blocking upscaler-off native-res texture/mesh upgrades | local={}/{} MB ({}%), shared={} MB).",
										name,
										vram.localUsageMB,
										vram.localBudgetMB,
										vram.localPct,
										vram.nonLocalUsageMB);
								} else {
									REX::DEBUG(
										"STQC: MenuDecayFix preserving world textures (opened '{}' | local={}/{} MB ({}%), shared={} MB).",
										name,
										vram.localUsageMB,
										vram.localBudgetMB,
										vram.localPct,
										vram.nonLocalUsageMB);
								}
							} else {
								REX::DEBUG(
									"STQC: MenuLagFix (fallback) paused ScreenSizeBasedLOD (opened '{}' | local={}/{} MB ({}%), shared={} MB).",
									name,
									vram.localUsageMB,
									vram.localBudgetMB,
									vram.localPct,
									vram.nonLocalUsageMB);
							}
						}
					}
				} else {
					const bool wasPauseOnly = g_isPauseOnlyMenuOpen.load(std::memory_order_relaxed);
					g_openPauseMenus.erase(std::string{ name });
					const bool pauseOnly = (g_openPauseMenus.size() == 1u) && (g_openPauseMenus.count("PauseMenu") != 0u);
					g_isPauseOnlyMenuOpen.store(pauseOnly, std::memory_order_release);
					bool any3DPreview = false;
					for (const auto& openName : g_openPauseMenus) {
						if (IsHeavy3DPreviewMenu(openName)) {
							any3DPreview = true;
							break;
						}
					}
					g_is3DPreviewMenuOpen.store(any3DPreview, std::memory_order_release);
					if (g_openPauseMenus.empty()) {
						const auto cooldown = g_menuCooldownMs.load(std::memory_order_relaxed);
						if (cooldown > 0 && !yielding) {
							const auto untilMs = NowMs() + cooldown;
							g_resumeAtTickMs.store(untilMs, std::memory_order_release);
							if (surgical && enabled) {
								g_menuDecayCooldownFlag = 1;
								if (wasPauseOnly && name == "PauseMenu"sv) {
									g_pauseOnlyCooldownUntilMs.store(untilMs, std::memory_order_release);
								} else {
									g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
								}
							}
						} else {
							g_resumeAtTickMs.store(0, std::memory_order_release);
							g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
							g_menuDecayCooldownFlag = 0;
						}
						g_isMenuPaused.store(false, std::memory_order_release);
						// Refresh DXGI budget/usage immediately on menu close so Hook_QueryGpuMemoryStats
						// never injects a stale pre-close menu spike into gameplay frames.
						const auto vram          = QueryDxgiVram();
						const bool nvstHandlesFg = g_nvstfixShimActive.load(std::memory_order_acquire) &&
						                           !g_fsr3FgActiveCached.load(std::memory_order_acquire);
						const bool vramPressured = g_vramHighPressure.load(std::memory_order_acquire) ||
						                           g_panicBoost.load(std::memory_order_relaxed) > 0 ||
						                           g_lastEngBudgetState.load(std::memory_order_relaxed) == 3;
						if (g_dlssFgActiveCached.load(std::memory_order_acquire) &&
						    !nvstHandlesFg &&
						    !vramPressured &&
						    !g_purgeActive.load(std::memory_order_acquire)) {
							// v3.3.7: Gently damp texture uploads (+34 MB/iter; eviction untouched) for 1.2s
							// while standalone FG / FSR3-FG settles after closing menus.
							g_fgDamperUntilMs.store(NowMs() + 1200ULL, std::memory_order_release);
						}
						if (dbg && enabled) {
							if (surgical) {
								const auto preserved = ReadMenuDecayPreservedCount() - g_menuDecaySessionStart;
								const auto skipped   = g_skippedTicks.load(std::memory_order_relaxed);
								REX::DEBUG(
									"STQC: MenuDecayFix releasing guard after {} ms cooldown (closed '{}', skipped {} ticks, preserved {} checks | local={}/{} MB ({}%), shared={} MB).",
									yielding ? 0u : cooldown,
									name,
									skipped,
									preserved,
									vram.localUsageMB,
									vram.localBudgetMB,
									vram.localPct,
									vram.nonLocalUsageMB);
							} else {
								REX::DEBUG(
									"STQC: MenuLagFix (fallback) resuming after {} ms cooldown (closed '{}', skipped {} ticks | local={}/{} MB ({}%), shared={} MB).",
									cooldown,
									name,
									g_skippedTicks.load(std::memory_order_relaxed),
									vram.localUsageMB,
									vram.localBudgetMB,
									vram.localPct,
									vram.nonLocalUsageMB);
							}
						}
					}
				}

				return RE::BSEventNotifyControl::kContinue;
			}
		};

		[[nodiscard]] bool VerifyBytes(std::uintptr_t a_addr, std::span<const std::uint8_t> a_expected) noexcept
		{
			return std::memcmp(reinterpret_cast<const void*>(a_addr), a_expected.data(), a_expected.size()) == 0;
		}

		// Writes a 5-byte near CALL (0xE8) or JMP (0xE9) from a_site to a_stub, padding remaining bytes with NOPs (0x90).
		[[nodiscard]] bool WriteRel5WithNops(std::uint8_t a_opcode, std::uintptr_t a_site, std::size_t a_totalLen, std::uintptr_t a_stub)
		{
			const auto rel = static_cast<std::intptr_t>(a_stub) - static_cast<std::intptr_t>(a_site + 5);
			if (rel < INT32_MIN || rel > INT32_MAX) {
				REX::ERROR("STQC: Trampoline stub out of +-2GB range (site=0x{:X}, stub=0x{:X}).", a_site, a_stub);
				return false;
			}

			std::array<std::uint8_t, 32> patch;
			if (a_totalLen < 5 || a_totalLen > patch.size()) {
				return false;
			}
			patch.fill(0x90);
			patch[0] = a_opcode;
			const auto rel32 = static_cast<std::int32_t>(rel);
			std::memcpy(patch.data() + 1, &rel32, sizeof(rel32));

			return REL::WriteSafe(a_site, patch.data(), a_totalLen);
		}

		[[nodiscard]] bool WriteCall5WithNops(std::uintptr_t a_site, std::size_t a_totalLen, std::uintptr_t a_stub)
		{
			return WriteRel5WithNops(0xE8, a_site, a_totalLen, a_stub);
		}

		[[nodiscard]] bool WriteJmp5WithNops(std::uintptr_t a_site, std::size_t a_totalLen, std::uintptr_t a_stub)
		{
			return WriteRel5WithNops(0xE9, a_site, a_totalLen, a_stub);
		}

		[[nodiscard]] std::uintptr_t EmitToTrampoline(const CodeBuf& a_buf)
		{
			auto* mem = REL::GetTrampoline().allocate(a_buf.bytes.size());
			if (!mem) {
				return 0;
			}
			std::memcpy(mem, a_buf.bytes.data(), a_buf.bytes.size());
			return reinterpret_cast<std::uintptr_t>(mem);
		}

		// Only for verified 5-byte direct calls/jumps. Publish before redirecting the site.
		template <class Fn>
		Fn OriginalTarget(std::uintptr_t a_site) noexcept
		{
			std::int32_t displacement;
			std::memcpy(&displacement, reinterpret_cast<const void*>(a_site + 1), sizeof(displacement));
			return reinterpret_cast<Fn>(a_site + 5 + displacement);
		}

		bool InstallSmartCapCaptureHooks(std::uintptr_t a_base)
		{
			static constexpr std::uint8_t kTableLoad[] = {
				0x48, 0x8B, 0x2D, 0x46, 0x23, 0x7B, 0x03
			};
			static_assert(0x02A488DB + sizeof(kTableLoad) + 0x037B2346 == kRvaTexBlockTable);
			static constexpr std::uint8_t kHandleLimit[] = {
				0x48, 0x8B, 0x45, 0x38, 0x48, 0xC1, 0xE8, 0x17, 0x25, 0xFF, 0xFF, 0x7F, 0x00
			};
			static constexpr std::uint8_t kSlotMap[] = {
				0x48, 0x8B, 0x45, 0x20, 0x83, 0xE1, 0x3F, 0x49, 0xC1, 0xE9, 0x06
			};
			static constexpr std::uint8_t kBlockLoad[] = {
				0x48, 0x8B, 0x45, 0x48, 0x44, 0x8B, 0xC1, 0x4A, 0x8B, 0x14, 0xC8
			};
			static constexpr std::uint8_t kExpBA2Commit[] = { 0xE8, 0x43, 0x8C, 0x43, 0x00 };  // call 0x1428FAF60
			static constexpr std::uint8_t kExpBind1[]     = { 0xE8, 0x58, 0xF4, 0x10, 0x00 };  // call 0x142A087B0
			static constexpr std::uint8_t kExpBind2[]     = { 0xE8, 0xA3, 0xF1, 0x10, 0x00 };  // call 0x142A087B0

			const auto addrBA2   = a_base + kRvaBA2CommitCall;
			const auto addrBind1 = a_base + kRvaBindTexCall1;
			const auto addrBind2 = a_base + kRvaBindTexCall2;

			if (!VerifyBytes(a_base + 0x02A488DB, kTableLoad) ||
			    !VerifyBytes(a_base + 0x02A48931, kHandleLimit) ||
			    !VerifyBytes(a_base + 0x02A48961, kSlotMap) ||
			    !VerifyBytes(a_base + 0x02A48985, kBlockLoad) ||
			    !VerifyBytes(addrBA2, kExpBA2Commit) ||
			    !VerifyBytes(addrBind1, kExpBind1) ||
			    !VerifyBytes(addrBind2, kExpBind2)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for SmartCap capture hooks — falling back to uniform offset mode.");
				return false;
			}

			{
				std::unique_lock lock{ g_ba2MapMutex };
				g_ba2MetaByTexId.reserve(16384);
			}

			g_origBA2Commit    = OriginalTarget<BA2CommitFn>(addrBA2);
			g_origBindTexDesc1 = OriginalTarget<BindTexDescFn>(addrBind1);
			g_origBindTexDesc2 = OriginalTarget<BindTexDescFn>(addrBind2);
			auto& tramp   = REL::GetTrampoline();
			const auto o0 = tramp.write_call<5>(addrBA2, &Hook_BA2Commit);
			const auto o1 = tramp.write_call<5>(addrBind1, &Hook_BindTexDesc1);
			const auto o2 = tramp.write_call<5>(addrBind2, &Hook_BindTexDesc2);

			if (!o0 || !o1 || !o2) {
				REX::ERROR("STQC: Failed to install SmartCap capture CALL5 hooks.");
				return false;
			}

			REX::INFO("STQC: Installed v2.0 SmartCap capture hooks (BA2Commit @ 0x{:X}, BindTexDesc @ 0x{:X}).", o0, o1);
			return true;
		}

		bool InstallBSResIdHook(std::uintptr_t a_base)
		{
			// VCOCore validates the first 16 bytes of Address Library ID 137049
			// before binding tattoo materials. Check the game's virtual Data path
			// as well as loaded modules: SFSE can initialize STQC before VCO.
			std::error_code ec;
			if (GetModuleHandleW(L"VCOCore.dll") ||
			    std::filesystem::is_regular_file(ModulePath().parent_path() / L"Data\\SFSE\\Plugins\\VCOCore.dll", ec)) {
				REX::INFO("STQC: VCOCore detected; using BA2 and loose DDS signage indexing to preserve tattoo materials.");
				return false;
			}

			// Exact 13-byte prologue of BSResource::ID::GenerateFromPath (0x1427D7580):
			//   push rbx; push rdi; push r12; push r13; push r15; sub rsp, 30h
			static constexpr std::uint8_t kExpPrologue[] = {
				0x40, 0x53,
				0x57,
				0x41, 0x54,
				0x41, 0x55,
				0x41, 0x57,
				0x48, 0x83, 0xEC, 0x30
			};

			const auto addr = a_base + kRvaBSResIdGen;
			if (!VerifyBytes(addr, kExpPrologue)) {
				REX::WARN("STQC: BSResource::ID::GenerateFromPath signature mismatch; using BA2 and loose DDS signage indexing.");
				return false;
			}

			// 1. Original-call trampoline: 13 stolen bytes + JMP rel32 -> addr + 13
			CodeBuf origBuf;
			origBuf.bytes.insert(origBuf.bytes.end(), std::begin(kExpPrologue), std::end(kExpPrologue));
			origBuf.emit({ 0xE9 });
			const auto origJmpDispPos = origBuf.bytes.size();
			origBuf.emitI32(0);

			auto* origMem = REL::GetTrampoline().allocate(origBuf.bytes.size());
			if (!origMem) {
				REX::ERROR("STQC: Failed to allocate trampoline space for BSResIdGen orig stub.");
				return false;
			}
			const auto pOrigStub = reinterpret_cast<std::uintptr_t>(origMem);
			const auto relBack   = static_cast<std::intptr_t>(addr + sizeof(kExpPrologue)) -
			                       static_cast<std::intptr_t>(pOrigStub + origJmpDispPos + 4);
			if (relBack < INT32_MIN || relBack > INT32_MAX) {
				REX::ERROR("STQC: BSResIdGen orig stub out of +-2GB range.");
				return false;
			}
			const auto relBack32 = static_cast<std::int32_t>(relBack);
			std::memcpy(origBuf.bytes.data() + origJmpDispPos, &relBack32, sizeof(relBack32));
			std::memcpy(origMem, origBuf.bytes.data(), origBuf.bytes.size());

			// 2. Entry redirect stub in trampoline: FF 25 00 00 00 00 <u64 &Hook_BSResIdGen>
			CodeBuf entryBuf;
			entryBuf.emit({ 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 });
			entryBuf.emitU64(reinterpret_cast<std::uint64_t>(&Hook_BSResIdGen));
			const auto pEntryStub = EmitToTrampoline(entryBuf);
			if (!pEntryStub) {
				REX::ERROR("STQC: Failed to allocate trampoline space for BSResIdGen entry stub.");
				return false;
			}

			// Publish g_origBSResIdGen BEFORE patching entry so concurrent threads always see valid target
			g_origBSResIdGen = reinterpret_cast<BSResIdGenFn>(pOrigStub);
			if (!WriteJmp5WithNops(addr, sizeof(kExpPrologue), pEntryStub)) {
				REX::ERROR("STQC: Failed to patch BSResource::ID::GenerateFromPath at 0x{:X}.", addr);
				return false;
			}

			REX::INFO("STQC: Installed v2.0 Signage1K live path hook (BSResIdGen @ 0x{:X} -> stub 0x{:X}).", addr, pEntryStub);
			return true;
		}

		bool InstallDegradeHooks(std::uintptr_t a_base)
		{
			// 1. Verify exact bytes of all 4 patch points BEFORE touching any memory.
			static constexpr std::uint8_t kExpCalc1[] = {
				0x0F, 0xB6, 0x47, 0x01,        // movzx eax, byte ptr [rdi+1]
				0x66, 0x3B, 0xC1,              // cmp ax, cx
				0x66, 0x0F, 0x43, 0xC1,        // cmovae ax, cx
				0x0F, 0xB7, 0xF8               // movzx edi, ax
			};
			static constexpr std::uint8_t kExpCalc2ForceJmp[] = {
				0xEB, 0x5C                     // jmp 0x142A489FE
			};
			static constexpr std::uint8_t kExpCalc2[] = {
				0x42, 0x0F, 0xB6, 0x84, 0x82, 0x01, 0x03, 0x00, 0x00,  // movzx eax, byte ptr [rdx+r8*4+301h]
				0x66, 0x3B, 0xC8,                                      // cmp cx, ax
				0x66, 0x0F, 0x43, 0xC8,                                // cmovae cx, ax
				0x0F, 0xB7, 0xC9                                       // movzx ecx, cx
			};
			static constexpr std::uint8_t kExpCalc2EarlyBreak[] = {
				0x41, 0x3B, 0xCC,              // cmp ecx, r12d (r12d == 3)
				0x7D, 0x3D                     // jge 0x142A48B15 (aborts UpgradeTextures loop!)
			};
			static constexpr std::uint8_t kExpCalc3[] = {
				0x46, 0x0F, 0xB6, 0x8C, 0x82, 0x01, 0x03, 0x00, 0x00,  // movzx r9d, byte ptr [rdx+r8*4+301h]
				0x66, 0x44, 0x3B, 0xC9,                                // cmp r9w, cx
				0x41, 0x0F, 0xB7, 0xC1,                                // movzx eax, r9w
				0x66, 0x0F, 0x43, 0xC1,                                // cmovae ax, cx
				0x0F, 0xB7, 0xC8                                       // movzx ecx, ax
			};

			const auto addrCalc1           = a_base + kRvaCalc1Clamp;
			const auto addrCalc2ForceJmp   = a_base + kRvaCalc2ForceJmp;
			const auto addrCalc2           = a_base + kRvaCalc2Clamp;
			const auto addrCalc2EarlyBreak = a_base + kRvaCalc2EarlyBreak;
			const auto addrCalc3           = a_base + kRvaCalc3Clamp;

			if (!VerifyBytes(addrCalc1, kExpCalc1) ||
			    !VerifyBytes(addrCalc2ForceJmp, kExpCalc2ForceJmp) ||
			    !VerifyBytes(addrCalc2, kExpCalc2) ||
			    !VerifyBytes(addrCalc2EarlyBreak, kExpCalc2EarlyBreak) ||
			    !VerifyBytes(addrCalc3, kExpCalc3)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for DegradeLevel_Calc1/2/3 — skipping native degrade hooks (fallback INI mode).");
				return false;
			}

			const auto helperAddr = reinterpret_cast<std::uint64_t>(&ComputeSmartDegrade);

			// --- Stub 1 (DegradeLevel_Calc1): edi = ComputeSmartDegrade([caller_rsp+0x68], cx, [rdi+1]) ---
			// Stack: return + five GPR pushes + shadow = 0x50, plus the aligned XMM/RCX save area.
			CodeBuf stub1;
			stub1.preserveVolatiles(false, true);
			stub1.emit({ 0x52 });                                            // push rdx (live currentDegrade)
			stub1.emit({ 0x41, 0x50 });                                      // push r8
			stub1.emit({ 0x41, 0x51 });                                      // push r9
			stub1.emit({ 0x41, 0x52 });                                      // push r10
			stub1.emit({ 0x41, 0x53 });                                      // push r11
			stub1.emit({ 0x48, 0x83, 0xEC, 0x20 });                          // sub rsp, 20h
			stub1.emit({ 0x44, 0x0F, 0xB6, 0x47, 0x01 });                    // movzx r8d, byte ptr [rdi+1]
			stub1.emit({ 0x0F, 0xB7, 0xD1 });                                // movzx edx, cx
			stub1.emit({ 0x8B, 0x8C, 0x24 });
			stub1.emitI32(0x68 + 0x50 + CodeBuf::kCalc1Space);
			stub1.emit({ 0x48, 0xB8 });                                      // movabs rax, &ComputeSmartDegrade
			stub1.emitU64(helperAddr);
			stub1.emit({ 0xFF, 0xD0 });                                      // call rax
			stub1.emit({ 0x89, 0xC7 });                                      // mov edi, eax
			stub1.emit({ 0x48, 0x83, 0xC4, 0x20 });                          // add rsp, 20h
			stub1.emit({ 0x41, 0x5B });                                      // pop r11
			stub1.emit({ 0x41, 0x5A });                                      // pop r10
			stub1.emit({ 0x41, 0x59 });                                      // pop r9
			stub1.emit({ 0x41, 0x58 });                                      // pop r8
			stub1.emit({ 0x5A });                                            // pop rdx
			stub1.preserveVolatiles(true, true);
			stub1.emit({ 0xC3 });                                            // ret

			// --- Stub 2 (DegradeLevel_Calc2): ecx = ComputeSmartDegrade([r10], cx, [rdx+r8*4+301h]) ---
			CodeBuf stub2;
			stub2.preserveVolatiles(false, false);
			stub2.emit({ 0x52 });                                                        // push rdx
			stub2.emit({ 0x41, 0x50 });                                                  // push r8
			stub2.emit({ 0x41, 0x51 });                                                  // push r9
			stub2.emit({ 0x41, 0x52 });                                                  // push r10
			stub2.emit({ 0x41, 0x53 });                                                  // push r11
			stub2.emit({ 0x48, 0x83, 0xEC, 0x20 });                                      // sub rsp, 20h
			stub2.emit({ 0x46, 0x0F, 0xB6, 0x84, 0x82, 0x01, 0x03, 0x00, 0x00 });        // movzx r8d, byte ptr [rdx+r8*4+301h]
			stub2.emit({ 0x0F, 0xB7, 0xD1 });                                            // movzx edx, cx
			stub2.emit({ 0x41, 0x8B, 0x0A });                                            // mov ecx, dword ptr [r10]
			stub2.emit({ 0x48, 0xB8 });                                                  // movabs rax, &ComputeSmartDegrade
			stub2.emitU64(helperAddr);
			stub2.emit({ 0xFF, 0xD0 });                                                  // call rax
			stub2.emit({ 0x89, 0xC1 });                                                  // mov ecx, eax
			stub2.emit({ 0x48, 0x83, 0xC4, 0x20 });                                      // add rsp, 20h
			stub2.emit({ 0x41, 0x5B });                                                  // pop r11
			stub2.emit({ 0x41, 0x5A });                                                  // pop r10
			stub2.emit({ 0x41, 0x59 });                                                  // pop r9
			stub2.emit({ 0x41, 0x58 });                                                  // pop r8
			stub2.emit({ 0x5A });                                                        // pop rdx
			stub2.preserveVolatiles(true, false);
			stub2.emit({ 0xC3 });                                                        // ret

			// --- Stub 3 (DegradeLevel_Calc3): r9d = maxDeg; ecx = ComputeSmartDegrade((r9d<<6)|r8d, cx, maxDeg) ---
			CodeBuf stub3;
			stub3.preserveVolatiles(false, false);
			stub3.emit({ 0x52 });                                                        // push rdx
			stub3.emit({ 0x41, 0x50 });                                                  // push r8
			stub3.emit({ 0x41, 0x52 });                                                  // push r10
			stub3.emit({ 0x41, 0x53 });                                                  // push r11
			stub3.emit({ 0x48, 0x83, 0xEC, 0x28 });                                      // sub rsp, 28h (4 pushes+call+0x28 = 80 -> 16-aligned!)
			stub3.emit({ 0x41, 0xC1, 0xE1, 0x06 });                                      // shl r9d, 6
			stub3.emit({ 0x45, 0x09, 0xC1 });                                            // or r9d, r8d  -> r9d = handle
			stub3.emit({ 0x46, 0x0F, 0xB6, 0x84, 0x82, 0x01, 0x03, 0x00, 0x00 });        // movzx r8d, byte ptr [rdx+r8*4+301h]
			stub3.emit({ 0x44, 0x89, 0x44, 0x24, 0x20 });                                // mov dword ptr [rsp+20h], r8d (save maxDeg)
			stub3.emit({ 0x0F, 0xB7, 0xD1 });                                            // movzx edx, cx
			stub3.emit({ 0x44, 0x89, 0xC9 });                                            // mov ecx, r9d
			stub3.emit({ 0x48, 0xB8 });                                                  // movabs rax, &ComputeSmartDegrade
			stub3.emitU64(helperAddr);
			stub3.emit({ 0xFF, 0xD0 });                                                  // call rax
			stub3.emit({ 0x89, 0xC1 });                                                  // mov ecx, eax
			stub3.emit({ 0x44, 0x8B, 0x4C, 0x24, 0x20 });                                // mov r9d, dword ptr [rsp+20h] (restore maxDeg)
			stub3.emit({ 0x48, 0x83, 0xC4, 0x28 });                                      // add rsp, 28h
			stub3.emit({ 0x41, 0x5B });                                                  // pop r11
			stub3.emit({ 0x41, 0x5A });                                                  // pop r10
			stub3.emit({ 0x41, 0x58 });                                                  // pop r8
			stub3.emit({ 0x5A });                                                        // pop rdx
			stub3.preserveVolatiles(true, false);
			stub3.emit({ 0xC3 });                                                        // ret

			const auto pStub1 = EmitToTrampoline(stub1);
			const auto pStub2 = EmitToTrampoline(stub2);
			const auto pStub3 = EmitToTrampoline(stub3);
			if (!pStub1 || !pStub2 || !pStub3) {
				REX::ERROR("STQC: Failed to allocate trampoline space for DegradeLevel stubs.");
				return false;
			}

			// Route bIgnoreGPUBudget force-mip0 jump (0x142A489A0) through 0x142A489EB too
			// so user presets remain strictly respected even if Ignore Limit is enabled.
			static constexpr std::uint8_t kPatchedForceJmp[] = { 0xEB, 0x49 };
			// CRITICAL for SmartCap + Signage1K:
			// Neutralize vanilla's monotonic early-break (0x142A48AD6: jge 0x142A48B15 when desired >= 3).
			// With SmartCap, a large 4K wall capped to desired=3 precedes smaller 1K signage/kiosks
			// (desired=0/1) in the screenSize-sorted list; breaking on the first desired>=3 starved
			// every smaller and protected texture behind it!
			static constexpr std::uint8_t kNop2[] = { 0x90, 0x90 };

			if (!WriteCall5WithNops(addrCalc1, sizeof(kExpCalc1), pStub1) ||
			    !WriteCall5WithNops(addrCalc2, sizeof(kExpCalc2), pStub2) ||
			    !WriteCall5WithNops(addrCalc3, sizeof(kExpCalc3), pStub3) ||
			    !REL::WriteSafe(addrCalc2ForceJmp, std::span<const std::uint8_t>{ kPatchedForceJmp }) ||
			    !REL::WriteSafe(addrCalc2EarlyBreak + 3, std::span<const std::uint8_t>{ kNop2 })) {
				// WriteSafe can return false after copying bytes if protection restore fails.
				const auto restore = [](std::uintptr_t site, std::span<const std::uint8_t> original) {
					if (!VerifyBytes(site, original) && !REL::WriteSafe(site, original)) {
						REX::ERROR("STQC: DegradeLevel rollback failed at 0x{:X}.", site);
					}
				};
				restore(addrCalc2EarlyBreak, kExpCalc2EarlyBreak);
				restore(addrCalc2ForceJmp, kExpCalc2ForceJmp);
				restore(addrCalc3, kExpCalc3);
				restore(addrCalc2, kExpCalc2);
				restore(addrCalc1, kExpCalc1);
				REX::ERROR("STQC: DegradeLevel installation failed; attempted rollback.");
				return false;
			}

			REX::INFO("STQC: Installed v2.0 SmartCap DegradeLevel_Calc1/2/3 + NoEarlyBreak hooks (stubs @ 0x{:X}, 0x{:X}, 0x{:X}).",
				pStub1, pStub2, pStub3);
			return true;
		}

		// -------------------------------------------------------------------------
		// Surgical Menu Texture Decay Fix (0x142A481AD in SortLODs texture callback)
		//
		// Root cause of Starfield's 1 FPS menu bug:
		//   Bethesda's mesh sort callback (0x142A4CB40) checks LODState->bMenuOpen (+0x38C3)
		//   and skips decaying lastSeenIter < currentIter while a menu is open.
		//   Bethesda omitted that exact check from the texture sort callback (0x142A48160),
		//   so opening Pause/Data/Inventory/Starmap/Container menus decays every world texture
		//   to screenSize = 0.0f -> mass DegradeTextures -> D3D12MA double allocation + GPU
		//   fence free delay -> VRAM spike -> WDDM PCIe paging (1 FPS) + re-upload storm on close.
		//
		// Fix:
		//   Restore the missing bMenuOpen (+0x38C3) check (plus STQC's short post-close cooldown
		//   flag so the first 1-3 frames after closing a menu finish their GPU readback) without
		//   pausing ScreenSizeBasedLOD — so 3D menu previews (spacesuits, planets, weapons) still
		//   upgrade to full 4K while world textures preserve their pre-menu priority.
		// -------------------------------------------------------------------------
		bool InstallMenuDecayFixHook(std::uintptr_t a_base)
		{
			// 1. Verify CheckBudget::Tick writes bMenuOpen at LODState+0x38C3
			static constexpr std::uint8_t kExpCheckBudgetMenu[] = {
				0x41, 0x8B, 0x80, 0xCC, 0x38, 0x00, 0x00,        // mov eax, dword ptr [r8+38CCh]
				0x85, 0xC0,                                      // test eax, eax
				0x90,                                            // nop
				0x0F, 0x95, 0xC0,                                // setne al
				0x49, 0x83, 0xB8, 0xA0, 0x38, 0x00, 0x00, 0x00,  // cmp qword ptr [r8+38A0h], 0
				0x41, 0x88, 0x80, 0xC3, 0x38, 0x00, 0x00         // mov byte ptr [r8+38C3h], al
			};

			// 2. Verify SortLODs texture callback at 0x142A481AD..0x142A481CC (32 bytes)
			static constexpr std::uint8_t kExpSortTexDecay[] = {
				0x8B, 0x41, 0x08,                    // +0x00: mov eax, dword ptr [rcx+8]
				0x41, 0x39, 0x42, 0x04,              // +0x03: cmp dword ptr [r10+4], eax
				0x72, 0x14,                          // +0x07: jb  0x142A481CA
				0xC5, 0xF8, 0x2F, 0xCE,              // +0x09: vcomiss xmm1, xmm6
				0x76, 0x0E,                          // +0x0D: jbe 0x142A481CA
				0xC4, 0xC1, 0x7A, 0x10, 0x42, 0x08,  // +0x0F: vmovss xmm0, dword ptr [r10+8]
				0xC5, 0xFA, 0x5E, 0xC9,              // +0x15: vdivss xmm1, xmm0, xmm1
				0xC5, 0xF2, 0x5F, 0xF6,              // +0x19: vmaxss xmm6, xmm1, xmm6
				0x48, 0x8B, 0x09                     // +0x1D: mov rcx, qword ptr [rcx]
			};

			const auto addrCheckBudget = a_base + kRvaCheckBudgetMenu;
			const auto addrPatch       = a_base + kRvaSortTexDecay;

			if (!VerifyBytes(addrCheckBudget, kExpCheckBudgetMenu) ||
			    !VerifyBytes(addrPatch, kExpSortTexDecay)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for surgical MenuDecayFix (0x142A481AD) — falling back to legacy PauseMenu pause.");
				return false;
			}

			const auto addrContinueValid = addrPatch + 0x09;  // 0x142A481B6: vcomiss xmm1, xmm6
			const auto addrDecayZero     = addrPatch + 0x1D;  // 0x142A481CA: mov rcx, qword ptr [rcx]

			// Pure x86-64 inline stub — touches ONLY rax (dead on all exits), zero stack use, lock-free fast path.
			CodeBuf stub;

			// Fast path: texture seen this iteration (lastSeenIter >= currentIter) -> jump straight to vcomiss
			stub.emit({ 0x8B, 0x41, 0x08 });                                            // mov eax, dword ptr [rcx+8]
			stub.emit({ 0x41, 0x39, 0x42, 0x04 });                                      // cmp dword ptr [r10+4], eax
			const auto jaeContinuePos = stub.emitRel8Branch(0x73);                      // jae lblContinue

			// Feature gate: g_surgicalDecayEnabled != 0?
			stub.emit({ 0x48, 0xB8 });                                                  // movabs rax, &g_surgicalDecayEnabled
			stub.emitU64(reinterpret_cast<std::uint64_t>(&g_surgicalDecayEnabled));
			stub.emit({ 0x80, 0x38, 0x00 });                                            // cmp byte ptr [rax], 0
			const auto jeDisabledDecayPos = stub.emitRel8Branch(0x74);                  // je lblDecay

			// Check 1: Bethesda's LODState->bMenuOpen (byte ptr [[rcx] + 0x38C3]) != 0?
			stub.emit({ 0x48, 0x8B, 0x01 });                                            // mov rax, qword ptr [rcx]
			stub.emit({ 0x48, 0x85, 0xC0 });                                            // test rax, rax
			const auto jeNullCheckStqcPos = stub.emitRel8Branch(0x74);                  // je lblCheckStqc
			stub.emit({ 0x80, 0xB8, 0xC3, 0x38, 0x00, 0x00, 0x00 });                    // cmp byte ptr [rax+38C3h], 0
			const auto jnePreservePos = stub.emitRel8Branch(0x75);                      // jne lblPreserve

			// Check 2: STQC's menu / post-close GPU readback cooldown flag != 0?
			const auto lblCheckStqc = stub.bytes.size();
			stub.emit({ 0x48, 0xB8 });                                                  // movabs rax, &g_menuDecayCooldownFlag
			stub.emitU64(reinterpret_cast<std::uint64_t>(&g_menuDecayCooldownFlag));
			stub.emit({ 0x80, 0x38, 0x00 });                                            // cmp byte ptr [rax], 0
			const auto jeNoCooldownDecayPos = stub.emitRel8Branch(0x74);                // je lblDecay

			// Avoid cross-core counter traffic when diagnostics are disabled.
			const auto lblPreserve = stub.bytes.size();
			static_assert(sizeof(g_menuLagDebugLog) == 1);
			stub.emit({ 0x48, 0xB8 });
			stub.emitU64(reinterpret_cast<std::uint64_t>(&g_menuLagDebugLog));
			stub.emit({ 0x80, 0x38, 0x00 });
			const auto jeSkipCounter = stub.emitRel8Branch(0x74);
			stub.emit({ 0x48, 0xB8 });                                                  // movabs rax, &g_menuDecayPreservedCount
			stub.emitU64(reinterpret_cast<std::uint64_t>(&g_menuDecayPreservedCount));
			stub.emit({ 0xF0, 0x48, 0xFF, 0x00 });                                      // lock inc qword ptr [rax]

			// lblContinue: jmp rel32 -> addrContinueValid (0x142A481B6)
			const auto lblContinue = stub.bytes.size();
			stub.emit({ 0xE9 });
			const auto jmpContinueDispPos = stub.bytes.size();
			stub.emitI32(0);

			// lblDecay: jmp rel32 -> addrDecayZero (0x142A481CA)
			const auto lblDecay = stub.bytes.size();
			stub.emit({ 0xE9 });
			const auto jmpDecayDispPos = stub.bytes.size();
			stub.emitI32(0);

			// Patch all internal short branches
			if (!stub.patchRel8(jaeContinuePos, lblContinue) ||
			    !stub.patchRel8(jeSkipCounter, lblContinue) ||
			    !stub.patchRel8(jeDisabledDecayPos, lblDecay) ||
			    !stub.patchRel8(jeNullCheckStqcPos, lblCheckStqc) ||
			    !stub.patchRel8(jnePreservePos, lblPreserve) ||
			    !stub.patchRel8(jeNoCooldownDecayPos, lblDecay)) {
				REX::ERROR("STQC: Internal branch overflow building MenuDecayFix stub.");
				return false;
			}

			// Allocate trampoline memory first so we know pStub for the two outbound rel32 JMPs
			auto* mem = REL::GetTrampoline().allocate(stub.bytes.size());
			if (!mem) {
				REX::ERROR("STQC: Failed to allocate trampoline space for MenuDecayFix stub.");
				return false;
			}
			const auto pStub = reinterpret_cast<std::uintptr_t>(mem);

			const auto relContinue = static_cast<std::intptr_t>(addrContinueValid) - static_cast<std::intptr_t>(pStub + jmpContinueDispPos + 4);
			const auto relDecay    = static_cast<std::intptr_t>(addrDecayZero) - static_cast<std::intptr_t>(pStub + jmpDecayDispPos + 4);
			if (relContinue < INT32_MIN || relContinue > INT32_MAX ||
			    relDecay < INT32_MIN || relDecay > INT32_MAX) {
				REX::ERROR("STQC: MenuDecayFix stub out of +-2GB range (stub=0x{:X}, target=0x{:X}).", pStub, addrPatch);
				return false;
			}

			const auto relContinue32 = static_cast<std::int32_t>(relContinue);
			const auto relDecay32    = static_cast<std::int32_t>(relDecay);
			std::memcpy(stub.bytes.data() + jmpContinueDispPos, &relContinue32, sizeof(relContinue32));
			std::memcpy(stub.bytes.data() + jmpDecayDispPos, &relDecay32, sizeof(relDecay32));
			std::memcpy(mem, stub.bytes.data(), stub.bytes.size());

			// Overwrite the 9-byte lastSeenIter check (0x142A481AD..0x142A481B5) with JMP5 + 4 NOPs
			if (!WriteJmp5WithNops(addrPatch, 9, pStub)) {
				REX::ERROR("STQC: Failed to write MenuDecayFix JMP5 patch at 0x{:X}.", addrPatch);
				return false;
			}

			REX::INFO("STQC: Installed v2.0 surgical MenuDecayFix hook on SortLODs texture callback (0x{:X} -> stub 0x{:X}, {} bytes).",
				addrPatch, pStub, stub.bytes.size());
			return true;
		}

		bool BindSafeMeshVramGuard(std::uintptr_t a_base)
		{
			// Verify exact 41-byte store sequence writing M[0..3] (0x145E76548..0x145E76554) in 0x14291E290.
			static constexpr std::uint8_t kExpMeshStore[] = {
				0xC5, 0xFA, 0x11, 0x05, 0x80, 0x82, 0x55, 0x03,  // vmovss [0x145E76548], xmm0 (M[0])
				0xC5, 0xE2, 0x59, 0x05, 0x48, 0xBB, 0x68, 0x03,  // vmulss xmm0, xmm3, [0x145FA9E18]
				0xC5, 0xFA, 0x11, 0x05, 0x7C, 0x82, 0x55, 0x03,  // vmovss [0x145E76554], xmm0 (M[3])
				0xC5, 0xFA, 0x11, 0x15, 0x6C, 0x82, 0x55, 0x03,  // vmovss [0x145E7654C], xmm2 (M[1])
				0xC5, 0xFA, 0x11, 0x0D, 0x68, 0x82, 0x55, 0x03,  // vmovss [0x145E76550], xmm1 (M[2])
				0xC3                                             // ret
			};
			// Verify exact 15-byte Mesh SlotTable load in DegradeMeshes (0x142A4966C).
			static constexpr std::uint8_t kExpMeshTable[] = {
				0x48, 0x8B, 0x1D, 0x7D, 0x16, 0x7B, 0x03,        // mov rbx, qword ptr [0x1461FACF0]
				0x48, 0x89, 0x5C, 0x24, 0x28,                    // mov qword ptr [rsp+28h], rbx
				0x45, 0x33, 0xE4                                 // xor r12d, r12d
			};

			bool boundThresholds = false;
			if (VerifyBytes(a_base + kRvaMeshThresholdsStore, kExpMeshStore)) {
				g_meshLodThresholdsPtr = reinterpret_cast<volatile float*>(a_base + kRvaMeshThresholds);
				boundThresholds        = true;
			} else {
				REX::WARN("STQC: Starfield.exe signature mismatch for SafeMeshVramGuard thresholds — skipping.");
			}

			bool boundTable = false;
			if (VerifyBytes(a_base + kRvaDegradeMeshesTable, kExpMeshTable)) {
				g_meshSlotTablePtr = reinterpret_cast<const std::uint8_t* const*>(a_base + kRvaMeshSlotTable);
				boundTable         = true;
			}

			if (boundThresholds || boundTable) {
				REX::INFO(
					"STQC: Bound v3.3.4 SafeMeshVramGuard (thresholds @ 0x{:X} [{}], meshSlotTable @ 0x{:X} [{}]).",
					a_base + kRvaMeshThresholds,
					boundThresholds,
					a_base + kRvaMeshSlotTable,
					boundTable);
			}
			return boundThresholds;
		}

		bool BindPendingEvictGuard(std::uintptr_t a_base)
		{
			// Verify exact CheckBudget::Tick instructions referencing RenderCore (0x1461FAC30) and
			// pendingEvictionBytes (0x145FC2D20) before binding pointers.
			static constexpr std::uint8_t kExpCoreLoad[] = {
				0x48, 0x8B, 0x05, 0x4F, 0x2F, 0x7B, 0x03  // mov rax, qword ptr [0x1461FAC30]
			};
			static constexpr std::uint8_t kExpPendingCheck[] = {
				0x49, 0x8B, 0x42, 0x10,                    // mov rax, qword ptr [r10+10h]
				0x49, 0x2B, 0x42, 0x08,                    // sub rax, qword ptr [r10+8]
				0x48, 0x8B, 0x0D, 0xFC, 0xAF, 0x57, 0x03,  // mov rcx, qword ptr [0x145FC2D20]
				0x90,                                      // nop
				0x48, 0x3B, 0xC1,                          // cmp rax, rcx
				0x0F, 0x86, 0x68, 0x01, 0x00, 0x00         // jbe 0x142A47E96
			};

			if (!VerifyBytes(a_base + kRvaCheckBudgetCore, kExpCoreLoad) ||
			    !VerifyBytes(a_base + kRvaCheckBudgetPending, kExpPendingCheck)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for pendingEvictionBytes guard — skipping.");
				return false;
			}

			g_pendingEvictPtr = reinterpret_cast<volatile long long*>(a_base + kRvaPendingEvictBytes);
			g_renderCorePtr   = reinterpret_cast<const std::uint8_t* const*>(a_base + kRvaRenderCore);
			REX::INFO(
				"STQC: Bound v2.1.2 EvictionGuard (pendingEvict @ 0x{:X}, renderCore @ 0x{:X}).",
				a_base + kRvaPendingEvictBytes,
				a_base + kRvaRenderCore);

			// v3.2 P1: Fix CheckBudget::Tick (0x142A47D25) stale OverBudget bug.
			// When budgetState == 3 and overflow <= pendingEvict, vanilla JBE jumps directly to
			// 0x142A47E96 without zeroing stale texUpgradeBudget (+0x38A8), decreaseBudget (+0x38B8),
			// or setting isOverBudget (+0x38C1 = 1). Clamping RAX = RCX when RAX <= RCX lets the
			// existing block at 0x142A47D2E execute cleanly with decreaseBudget = 0.
			static constexpr std::uint8_t kExpOverBody[] = {
				0x45, 0x33, 0xC9,                                // xor r9d, r9d
				0x41, 0xC6, 0x80, 0xC1, 0x38, 0x00, 0x00, 0x01,  // mov byte ptr [r8+38C1h], 1
				0x48, 0x2B, 0xC1                                 // sub rax, rcx
			};
			static_assert(kRvaCheckBudgetStaleSite == kRvaCheckBudgetPending + 16);
			static_assert(kRvaCheckBudgetOverBody == kRvaCheckBudgetStaleSite + 9);

			const auto addrStaleSite = a_base + kRvaCheckBudgetStaleSite;
			const auto addrOverBody  = a_base + kRvaCheckBudgetOverBody;
			if (VerifyBytes(addrOverBody, kExpOverBody)) {
				CodeBuf stub;
				stub.emit({ 0x48, 0x3B, 0xC1 });                          // cmp rax, rcx
				const auto jaContinuePos = stub.emitRel8Branch(0x77);     // ja lblContinue
				stub.emit({ 0x48, 0x89, 0xC8 });                          // mov rax, rcx (overflow - pendingEvict = 0)
				stub.emit({ 0x49, 0xB9 });                                // movabs r9, &g_checkBudgetStaleFixes (r9 dead at 0x142A47D2E)
				stub.emitU64(reinterpret_cast<std::uint64_t>(&g_checkBudgetStaleFixes));
				stub.emit({ 0xF0, 0x49, 0xFF, 0x01 });                    // lock inc qword ptr [r9]
				const auto lblContinue = stub.bytes.size();
				stub.emit({ 0xE9 });                                      // jmp rel32 -> 0x142A47D2E
				const auto jmpDispPos = stub.bytes.size();
				stub.emitI32(0);

				if (stub.patchRel8(jaContinuePos, lblContinue)) {
					if (auto* mem = REL::GetTrampoline().allocate(stub.bytes.size())) {
						const auto pStub = reinterpret_cast<std::uintptr_t>(mem);
						const auto rel   = static_cast<std::intptr_t>(addrOverBody) - static_cast<std::intptr_t>(pStub + jmpDispPos + 4);
						if (rel >= INT32_MIN && rel <= INT32_MAX) {
							const auto rel32 = static_cast<std::int32_t>(rel);
							std::memcpy(stub.bytes.data() + jmpDispPos, &rel32, sizeof(rel32));
							std::memcpy(mem, stub.bytes.data(), stub.bytes.size());
							if (WriteJmp5WithNops(addrStaleSite, 9, pStub)) {
								REX::INFO(
									"STQC: Installed CheckBudget::Tick stale OverBudget fix (0x{:X} -> stub 0x{:X}, {} bytes).",
									addrStaleSite,
									pStub,
									stub.bytes.size());
							}
						}
					}
				}
			}
			return true;
		}

		bool InstallDxgiBudgetSyncHook(std::uintptr_t a_base)
		{
			static constexpr std::uint8_t kExpQueryCtx[] = {
				0x48, 0x8B, 0x49, 0x30,                    // mov rcx, qword ptr [rcx+30h]
				0xE8, 0x49, 0x63, 0x0B, 0x00               // call 0x1429D3B40
			};
			static constexpr std::uint8_t kExpBudgetLoad[] = {
				0x48, 0x8B, 0x0D, 0xD3, 0x6F, 0x82, 0x03   // mov rcx, qword ptr [0x1461FAD08]
			};
			static constexpr std::uint8_t kExpBudgetStore[] = {
				0x48, 0x89, 0x0D, 0x86, 0x6F, 0x82, 0x03   // mov qword ptr [0x1461FAD08], rcx
			};
			static_assert(kRvaQueryGpuMemCall == kRvaQueryGpuMemCtx + 4);
			static_assert(kRvaSmoothedBudgetLoad + sizeof(kExpBudgetLoad) + 0x03826FD3 == kRvaSmoothedBudget);
			static_assert(kRvaSmoothedBudgetStore + sizeof(kExpBudgetStore) + 0x03826F86 == kRvaSmoothedBudget);

			const auto addrCtx   = a_base + kRvaQueryGpuMemCtx;
			const auto addrCall  = a_base + kRvaQueryGpuMemCall;
			const auto addrLoad  = a_base + kRvaSmoothedBudgetLoad;
			const auto addrStore = a_base + kRvaSmoothedBudgetStore;

			if (!VerifyBytes(addrCtx, kExpQueryCtx) ||
			    !VerifyBytes(addrLoad, kExpBudgetLoad) ||
			    !VerifyBytes(addrStore, kExpBudgetStore)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for Instant DXGI Budget Sync — skipping.");
				return false;
			}

			g_smoothedBudgetPtr    = reinterpret_cast<std::uint64_t*>(a_base + kRvaSmoothedBudget);
			g_origQueryGpuMemStats = OriginalTarget<QueryGpuMemStatsFn>(addrCall);
			const auto origTarget  = REL::GetTrampoline().write_call<5>(addrCall, &Hook_QueryGpuMemoryStats);
			if (!origTarget) {
				REX::ERROR("STQC: Failed to install Instant DXGI Budget Sync CALL5 hook at 0x{:X}.", addrCall);
				return false;
			}

			REX::INFO(
				"STQC: Installed Instant DXGI Budget Sync hook (call @ 0x{:X} -> orig 0x{:X}, smoothedBudget @ 0x{:X}).",
				addrCall,
				origTarget,
				a_base + kRvaSmoothedBudget);
			return true;
		}

		bool BindDisplaySettingCallback(std::uintptr_t a_base)
		{
			// Exact 24-byte prologue of Starfield's Display/Upscaler/FG OnSettingChanged callback (0x14083CF60):
			//   mov rax, rsp; push rbp; sub rsp, 100h; cmp qword ptr [0x145FB08E8], 0; mov rbp, rcx; je ...
			static constexpr std::uint8_t kExpCallback[] = {
				0x48, 0x8B, 0xC4,
				0x55,
				0x48, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00,
				0x48, 0x83, 0x3D, 0x75, 0x39, 0x77, 0x05, 0x00,
				0x48, 0x8B, 0xE9,
				0x0F, 0x84
			};

			const auto addr = a_base + kRvaOnDisplaySettingChanged;
			if (!VerifyBytes(addr, kExpCallback)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for DisplaySettingSync callback (0x{:X}) — Purge will fall back to raw INI writes.", addr);
				return false;
			}

			g_onDisplaySettingChanged = reinterpret_cast<OnDisplaySettingChangedFn>(addr);
			REX::INFO("STQC: Bound v3.1.1 DisplaySettingSync callback @ 0x{:X} (enables live FG/SwapChain teardown during Purge).", addr);
			return true;
		}

		bool BindRebuildAnisoSamplers(std::uintptr_t a_base)
		{
			// Exact 24-byte prologue of RebuildGlobalAnisotropicSamplers(float maxAniso) @ 0x1429D6C80:
			//   mov [rsp+8], rbx; push rbp; mov rbp, rsp; sub rsp, 70h;
			//   vmovss xmm1, [rip+...]; vmovaps [rsp+60h], xmm6
			static constexpr std::uint8_t kExpRebuildAniso[] = {
				0x48, 0x89, 0x5C, 0x24, 0x08,
				0x55,
				0x48, 0x8B, 0xEC,
				0x48, 0x83, 0xEC, 0x70,
				0xC5, 0xFA, 0x6F, 0x0D, 0xDB, 0xEA, 0x52, 0x02,
				0xC5, 0xF8, 0x29
			};

			const auto addr = a_base + kRvaRebuildAnisoSamplers;
			if (!VerifyBytes(addr, kExpRebuildAniso)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for RebuildAnisoSamplers (0x{:X}) — AF updates will apply on next sampler build.", addr);
				return false;
			}

			g_rebuildAnisoSamplers = reinterpret_cast<RebuildAnisoSamplersFn>(addr);
			REX::INFO("STQC: Bound v3.2 RebuildAnisoSamplers @ 0x{:X} (enables live D3D12 anisotropic sampler updates).", addr);
			return true;
		}

		bool CallRebuildAnisoSamplersSEH(float a_maxAniso) noexcept
		{
			if (!g_rebuildAnisoSamplers || !g_renderCorePtr || !*g_renderCorePtr) {
				return false;
			}
			__try {
				g_rebuildAnisoSamplers(a_maxAniso);
				return true;
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				return false;
			}
		}

		bool InstallRenderThreadPurgeHook(std::uintptr_t a_base)
		{
			// Verify all 8 Starfield.exe v1.16.244 signatures BEFORE patching or binding any pointer.
			static constexpr std::uint8_t kExpEndOfFrameCtx[] = {
				0x48, 0x8D, 0x4D, 0xEF,              // lea rcx, [rbp-11h]
				0xE8, 0xBB, 0xF9, 0xFF, 0xFF,        // call 0x1429110C0
				0x90                                 // nop
			};
			static constexpr std::uint8_t kExpInvalidateRG[] = {
				0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x4C, 0x8B,
				0x15, 0xBB, 0xCF, 0xFE, 0x02, 0xB8, 0xFF, 0xFF
			};
			static constexpr std::uint8_t kExpRGPoolPurge[] = {
				0x48, 0x89, 0x4C, 0x24, 0x08, 0x55, 0x53, 0x56,
				0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41
			};
			static constexpr std::uint8_t kExpFlushQueues[] = {
				0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x4C,
				0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41
			};
			static constexpr std::uint8_t kExpDeferredProc[] = {
				0x48, 0x89, 0x5C, 0x24, 0x08,
				0x48, 0x89, 0x74, 0x24, 0x10,
				0x48, 0x89, 0x7C, 0x24, 0x18,
				0x41, 0x56,
				0x48, 0x83, 0xEC, 0x70
			};
			static constexpr std::uint8_t kExpBlockSetPrio[] = {
				0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x53, 0x56,
				0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41
			};
			static constexpr std::uint8_t kExpBlockRelease[] = {
				0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C,
				0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57
			};
			static constexpr std::uint8_t kExpSpinAcquire[] = {
				0x48, 0x89, 0x5C, 0x24, 0x08, 0x89, 0x54, 0x24,
				0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B
			};

			// Body checks include both allocator calls to the same engine spinlock,
			// plus the slab+0x08 (d3dAlloc) and slab+0x18 (prio) checks in 0x142AE2150.
			static constexpr std::uint8_t kPrioLock[] = { 0x48, 0x8B, 0xCB, 0xE8, 0xCB, 0x12, 0x84, 0xFD };
			static constexpr std::uint8_t kPrioSlabCheck[] = {
				0x49, 0x8B, 0x56, 0x08,                    // mov rdx, qword ptr [r14+8]
				0x48, 0x85, 0xD2,                          // test rdx, rdx
				0x0F, 0x84, 0x93, 0x00, 0x00, 0x00,        // jz 0x142AE2280
				0x45, 0x39, 0x7E, 0x18,                    // cmp dword ptr [r14+18h], r15d
				0x0F, 0x87, 0x89, 0x00, 0x00, 0x00,        // ja 0x142AE2280
				0x45, 0x89, 0x7E, 0x18                     // mov dword ptr [r14+18h], r15d
			};
			static constexpr std::uint8_t kReleaseLock[] = { 0x48, 0x8B, 0xCB, 0xE8, 0x13, 0x11, 0x84, 0xFD };
			static constexpr std::uint8_t kSpinLoop[] = { 0x8B, 0x03, 0x33, 0xFF, 0x90, 0x85, 0xC0, 0x74, 0xD9 };
			static constexpr std::uint8_t kPoolBody[] = { 0x45, 0x33, 0xE4, 0x41, 0x8B, 0xDC, 0x48, 0x85, 0xD2, 0x74, 0x1E };
			static constexpr std::uint8_t kFlushBody[] = { 0x4C, 0x89, 0xAD, 0xA0, 0, 0, 0, 0x41, 0xBC, 1, 0, 0, 0 };
			const auto addrEndCtx      = a_base + kRvaEndOfFrameTrimCtx;
			const auto addrEndCall     = a_base + kRvaEndOfFrameTrimCall;
			const auto addrInvRG       = a_base + kRvaInvalidateRenderGraphs;
			const auto addrRGPurge     = a_base + kRvaRGPoolPurgeAll;
			const auto addrFlushQ      = a_base + kRvaFlushGpuQueues;
			const auto addrDefProc     = a_base + kRvaDeferredReleaseProcess;
			const auto addrSetPrio     = a_base + kRvaBlockSetResidencyPrio;
			const auto addrRelEmpty    = a_base + kRvaBlockReleaseEmptySlabs;
			const auto addrSpinAcquire = a_base + kRvaSpinlockAcquire;

			if (!g_renderCorePtr ||
			    !VerifyBytes(addrSetPrio + 0x3D, kPrioLock) ||
			    !VerifyBytes(addrSetPrio + 0x90, kPrioSlabCheck) ||
			    !VerifyBytes(addrRelEmpty + 0x35, kReleaseLock) ||
			    !VerifyBytes(addrSpinAcquire + 0x2F, kSpinLoop) ||
			    !VerifyBytes(addrRGPurge + 0x38, kPoolBody) ||
			    !VerifyBytes(addrFlushQ + 0x34, kFlushBody) ||
			    !VerifyBytes(addrEndCtx, kExpEndOfFrameCtx) ||
			    !VerifyBytes(addrInvRG, kExpInvalidateRG) ||
			    !VerifyBytes(addrRGPurge, kExpRGPoolPurge) ||
			    !VerifyBytes(addrFlushQ, kExpFlushQueues) ||
			    !VerifyBytes(addrDefProc, kExpDeferredProc) ||
			    !VerifyBytes(addrSetPrio, kExpBlockSetPrio) ||
			    !VerifyBytes(addrRelEmpty, kExpBlockRelease) ||
			    !VerifyBytes(addrSpinAcquire, kExpSpinAcquire)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for v3.1.2 Render-Thread Deep Purge hook — falling back to bAlwaysRecompile mode.");
				return false;
			}

			// Dynamically resolve WakeByAddressSingle (zero static synchronization.lib IAT entry)
			HMODULE hKb = GetModuleHandleW(L"kernelbase.dll");
			if (!hKb) {
				hKb = LoadLibraryW(L"api-ms-win-core-synch-l1-2-0.dll");
			}
			if (hKb) {
				g_wakeByAddressSingle = reinterpret_cast<WakeByAddressSingleFn>(GetProcAddress(hKb, "WakeByAddressSingle"));
			}

			g_invalidateRenderGraphs = reinterpret_cast<InvalidateRenderGraphFn>(addrInvRG);
			g_rgPoolPurgeAll         = reinterpret_cast<RGPoolPurgeAllFn>(addrRGPurge);
			g_flushGpuQueues         = reinterpret_cast<FlushGpuQueuesFn>(addrFlushQ);
			g_deferredReleaseProcess = reinterpret_cast<DeferredReleaseProcFn>(addrDefProc);
			g_blockSetResPrio        = reinterpret_cast<BlockSetResPrioFn>(addrSetPrio);
			g_blockReleaseEmpty      = reinterpret_cast<BlockReleaseEmptyFn>(addrRelEmpty);
			g_spinlockAcquire        = reinterpret_cast<SpinlockAcquireFn>(addrSpinAcquire);

			g_origEndOfFrameTrim = OriginalTarget<EndOfFrameTrimFn>(addrEndCall);
			const auto origTarget = REL::GetTrampoline().write_call<5>(addrEndCall, &Hook_EndOfFrameTrim);
			if (!origTarget) {
				REX::ERROR("STQC: Failed to install v3.1.2 Render-Thread EndOfFrame CALL5 hook.");
				return false;
			}

			REX::INFO(
				"STQC: Installed v3.1.2 Render-Thread Deep VRAM Purge & WDDM Residency hook (EndOfFrameTrim @ 0x{:X}, RGPoolPurge @ 0x{:X}, FlushQueues @ 0x{:X}, wake={}).",
				origTarget,
				addrRGPurge,
				addrFlushQ,
				g_wakeByAddressSingle != nullptr);

			// Optional sub-hook: synchronous slFreeResources in SetDLSSLoaded / SetDLSSFrameGenerationLoaded.
			static constexpr std::uint8_t kExpSlDlssFree[] = {
				0x48, 0x85, 0xFF,                    // test rdi, rdi
				0x74, 0x15,                          // jz   +15h
				0x48, 0x8B, 0xCF,                    // mov  rcx, rdi
				0xE8, 0xA8, 0x69, 0x0E, 0x00,        // call 0x142A6EE90
				0xBA, 0x14, 0x00, 0x00, 0x00         // mov  edx, 14h
			};
			static constexpr std::uint8_t kExpSlFgFree[] = {
				0x48, 0x85, 0xFF,                    // test rdi, rdi
				0x74, 0x15,                          // jz   +15h
				0x48, 0x8B, 0xCF,                    // mov  rcx, rdi
				0xE8, 0x18, 0x00, 0x04, 0x00,        // call 0x142A6EE90
				0xBA, 0x14, 0x00, 0x00, 0x00         // mov  edx, 14h
			};
			static constexpr std::uint8_t kExpSlImmCheck[] = {
				0x80, 0xBF, 0xC4, 0x01, 0x00, 0x00, 0x00,  // cmp byte ptr [rdi+1C4h], 0
				0x75, 0x31                                 // jnz +31h
			};
			static_assert(kRvaSlDlssFreeCall == kRvaSlDlssFreeCtx + 8);
			static_assert(kRvaSlFgFreeCall == kRvaSlFgFreeCtx + 8);

			const auto addrSlDlssCtx  = a_base + kRvaSlDlssFreeCtx;
			const auto addrSlDlssCall = a_base + kRvaSlDlssFreeCall;
			const auto addrSlFgCtx    = a_base + kRvaSlFgFreeCtx;
			const auto addrSlFgCall   = a_base + kRvaSlFgFreeCall;
			const auto addrSlImm      = a_base + kRvaSlFreeImmCheck;

			if (VerifyBytes(addrSlDlssCtx, kExpSlDlssFree) &&
			    VerifyBytes(addrSlFgCtx, kExpSlFgFree) &&
			    VerifyBytes(addrSlImm, kExpSlImmCheck)) {
				g_origReleaseSlViewport = OriginalTarget<ReleaseSlViewportFn>(addrSlFgCall);
				auto& tramp = REL::GetTrampoline();
				const auto sl0 = tramp.write_call<5>(addrSlDlssCall, &Hook_ReleaseStreamlineViewport);
				const auto sl1 = tramp.write_call<5>(addrSlFgCall, &Hook_ReleaseStreamlineViewport);
				if (sl0 && sl1) {
					REX::INFO(
						"STQC: Installed Streamline synchronous slFreeResources fix (DLSS @ 0x{:X}, FG @ 0x{:X} -> orig 0x{:X}).",
						addrSlDlssCall,
						addrSlFgCall,
						sl1);
				}
			}
			return true;
		}

		bool InstallSwapRebalanceHook(std::uintptr_t a_base)
		{
			// Verify all 4 Swap-Mode Rebalancer sites BEFORE touching any memory:
			//  1. Call site in 0x142A49590 (+0x0F..+0x30) — Panic/Purge gate
			//  2. Callee prologue at 0x142A48FE0 — confirms RSP = 0 mod 16 frame layout
			//  3. Spot 1 (0x142A49162..0x142A4917B) — candidate selection & donor-pair lock
			//  4. Spot 2 (0x142A4932A..0x142A49341) — upgrade target mip floor (BL)
			static constexpr std::uint8_t kExpCallSite[] = {
				0x41, 0x80, 0xB8, 0x9C, 0x38, 0x00, 0x00, 0x00,  // cmp byte ptr [r8+389Ch], 0
				0x49, 0x8B, 0xF9,                                // mov rdi, r9
				0x49, 0x8B, 0xD8,                                // mov rbx, r8
				0x74, 0x12,                                      // jz  +12h
				0x49, 0x83, 0xB8, 0xB8, 0x38, 0x00, 0x00, 0x00,  // cmp qword ptr [r8+38B8h], 0
				0x74, 0x08,                                      // jz  +08h
				0x48, 0x8B, 0xD3,                                // mov rdx, rbx
				0xE8, 0x1F, 0xFA, 0xFF, 0xFF                     // call 0x142A48FE0
			};
			static constexpr std::uint8_t kExpCallee[] = {
				0x48, 0x89, 0x4C, 0x24, 0x08,                    // mov [rsp+8], rcx
				0x55, 0x53, 0x56, 0x57,                          // push rbp; rbx; rsi; rdi
				0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,  // push r12..r15
				0x48, 0x8B, 0xEC,                                // mov rbp, rsp
				0x48, 0x83, 0xEC, 0x78                           // sub rsp, 78h
			};
			static constexpr std::uint8_t kExpSelectCtx[] = {
				0x48, 0x8B, 0x45, 0x60,                          // mov rax, qword ptr [rbp+60h] (puVar9 -> *handle)
				0x49, 0x89, 0x42, 0x0C,                          // mov qword ptr [r10+0Ch], rax
				// Spot 1 patch site (+0x08, 18 bytes):
				0x45, 0x3A, 0xD9,                                // cmp r11b, r9b
				0x0F, 0x84, 0xE7, 0x01, 0x00, 0x00,              // jz  0x142A4935A
				0x44, 0x3A, 0xDE,                                // cmp r11b, sil
				0x0F, 0x83, 0xDE, 0x01, 0x00, 0x00               // jae 0x142A4935A
			};
			static constexpr std::uint8_t kExpTargetCtx[] = {
				0x48, 0x8B, 0x4D, 0x48,                          // mov rcx, qword ptr [rbp+48h] (winnerIdx)
				0x48, 0x8D, 0x04, 0x89,                          // lea rax, [rcx+rcx*4]
				0x41, 0x0F, 0xB6, 0x4C, 0xC6, 0x02,              // movzx ecx, byte ptr [r14+rax*8+2] (winnerCurDeg)
				// Spot 2 patch site (+0x0E, 10 bytes):
				0x32, 0xDB,                                      // xor bl, bl
				0x84, 0xC9,                                      // test cl, cl
				0x0F, 0x84, 0x2F, 0x02, 0x00, 0x00               // jz  0x142A49571
			};
			static_assert(kRvaSwapRebalanceCall == kRvaSwapRebalanceSite + sizeof(kExpCallSite) - 5);
			static_assert(kRvaSwapRebalSelect == kRvaSwapRebalSelectCtx + 8);
			static_assert(kRvaSwapRebalTarget == kRvaSwapRebalTargetCtx + 14);
			constexpr std::size_t kSelectPatchLen = sizeof(kExpSelectCtx) - 8;   // 18 bytes
			constexpr std::size_t kTargetPatchLen = sizeof(kExpTargetCtx) - 14;  // 10 bytes

			const auto addrSite   = a_base + kRvaSwapRebalanceSite;
			const auto addrCall   = a_base + kRvaSwapRebalanceCall;
			const auto addrCallee = a_base + kRvaSwapRebalanceFn;
			const auto addrSelCtx = a_base + kRvaSwapRebalSelectCtx;
			const auto addrSelect = a_base + kRvaSwapRebalSelect;
			const auto addrTgtCtx = a_base + kRvaSwapRebalTargetCtx;
			const auto addrTarget = a_base + kRvaSwapRebalTarget;

			if (!VerifyBytes(addrSite, kExpCallSite) ||
			    !VerifyBytes(addrCallee, kExpCallee) ||
			    !VerifyBytes(addrSelCtx, kExpSelectCtx) ||
			    !VerifyBytes(addrTgtCtx, kExpTargetCtx)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for SwapModeRebalance SmartCap hooks (0x{:X}) — skipping.", addrCall);
				return false;
			}

			// --- Stub 1 (Spot 1 @ 0x142A4916A): SmartCap excess & donor eligibility ---
			// Entry: RAX = puVar9 (*RAX = handle), R11B = curDeg, R9B = maxDeg, SIL = bestExcessSoFar, RSP = 0 mod 16.
			const auto addrFoundPair = addrSelect + kSelectPatchLen;         // 0x142A4917C
			const auto addrWinner    = addrFoundPair + 0x1DE;                // 0x142A4935A
			CodeBuf stubSel;
			stubSel.preserveVolatiles(false, false);                         // sub rsp, 60h; save xmm0..5
			stubSel.emit({ 0x51 });                                          // push rcx
			stubSel.emit({ 0x52 });                                          // push rdx
			stubSel.emit({ 0x41, 0x50 });                                    // push r8
			stubSel.emit({ 0x41, 0x51 });                                    // push r9
			stubSel.emit({ 0x41, 0x52 });                                    // push r10 (5 pushes -> 8 mod 16)
			stubSel.emit({ 0x48, 0x83, 0xEC, 0x28 });                        // sub rsp, 28h (shadow + align -> 0 mod 16)
			stubSel.emit({ 0x8B, 0x08 });                                    // mov ecx, dword ptr [rax]
			stubSel.emit({ 0x41, 0x0F, 0xB6, 0xD3 });                        // movzx edx, r11b
			stubSel.emit({ 0x45, 0x0F, 0xB6, 0xC1 });                        // movzx r8d, r9b
			stubSel.emit({ 0x48, 0xB8 });                                    // movabs rax, &ComputeSwapRebalanceCandidate
			stubSel.emitU64(reinterpret_cast<std::uint64_t>(&ComputeSwapRebalanceCandidate));
			stubSel.emit({ 0xFF, 0xD0 });                                    // call rax
			stubSel.emit({ 0x41, 0x89, 0xC3 });                              // mov r11d, eax (r11b=excess, bit8=canDonate)
			stubSel.emit({ 0x48, 0x83, 0xC4, 0x28 });                        // add rsp, 28h
			stubSel.emit({ 0x41, 0x5A });                                    // pop r10
			stubSel.emit({ 0x41, 0x59 });                                    // pop r9
			stubSel.emit({ 0x41, 0x58 });                                    // pop r8
			stubSel.emit({ 0x5A });                                          // pop rdx
			stubSel.emit({ 0x59 });                                          // pop rcx
			stubSel.preserveVolatiles(true, false);                          // restore xmm0..5; add rsp, 60h
			stubSel.emit({ 0x41, 0xF7, 0xC3, 0x00, 0x01, 0x00, 0x00 });      // test r11d, 100h
			const auto jzWinnerPos = stubSel.emitRel8Branch(0x74);           // jz lblWinner
			stubSel.emit({ 0x44, 0x3A, 0xDE });                              // cmp r11b, sil
			const auto jaeWinnerPos = stubSel.emitRel8Branch(0x73);          // jae lblWinner
			stubSel.emit({ 0xE9 });                                          // jmp rel32 -> 0x142A4917C (foundPair=1)
			const auto jmpFoundDispPos = stubSel.bytes.size();
			stubSel.emitI32(0);
			const auto lblWinner = stubSel.bytes.size();
			stubSel.emit({ 0xE9 });                                          // jmp rel32 -> 0x142A4935A (winner check)
			const auto jmpWinnerDispPos = stubSel.bytes.size();
			stubSel.emitI32(0);

			if (!stubSel.patchRel8(jzWinnerPos, lblWinner) ||
			    !stubSel.patchRel8(jaeWinnerPos, lblWinner)) {
				REX::ERROR("STQC: Internal branch overflow building SwapModeRebalance Spot 1 stub.");
				return false;
			}

			// --- Stub 2 (Spot 2 @ 0x142A49338): SmartCap close-up target floor (BL = minDeg) ---
			// Entry (both paths incl. 0x142A4927C): CL = winnerCurDeg, [rbp+48h] = winnerIdx,
			// R13 = lodState, R14 = tempArray, RSP = 0 mod 16.
			const auto addrCostLoop = addrTarget + kTargetPatchLen;          // 0x142A49342
			const auto addrAbort    = addrCostLoop + 0x22F;                  // 0x142A49571
			CodeBuf stubTgt;
			stubTgt.preserveVolatiles(false, false);                         // sub rsp, 60h; save xmm0..5
			stubTgt.emit({ 0x51 });                                          // push rcx
			stubTgt.emit({ 0x52 });                                          // push rdx
			stubTgt.emit({ 0x41, 0x50 });                                    // push r8
			stubTgt.emit({ 0x41, 0x51 });                                    // push r9
			stubTgt.emit({ 0x41, 0x52 });                                    // push r10
			stubTgt.emit({ 0x41, 0x53 });                                    // push r11 (6 pushes -> 0 mod 16)
			stubTgt.emit({ 0x48, 0x83, 0xEC, 0x20 });                        // sub rsp, 20h (shadow -> 0 mod 16)
			stubTgt.emit({ 0x48, 0x8B, 0x45, 0x48 });                        // mov rax, qword ptr [rbp+48h] (winnerIdx)
			stubTgt.emit({ 0x48, 0x8D, 0x14, 0x80 });                        // lea rdx, [rax+rax*4]
			stubTgt.emit({ 0x41, 0x0F, 0xB6, 0x54, 0xD6, 0x01 });            // movzx edx, byte ptr [r14+rdx*8+1] (maxDeg)
			stubTgt.emit({ 0x49, 0x8B, 0x8D, 0x50, 0x38, 0x00, 0x00 });      // mov rcx, qword ptr [r13+3850h]
			stubTgt.emit({ 0x8B, 0x0C, 0xC1 });                              // mov ecx, dword ptr [rcx+rax*8] (handle)
			stubTgt.emit({ 0x48, 0xB8 });                                    // movabs rax, &ComputeSwapRebalanceMinDeg
			stubTgt.emitU64(reinterpret_cast<std::uint64_t>(&ComputeSwapRebalanceMinDeg));
			stubTgt.emit({ 0xFF, 0xD0 });                                    // call rax
			stubTgt.emit({ 0x88, 0xC3 });                                    // mov bl, al (BL = SmartCap minDeg floor)
			stubTgt.emit({ 0x48, 0x83, 0xC4, 0x20 });                        // add rsp, 20h
			stubTgt.emit({ 0x41, 0x5B });                                    // pop r11
			stubTgt.emit({ 0x41, 0x5A });                                    // pop r10
			stubTgt.emit({ 0x41, 0x59 });                                    // pop r9
			stubTgt.emit({ 0x41, 0x58 });                                    // pop r8
			stubTgt.emit({ 0x5A });                                          // pop rdx
			stubTgt.emit({ 0x59 });                                          // pop rcx
			stubTgt.preserveVolatiles(true, false);                          // restore xmm0..5; add rsp, 60h
			stubTgt.emit({ 0x3A, 0xD9 });                                    // cmp bl, cl (minDeg >= curDeg, incl. curDeg==0)
			const auto jaeAbortPos = stubTgt.emitRel8Branch(0x73);           // jae lblAbort
			stubTgt.emit({ 0xE9 });                                          // jmp rel32 -> 0x142A49342 (cost check loop)
			const auto jmpCostDispPos = stubTgt.bytes.size();
			stubTgt.emitI32(0);
			const auto lblAbort = stubTgt.bytes.size();
			stubTgt.emit({ 0xE9 });                                          // jmp rel32 -> 0x142A49571 (abort)
			const auto jmpAbortDispPos = stubTgt.bytes.size();
			stubTgt.emitI32(0);

			if (!stubTgt.patchRel8(jaeAbortPos, lblAbort)) {
				REX::ERROR("STQC: Internal branch overflow building SwapModeRebalance Spot 2 stub.");
				return false;
			}

			auto& tramp   = REL::GetTrampoline();
			auto* memSel  = tramp.allocate(stubSel.bytes.size());
			auto* memTgt  = tramp.allocate(stubTgt.bytes.size());
			if (!memSel || !memTgt) {
				REX::ERROR("STQC: Failed to allocate trampoline space for SwapModeRebalance stubs.");
				return false;
			}
			const auto pStubSel = reinterpret_cast<std::uintptr_t>(memSel);
			const auto pStubTgt = reinterpret_cast<std::uintptr_t>(memTgt);

			const auto relFound  = static_cast<std::intptr_t>(addrFoundPair) - static_cast<std::intptr_t>(pStubSel + jmpFoundDispPos + 4);
			const auto relWinner = static_cast<std::intptr_t>(addrWinner)    - static_cast<std::intptr_t>(pStubSel + jmpWinnerDispPos + 4);
			const auto relCost   = static_cast<std::intptr_t>(addrCostLoop)  - static_cast<std::intptr_t>(pStubTgt + jmpCostDispPos + 4);
			const auto relAbort  = static_cast<std::intptr_t>(addrAbort)     - static_cast<std::intptr_t>(pStubTgt + jmpAbortDispPos + 4);
			if (relFound < INT32_MIN || relFound > INT32_MAX ||
			    relWinner < INT32_MIN || relWinner > INT32_MAX ||
			    relCost < INT32_MIN || relCost > INT32_MAX ||
			    relAbort < INT32_MIN || relAbort > INT32_MAX) {
				REX::ERROR("STQC: SwapModeRebalance stubs out of +-2GB range.");
				return false;
			}

			const auto relFound32  = static_cast<std::int32_t>(relFound);
			const auto relWinner32 = static_cast<std::int32_t>(relWinner);
			const auto relCost32   = static_cast<std::int32_t>(relCost);
			const auto relAbort32  = static_cast<std::int32_t>(relAbort);
			std::memcpy(stubSel.bytes.data() + jmpFoundDispPos, &relFound32, sizeof(relFound32));
			std::memcpy(stubSel.bytes.data() + jmpWinnerDispPos, &relWinner32, sizeof(relWinner32));
			std::memcpy(stubTgt.bytes.data() + jmpCostDispPos, &relCost32, sizeof(relCost32));
			std::memcpy(stubTgt.bytes.data() + jmpAbortDispPos, &relAbort32, sizeof(relAbort32));
			std::memcpy(memSel, stubSel.bytes.data(), stubSel.bytes.size());
			std::memcpy(memTgt, stubTgt.bytes.data(), stubTgt.bytes.size());

			const std::span<const std::uint8_t> origSelectBytes{ kExpSelectCtx + 8, kSelectPatchLen };
			const std::span<const std::uint8_t> origTargetBytes{ kExpTargetCtx + 14, kTargetPatchLen };

			g_origSwapModeRebalance = OriginalTarget<SwapModeRebalanceFn>(addrCall);
			if (!WriteJmp5WithNops(addrSelect, kSelectPatchLen, pStubSel) ||
			    !WriteJmp5WithNops(addrTarget, kTargetPatchLen, pStubTgt) ||
			    !tramp.write_call<5>(addrCall, &Hook_SwapModeRebalance)) {
				const auto restore = [](std::uintptr_t site, std::span<const std::uint8_t> original) {
					if (!VerifyBytes(site, original) && !REL::WriteSafe(site, original)) {
						REX::ERROR("STQC: SwapModeRebalance rollback failed at 0x{:X}.", site);
					}
				};
				restore(addrTarget, origTargetBytes);
				restore(addrSelect, origSelectBytes);
				REX::ERROR("STQC: Failed to install SwapModeRebalance SmartCap hooks; attempted rollback.");
				return false;
			}

			REX::INFO(
				"STQC: Installed SmartCap-aware SwapModeRebalance hooks (call @ 0x{:X}, select @ 0x{:X} -> 0x{:X} [{}B], target @ 0x{:X} -> 0x{:X} [{}B]).",
				addrCall,
				addrSelect,
				pStubSel,
				stubSel.bytes.size(),
				addrTarget,
				pStubTgt,
				stubTgt.bytes.size());
			return true;
		}

		bool InstallMenuLagFixHook(std::uintptr_t a_base)
		{
			static constexpr std::uint8_t kExpThunk[] = {
				0x48, 0x83, 0xC1, 0x10,        // add rcx, 10h
				0xE9, 0x87, 0xF8, 0xFF, 0xFF   // jmp 0x142A4BAE0
			};

			const auto addrThunk    = a_base + kRvaTickThunk;
			const auto addrThunkJmp = a_base + kRvaTickThunkJmp;

			if (!VerifyBytes(addrThunk, kExpThunk)) {
				REX::WARN("STQC: Starfield.exe signature mismatch for ScreenSizeBasedLOD::Tick — skipping Menu Lag Fix hook.");
				return false;
			}

			g_origScreenSizeTick = OriginalTarget<ScreenSizeTickFn>(addrThunkJmp);
			const auto origTarget = REL::GetTrampoline().write_jmp<5>(addrThunkJmp, &Hook_ScreenSizeBasedLOD_Tick);
			if (!origTarget) {
				REX::ERROR("STQC: Failed to install ScreenSizeBasedLOD::Tick JMP5 hook.");
				return false;
			}

			REX::INFO("STQC: Installed MenuLagFix/Watchdog hook on ScreenSizeBasedLOD::Tick (orig @ 0x{:X}).", origTarget);
			return true;
		}

		// =========================================================================
		// Diagnostic Freeze Stack-Sampler (only active when bFreezeStackSampler=1)
		// Captures a single Module+RVA for Main/Tick/Hot CPU threads + RAM/Commit
		// and PageFault deltas whenever active gameplay stalls >= 1.15s.
		// =========================================================================
		std::uint64_t SampleInstructionPointer(DWORD a_tid) noexcept
		{
			if (a_tid == 0 || a_tid == GetCurrentThreadId()) {
				return 0;
			}
			HANDLE hThread = OpenThread(
				THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
				FALSE,
				a_tid);
			if (!hThread) {
				return 0;
			}

			// A suspended thread may own loader/unwind locks. Resolve modules only after resume.
			CONTEXT ctx{};
			ctx.ContextFlags = CONTEXT_CONTROL;
			BOOL captured = FALSE;
			if (GetProcessIdOfThread(hThread) == GetCurrentProcessId() &&
			    SuspendThread(hThread) != static_cast<DWORD>(-1)) {
				captured = GetThreadContext(hThread, &ctx);
				ResumeThread(hThread);
			}
			CloseHandle(hThread);
			return captured ? ctx.Rip : 0;
		}

		[[nodiscard]] std::string FormatAddrModuleRva(std::uint64_t a_addr)
		{
			HMODULE hMod = nullptr;
			if (GetModuleHandleExA(
					GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCSTR>(static_cast<std::uintptr_t>(a_addr)),
					&hMod) &&
			    hMod) {
				const auto path = ModulePath(reinterpret_cast<REX::W32::HMODULE>(hMod));
				const auto baseName = path.empty() ? "unknown" : PathToUtf8(path.filename());
				const auto rva = a_addr - reinterpret_cast<std::uintptr_t>(hMod);
				return std::format("{}+0x{:08X}", baseName, rva);
			}
			return std::format("0x{:016X}", a_addr);
		}

		struct ThreadCpuSample
		{
			DWORD         tid{ 0 };
			std::uint64_t kernel100ns{ 0 };
			std::uint64_t user100ns{ 0 };
		};

		[[nodiscard]] std::uint64_t FileTimeToU64(const FILETIME& a_ft) noexcept
		{
			return (static_cast<std::uint64_t>(a_ft.dwHighDateTime) << 32) |
			       static_cast<std::uint64_t>(a_ft.dwLowDateTime);
		}

		[[nodiscard]] std::unordered_map<DWORD, ThreadCpuSample> SnapshotProcessThreadCpu(DWORD a_selfTid)
		{
			std::unordered_map<DWORD, ThreadCpuSample> out;
			const DWORD pid = GetCurrentProcessId();
			HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
			if (snap == INVALID_HANDLE_VALUE) {
				return out;
			}
			THREADENTRY32 te{};
			te.dwSize = sizeof(te);
			if (Thread32First(snap, &te)) {
				do {
					if (te.th32OwnerProcessID == pid && te.th32ThreadID != a_selfTid) {
						HANDLE ht = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
						if (ht) {
							FILETIME ct{}, et{}, kt{}, ut{};
							if (GetThreadTimes(ht, &ct, &et, &kt, &ut)) {
								out.emplace(te.th32ThreadID, ThreadCpuSample{
									te.th32ThreadID,
									FileTimeToU64(kt),
									FileTimeToU64(ut) });
							}
							CloseHandle(ht);
						}
					}
				} while (Thread32Next(snap, &te));
			}
			CloseHandle(snap);
			return out;
		}

		struct ProcMemSnapshot
		{
			std::uint64_t workingSetMB{ 0 };
			std::uint64_t privateMB{ 0 };
			std::uint64_t pageFaults{ 0 };
			std::uint64_t sysCommitMB{ 0 };
			std::uint64_t sysCommitLimitMB{ 0 };
			std::uint64_t availPhysMB{ 0 };
		};

		[[nodiscard]] ProcMemSnapshot QueryProcMemSnapshot() noexcept
		{
			ProcMemSnapshot s{};
			PROCESS_MEMORY_COUNTERS_EX pmc{};
			pmc.cb = sizeof(pmc);
			if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
				s.workingSetMB = pmc.WorkingSetSize / (1024ULL * 1024ULL);
				s.privateMB    = pmc.PrivateUsage / (1024ULL * 1024ULL);
				s.pageFaults   = pmc.PageFaultCount;
			}
			MEMORYSTATUSEX ms{};
			ms.dwLength = sizeof(ms);
			if (GlobalMemoryStatusEx(&ms)) {
				s.availPhysMB      = ms.ullAvailPhys / (1024ULL * 1024ULL);
				s.sysCommitLimitMB = ms.ullTotalPageFile / (1024ULL * 1024ULL);
				s.sysCommitMB      = (ms.ullTotalPageFile - ms.ullAvailPageFile) / (1024ULL * 1024ULL);
			}
			return s;
		}

		struct SampledThreadTarget
		{
			DWORD       tid{ 0 };
			const char* role{ "HOT" };
			double      userMs{ 0.0 };
			double      kernelMs{ 0.0 };
		};

		void LogSampledThreads(
			const char*                             a_passLabel,
			std::uint64_t                           a_stallMs,
			const std::vector<SampledThreadTarget>& a_targets,
			const ProcMemSnapshot&                  a_mem,
			std::uint64_t                           a_deltaPageFaults)
		{
			const auto vram = QueryDxgiVram();
			REX::WARN(
				"STQC: [FREEZE SAMPLER {}] stall={} ms | VRAM={}/{} MB ({}%), Shared={} MB | ProcWS={} MB, Priv={} MB, dFaults=+{} | SysCommit={}/{} MB, AvailRAM={} MB",
				a_passLabel,
				a_stallMs,
				vram.localUsageMB,
				vram.localBudgetMB,
				vram.localPct,
				vram.nonLocalUsageMB,
				a_mem.workingSetMB,
				a_mem.privateMB,
				a_deltaPageFaults,
				a_mem.sysCommitMB,
				a_mem.sysCommitLimitMB,
				a_mem.availPhysMB);

			for (const auto& t : a_targets) {
				if (g_stopping.load(std::memory_order_acquire) || !g_freezeSamplerEnabled.load(std::memory_order_acquire)) {
					return;
				}
				const auto ip = SampleInstructionPointer(t.tid);
				REX::WARN(
					"STQC:   [{} tid={} cpu=+{:.0f}ms (u={:.0f}/k={:.0f})] {}",
					t.role,
					t.tid,
					t.userMs + t.kernelMs,
					t.userMs,
					t.kernelMs,
					ip ? FormatAddrModuleRva(ip) : "<unavailable>");
			}
		}

		void FreezeSamplerThreadProc()
		{
			const DWORD   selfTid          = GetCurrentThreadId();
			std::uint64_t lastSampledMs    = 0;
			std::uint64_t lastSampledTick  = 0;
			REX::INFO("STQC: [FREEZE SAMPLER] Instruction sampler armed (threshold=1150 ms, mainTid={}).",
				g_mainThreadId.load(std::memory_order_acquire));

			while (!g_stopping.load(std::memory_order_acquire)) {
				std::this_thread::sleep_for(std::chrono::milliseconds(200));

				if (g_stopping.load(std::memory_order_acquire) ||
				    !g_freezeSamplerEnabled.load(std::memory_order_acquire) ||
				    !g_dxgiReady.load(std::memory_order_acquire)) {
					continue;
				}
				if (g_isLoadingMenuOpen.load(std::memory_order_acquire) ||
				    g_isMainMenuOpen.load(std::memory_order_acquire) ||
				    g_isMenuPaused.load(std::memory_order_acquire) ||
				    g_purgeActive.load(std::memory_order_acquire) ||
				    g_maxSeenHandle.load(std::memory_order_relaxed) < 128u) {
					continue;
				}

				const auto lastTick = g_lastTickMs.load(std::memory_order_relaxed);
				const auto now      = NowMs();
				if (lastTick == 0 || now <= lastTick || lastTick == lastSampledTick) {
					continue;
				}
				const auto stallMs = now - lastTick;
				if (stallMs < 1000ULL || stallMs >= 15000ULL) {
					continue;
				}
				if (lastSampledMs != 0 && (now - lastSampledMs) < 6000ULL) {
					continue;
				}

				const auto memBefore = QueryProcMemSnapshot();
				const auto cpuSnap1  = SnapshotProcessThreadCpu(selfTid);
				std::this_thread::sleep_for(std::chrono::milliseconds(150));

				// Confirm the freeze is still active after the 150 ms CPU measurement window
				if (g_stopping.load(std::memory_order_acquire) ||
				    !g_freezeSamplerEnabled.load(std::memory_order_acquire) ||
				    g_lastTickMs.load(std::memory_order_relaxed) != lastTick ||
				    g_isLoadingMenuOpen.load(std::memory_order_acquire) ||
				    g_isMainMenuOpen.load(std::memory_order_acquire) ||
				    g_isMenuPaused.load(std::memory_order_acquire)) {
					continue;
				}

				const auto cpuSnap2  = SnapshotProcessThreadCpu(selfTid);
				const auto memPass1  = QueryProcMemSnapshot();
				const auto nowPass1  = NowMs();
				lastSampledMs        = nowPass1;
				lastSampledTick      = lastTick;

				const DWORD mainTid = g_mainThreadId.load(std::memory_order_acquire);
				const DWORD tickTid = g_lastTickThreadId.load(std::memory_order_relaxed);

				auto calcDelta = [&](DWORD a_tid, double& a_u, double& a_k) {
					a_u = 0.0;
					a_k = 0.0;
					const auto it2 = cpuSnap2.find(a_tid);
					const auto it1 = cpuSnap1.find(a_tid);
					if (it2 != cpuSnap2.end() && it1 != cpuSnap1.end()) {
						if (it2->second.user100ns >= it1->second.user100ns) {
							a_u = static_cast<double>(it2->second.user100ns - it1->second.user100ns) / 10000.0;
						}
						if (it2->second.kernel100ns >= it1->second.kernel100ns) {
							a_k = static_cast<double>(it2->second.kernel100ns - it1->second.kernel100ns) / 10000.0;
						}
					}
				};

				std::vector<SampledThreadTarget> targets;
				std::unordered_set<DWORD>        seen;

				if (mainTid != 0) {
					double u = 0.0, k = 0.0;
					calcDelta(mainTid, u, k);
					targets.push_back({ mainTid, "MAIN", u, k });
					seen.insert(mainTid);
				}
				if (tickTid != 0 && seen.insert(tickTid).second) {
					double u = 0.0, k = 0.0;
					calcDelta(tickTid, u, k);
					targets.push_back({ tickTid, "TICK", u, k });
				}

				std::vector<SampledThreadTarget> hot;
				for (const auto& [tid, s2] : cpuSnap2) {
					if (seen.contains(tid)) {
						continue;
					}
					double u = 0.0, k = 0.0;
					calcDelta(tid, u, k);
					if (u + k >= 10.0) {
						hot.push_back({ tid, "HOT", u, k });
					}
				}
				std::sort(hot.begin(), hot.end(), [](const SampledThreadTarget& a, const SampledThreadTarget& b) {
					return (a.userMs + a.kernelMs) > (b.userMs + b.kernelMs);
				});
				for (std::size_t i = 0; i < hot.size() && i < 4; ++i) {
					targets.push_back(hot[i]);
				}

				const std::uint64_t dFaults1 = (memPass1.pageFaults >= memBefore.pageFaults)
				                                   ? (memPass1.pageFaults - memBefore.pageFaults)
				                                   : 0ULL;
				LogSampledThreads("Pass1", nowPass1 - lastTick, targets, memPass1, dFaults1);

				// Optional Pass2 (+450 ms) if freeze is still ongoing to distinguish spinning vs waiting
				std::this_thread::sleep_for(std::chrono::milliseconds(450));
				if (!g_stopping.load(std::memory_order_acquire) &&
				    g_freezeSamplerEnabled.load(std::memory_order_acquire) &&
				    g_lastTickMs.load(std::memory_order_relaxed) == lastTick &&
				    !g_isLoadingMenuOpen.load(std::memory_order_acquire) &&
				    !g_isMainMenuOpen.load(std::memory_order_acquire) &&
				    !g_isMenuPaused.load(std::memory_order_acquire)) {
					const auto memPass2 = QueryProcMemSnapshot();
					const auto nowPass2 = NowMs();
					const std::uint64_t dFaults2 = (memPass2.pageFaults >= memPass1.pageFaults)
					                                   ? (memPass2.pageFaults - memPass1.pageFaults)
					                                   : 0ULL;
					if (targets.size() > 4) {
						targets.resize(4);
					}
					LogSampledThreads("Pass2", nowPass2 - lastTick, targets, memPass2, dFaults2);
				}
			}
		}
	}

	void EngineHooks::Install()
	{
		if (g_hooksAttempted.exchange(true, std::memory_order_acq_rel)) {
			return;
		}

		const auto base = REX::FModule::GetExecutingModule().GetBaseAddress();
		if (!base) {
			REX::ERROR("STQC: Failed to resolve Starfield.exe base address; native hooks disabled.");
			return;
		}
		g_exeBase = base;
		if (g_mainThreadId.load(std::memory_order_relaxed) == 0) {
			g_mainThreadId.store(GetCurrentThreadId(), std::memory_order_release);
		}

		const bool resOk = InstallBSResIdHook(base);
		if (!resOk) {
			BeginEarlyBindings();
		}
		const bool capOk = InstallSmartCapCaptureHooks(base);
		const bool degOk = InstallDegradeHooks(base);
		if (!capOk || !degOk) {
			FinishEarlyBindings();
		}
		const bool swapRebalOk = degOk ? InstallSwapRebalanceHook(base) : false;
		const bool decayOk = InstallMenuDecayFixHook(base);
		const bool menuOk  = InstallMenuLagFixHook(base);
		(void)BindPendingEvictGuard(base);
		(void)BindSafeMeshVramGuard(base);
		(void)InstallDxgiBudgetSyncHook(base);
		(void)BindDisplaySettingCallback(base);
		(void)BindRebuildAnisoSamplers(base);
		const bool rtPurgeOk = InstallRenderThreadPurgeHook(base);

		g_smartCapHooksInstalled.store(capOk, std::memory_order_release);
		g_bsResIdHookInstalled.store(resOk, std::memory_order_release);
		g_degradeHooksInstalled.store(degOk, std::memory_order_release);
		g_swapRebalanceHookInstalled.store(swapRebalOk, std::memory_order_release);
		g_menuDecayHookInstalled.store(decayOk, std::memory_order_release);
		g_menuLagHookInstalled.store(menuOk, std::memory_order_release);
		g_rtPurgeHookInstalled.store(rtPurgeOk, std::memory_order_release);
	}

	void EngineHooks::InitWatchdog()
	{
		// Start background work at kPostDataLoad, outside Wine/Proton DLL init.
		if (g_smartCapHooksInstalled.load(std::memory_order_acquire) &&
		    g_degradeHooksInstalled.load(std::memory_order_acquire)) {
			if (!StartWorker(g_signageWork, ScanSignage)) {
				FinishEarlyBindings();
			}
		}
		(void)RefreshNvSTFixInteropImpl(true);
		EnsureDxgiAdapter();
		(void)RefreshDlssRuntimeInfoImpl(true);
	}

	DlssRuntimeInfo EngineHooks::RefreshDlssRuntimeInfo(bool a_logDetails) noexcept
	{
		return RefreshDlssRuntimeInfoImpl(a_logDetails);
	}

	DlssRuntimeInfo EngineHooks::GetCachedDlssRuntimeInfo() noexcept
	{
		std::scoped_lock lock{ g_dlssInfoMutex };
		return g_cachedDlssInfo;
	}

	NvSTFixRuntimeInfo EngineHooks::RefreshNvSTFixInterop(bool a_logDetails) noexcept
	{
		return RefreshNvSTFixInteropImpl(a_logDetails);
	}

	NvSTFixRuntimeInfo EngineHooks::GetCachedNvSTFixInterop() noexcept
	{
		std::scoped_lock lock{ g_nvstfixInfoMutex };
		return g_cachedNvSTFixInfo;
	}

	void EngineHooks::RegisterMenuSink()
	{
		if (g_menuSinkRegistered.load(std::memory_order_acquire)) {
			return;
		}
		if (auto* ui = RE::UI::GetSingleton()) {
			ui->RegisterSink<RE::MenuOpenCloseEvent>(&MenuLagSink::GetSingleton());
			g_menuSinkRegistered.store(true, std::memory_order_release);
			if (g_menuDecayHookInstalled.load(std::memory_order_acquire)) {
				REX::INFO("STQC: Registered RE::UI MenuOpenCloseEvent sink for surgical MenuDecayFix (all menus + post-close cooldown; 3D previews unblocked).");
			} else {
				REX::INFO("STQC: Registered RE::UI MenuOpenCloseEvent sink for fallback MenuLagFix (PauseMenu only).");
			}
		}
	}

	void EngineHooks::ResetMenuState()
	{
		std::scoped_lock lock{ g_menuMutex };
		g_openPauseMenus.clear();
		g_isMenuPaused.store(false, std::memory_order_release);
		g_isPauseOnlyMenuOpen.store(false, std::memory_order_release);
		g_is3DPreviewMenuOpen.store(false, std::memory_order_release);
		g_isPhotoModeOpen.store(false, std::memory_order_release);
		g_isMainMenuOpen.store(false, std::memory_order_release);
		g_resumeAtTickMs.store(0, std::memory_order_release);
		g_pauseOnlyCooldownUntilMs.store(0, std::memory_order_release);
		g_menuDecayCooldownFlag = 0;
	}

	bool EngineHooks::UpdateSpaceState(bool a_inSpace) noexcept
	{
		if (g_largeTextureMode.load(std::memory_order_acquire) != 1) {
			return false;
		}
		if (g_inSpace.exchange(a_inSpace, std::memory_order_relaxed) != a_inSpace) {
			REX::INFO("STQC: 4K+ space override {}.", a_inSpace ? "active" : "inactive");
		}
		return true;
	}

	void EngineHooks::SetDegradeMode(
		std::int32_t a_capTier,
		std::int32_t a_fallbackOffset,
		bool         a_smartCapEnabled,
		bool         a_protectSignageOnVeryLow,
		bool         a_allowWarmOffscreenCache,
		std::int32_t a_largeTextureMode,
		bool         a_protectHeroTextures,
		bool         a_smartCapPbrAux) noexcept
	{
		if (a_largeTextureMode != 0 && (!g_smartCapHooksInstalled.load(std::memory_order_acquire) || !AreDegradeHooksActive())) {
			REX::WARN("STQC: 4K+ override unavailable without texture metadata and mip hooks.");
			a_largeTextureMode = 0;
		}
		if (g_largeTextureMode.exchange(a_largeTextureMode, std::memory_order_acq_rel) != a_largeTextureMode) {
			g_inSpace.store(false, std::memory_order_relaxed);
			REX::INFO("STQC: 4K+ texture override mode={} (0=off, 1=space, 2=always).", a_largeTextureMode);
		}
		g_capTier.store(std::clamp(a_capTier, -1, 2), std::memory_order_relaxed);
		g_userDegradeOffset.store(std::clamp(a_fallbackOffset, -3, 6), std::memory_order_relaxed);
		g_smartCapEnabled.store(a_smartCapEnabled, std::memory_order_relaxed);
		g_smartCapPbrAux.store(a_smartCapPbrAux, std::memory_order_relaxed);
		g_protectSignageOnVeryLow.store(a_protectSignageOnVeryLow, std::memory_order_relaxed);
		g_protectHeroTextures.store(a_protectHeroTextures, std::memory_order_relaxed);
		g_warmOffscreenRequested.store(a_allowWarmOffscreenCache, std::memory_order_relaxed);
		if (!a_allowWarmOffscreenCache) {
			g_offscreenMaxDeg.store(kOffscreenWarmOff, std::memory_order_relaxed);
		}
	}

	std::uint32_t EngineHooks::ApplyStreamingBudget(const EngineTextureProfile& a_profile) noexcept
	{
		std::scoped_lock lock{ g_purgeMutex };
		RestoreFgDamperIfActive();
		DisableMemoryPosturingLocked("ApplyStreamingBudget"sv);
		g_watchdogSuspendedIgnoreBudget.store(false, std::memory_order_release);
		std::uint32_t ok = WriteEngineSettingHook("uiMaximumIncreasePerIterationScreenSize:Textures"sv, a_profile.maxIncreasePerIterMB);
		if (g_purgeStage != PurgeStage::Idle) {
			// Leave the temporary evacuation values in place. The latest preset wins at restore.
			g_purgeOrigMinDecrease = a_profile.minDecreasePerIterMB;
			g_purgeOrigMinFreeBudget = a_profile.minimumFreeBudgetMB;
			g_purgeOrigIgnoreBudget = a_profile.ignoreGPUBudget;
			g_purgeFlushedTextures = true;
			g_purgeModifiedMinFree = true;
			g_purgeModifiedIgnoreBudget = true;
			return ok + 3;
		}
		ok += WriteEngineSettingHook("uiMinimumDecreasePerIterationScreenSize:Textures"sv, a_profile.minDecreasePerIterMB);
		ok += WriteEngineSettingHook("uiMinimumFreeBudget:Textures"sv, a_profile.minimumFreeBudgetMB);
		ok += WriteEngineSettingHook("bIgnoreGPUBudget:Textures"sv, a_profile.ignoreGPUBudget);
		return ok;
	}

	void EngineHooks::RestoreMemoryPosturingIfNeeded() noexcept
	{
		std::scoped_lock lock{ g_purgeMutex };
		if (g_restoreMemoryPosturing && WriteEngineSettingHook<bool>("bEnableMemoryPosturing:LOD"sv, true)) {
			g_restoreMemoryPosturing = false;
		}
	}

	void EngineHooks::SetMenuLagFixConfig(bool a_enabled, std::uint32_t a_cooldownMs, bool a_debugLog) noexcept
	{
		{
			std::scoped_lock lock{ g_purgeMutex };
			g_menuLagFixEnabled.store(a_enabled, std::memory_order_release);
			RefreshDecayGateLocked();
		}
		g_menuCooldownMs.store(std::min<std::uint32_t>(a_cooldownMs, 5000), std::memory_order_release);
		g_menuLagDebugLog.store(a_debugLog, std::memory_order_release);
		if (!a_enabled) {
			ResetMenuState();
		}
	}

	void EngineHooks::SetVramWatchdogConfig(bool a_enabled, std::uint32_t a_holdMs, bool a_debugLog) noexcept
	{
		std::scoped_lock lock{ g_purgeMutex };
		g_vramWatchdogEnabled.store(a_enabled, std::memory_order_release);
		g_vramWatchdogHoldMs.store(std::clamp<std::uint32_t>(a_holdMs, 1000, 15000), std::memory_order_release);
		g_vramWatchdogDebugLog.store(a_debugLog, std::memory_order_release);
		if (!a_enabled) {
			g_panicBoost.store(0, std::memory_order_relaxed);
			RestoreWatchdogIgnoreBudgetIfNeeded();
		}
	}

	void EngineHooks::SetMeshVramGuardConfig(bool a_active, bool a_debugLog) noexcept
	{
		std::scoped_lock lock{ g_meshGuardMutex };
		g_meshGuardRequested.store(a_active, std::memory_order_release);
		g_meshGuardDebugLog.store(a_debugLog, std::memory_order_release);
		if (!a_active && g_meshBaseCaptured && g_meshGuardAppliedTier.load(std::memory_order_relaxed) != 0) {
			ApplyMeshThresholdTierLocked(0, "config-off");
		}
	}

	void EngineHooks::SetCameraReachConfig(
		bool                        a_enabled,
		float                       a_firstPersonScale,
		float                       a_thirdPersonScale,
		const std::array<float, 4>& a_baseScreenSize,
		const std::array<float, 4>& a_baseLodDist,
		bool                        a_debugLog,
		float                       a_baseReachScale,
		bool                        a_smoothTransitions) noexcept
	{
		std::scoped_lock lock{ g_cameraReachMutex };
		g_cameraAwareEnabled.store(a_enabled, std::memory_order_release);
		g_smoothTransitionsEnabled.store(a_smoothTransitions, std::memory_order_release);
		g_cameraDebugLog.store(a_debugLog, std::memory_order_relaxed);
		g_firstPersonReachScale   = std::clamp(a_firstPersonScale, 0.35f, 2.00f);
		g_thirdPersonReachScale   = std::clamp(a_thirdPersonScale, 0.35f, 2.00f);
		g_cameraBaseReachScale    = std::clamp(a_baseReachScale, 0.35f, 2.00f);
		g_cameraBaseScreenSize    = a_baseScreenSize;
		g_cameraBaseLodDist       = a_baseLodDist;
		g_cameraBaseCurvesValid   = true;
		g_appliedCameraReachScale = 1.00f;  // Apply() just wrote the 1.0x base curve
		if (!a_enabled) {
			g_cameraInThirdPerson.store(false, std::memory_order_release);
			g_cameraVramClamped = false;
			return;
		}
		const bool  thirdPerson    = g_cameraInThirdPerson.load(std::memory_order_relaxed);
		const float desiredScale   = thirdPerson ? g_thirdPersonReachScale : g_firstPersonReachScale;
		const float effectiveScale = g_cameraVramClamped ? std::min(desiredScale, 1.0f) : desiredScale;
		ApplyCameraReachScaleLocked(effectiveScale);
	}

	bool EngineHooks::SetKeepUpscalerInMenusMode(std::int32_t a_mode) noexcept
	{
		std::scoped_lock lock{ g_vramMutex };
		g_keepUpscalerMode.store(std::clamp<std::int32_t>(a_mode, 0, 2), std::memory_order_release);
		return UpdateMenuUpscalerLocked(a_mode == 1 || (a_mode == 2 && ShouldAutoKeepUpscalerInMenus(GetCachedDlssRuntimeInfo())));
	}

	bool EngineHooks::RebuildAnisotropicSamplers(float a_maxAniso) noexcept
	{
		return CallRebuildAnisoSamplersSEH(std::clamp(a_maxAniso, 1.0f, 16.0f));
	}

	std::uint64_t EngineHooks::GetTotalSystemRamMB() noexcept
	{
		MEMORYSTATUSEX ms{};
		ms.dwLength = sizeof(ms);
		return GlobalMemoryStatusEx(&ms) ? (ms.ullTotalPhys / (1024ULL * 1024ULL)) : 0ULL;
	}

	std::uint64_t EngineHooks::GetDedicatedVramMB() noexcept
	{
		return g_dedicatedVramMB.load(std::memory_order_acquire);
	}

	void EngineHooks::SetPurgeConfig(std::int32_t a_vkCode, bool a_autoOnLockup, std::int32_t a_dlssStrategy) noexcept
	{
		g_purgeHotkeyVK.store(std::clamp<std::int32_t>(a_vkCode, 0, 255), std::memory_order_relaxed);
		g_autoPurgeOnLockup.store(a_autoOnLockup, std::memory_order_relaxed);
		g_purgeDlssStrategy.store(std::clamp<std::int32_t>(a_dlssStrategy, 0, 2), std::memory_order_relaxed);
	}

	void EngineHooks::SetFreezeStackSamplerEnabled(bool a_enabled) noexcept
	{
		g_freezeSamplerEnabled.store(a_enabled, std::memory_order_release);
		if (a_enabled) {
			StartWorker(g_samplerWork, [](PTP_CALLBACK_INSTANCE instance, void*, PTP_WORK) noexcept {
				CallbackMayRunLong(instance);
				try {
					FreezeSamplerThreadProc();
				} catch (const std::exception& e) {
					REX::WARN("STQC: Freeze sampler stopped: {}", e.what());
				}
			});
		}
	}

	void EngineHooks::StopBackgroundWork() noexcept
	{
		PTP_WORK workers[2]{};
		{
			std::scoped_lock lock{ g_workerMutex };
			g_stopping.store(true, std::memory_order_release);
			workers[0] = std::exchange(g_samplerWork, nullptr);
			workers[1] = std::exchange(g_signageWork, nullptr);
		}
		for (auto* work : workers) {
			if (work) {
				WaitForThreadpoolWorkCallbacks(work, TRUE);
				CloseThreadpoolWork(work);
			}
		}
		FinishEarlyBindings();
	}

	void EngineHooks::LogSmartCapStats(std::string_view a_reason)
	{
		const std::uint32_t limit = std::min<std::uint32_t>(g_maxSeenHandle.load(std::memory_order_relaxed) + 1, kMaxTrackedHandles);
		std::uint32_t       buckets[4]{};
		std::uint32_t       worldDeg[4]{};
		std::uint32_t       signDeg[4]{};
		std::uint32_t       ba2Count       = 0;
		std::uint32_t       ddsCount       = 0;
		std::uint32_t       protectedCount = 0;
		std::uint32_t       heroCount      = 0;
		std::uint32_t       apparelCount   = 0;
		std::uint32_t       pbrAuxCount    = 0;

		for (std::uint32_t i = 0; i < limit; ++i) {
			const std::uint32_t packed = g_texCapTable[i].load(std::memory_order_relaxed);
			if ((packed & kEntryValidBit) == 0) {
				continue;
			}
			const std::uint32_t b = (packed >> 25) & 3u;
			++buckets[b];
			if ((packed & kEntrySourceBA2) != 0) {
				++ba2Count;
			} else {
				++ddsCount;
			}
			const std::uint32_t cd = (packed >> 29) & 7u;
			if ((packed & (kEntryHeroBit | kEntryWeaponHeroBit)) != 0) {
				++heroCount;
			}
			if ((packed & kEntryThirdPersonHeroBit) != 0) {
				++apparelCount;
			}
			if ((packed & kEntryPbrAuxBit) != 0) {
				++pbrAuxCount;
			}
			if ((packed & kEntryProtectedBit) != 0) {
				++protectedCount;
				if (cd < 7u) {
					++signDeg[std::min<std::uint32_t>(cd, 3u)];
				}
			} else if (cd < 7u) {
				++worldDeg[std::min<std::uint32_t>(cd, 3u)];
			}
		}

		const std::uint32_t total          = ba2Count + ddsCount;
		const std::uint32_t indexed        = g_scanProtectedIndexed.load(std::memory_order_relaxed) +
		                                     g_runtimeProtectedIndexed.load(std::memory_order_relaxed);
		const std::uint32_t heroIndexed    = g_scanHeroIndexed.load(std::memory_order_relaxed) +
		                                     g_runtimeHeroIndexed.load(std::memory_order_relaxed);
		const std::uint32_t apparelIndexed = g_scanApparelIndexed.load(std::memory_order_relaxed) +
		                                     g_runtimeApparelIndexed.load(std::memory_order_relaxed);
		const std::uint32_t pbrAuxIndexed  = g_scanPbrAuxIndexed.load(std::memory_order_relaxed) +
		                                     g_runtimePbrAuxIndexed.load(std::memory_order_relaxed);
		const char*         camLabel       =
			!g_cameraAwareEnabled.load(std::memory_order_relaxed) ? "Off" :
			g_cameraProbeDisabled.load(std::memory_order_relaxed) ? "Unavail" :
			g_cameraInThirdPerson.load(std::memory_order_relaxed) ? "3P" : "1P";
		float camScale = 1.0f;
		{
			std::scoped_lock lock{ g_cameraReachMutex };
			camScale = g_appliedCameraReachScale;
		}
		const std::int32_t  tier       = g_capTier.load(std::memory_order_relaxed);
		const bool          signage1K  = g_protectSignageOnVeryLow.load(std::memory_order_relaxed);
		const char*         tierName   =
			(!g_smartCapEnabled.load(std::memory_order_relaxed) || tier < 0) ? "Off(Offset)" :
			(tier == 0) ? (signage1K ? "512px(Signage=1K)" : "512px") :
			(tier == 1) ? "1K" : "2K";
		const auto        vram      = QueryDxgiVram();
		const auto        ram       = QueryProcessRamMB();
		const auto        eng       = ReadEngineBudgetSnapshot();
		const auto        pools     = GetPoolSnapshot();
		const auto        dlss      = GetCachedDlssRuntimeInfo();
		const std::int32_t warmDeg  = g_offscreenMaxDeg.load(std::memory_order_relaxed);
		const char*       warmLabel =
			(warmDeg == 1) ? "Mip1" :
			(warmDeg == 2) ? "Mip2" : "Off";

		const auto staleFixes = static_cast<std::uint64_t>(
			_InterlockedCompareExchange64(reinterpret_cast<volatile long long*>(&g_checkBudgetStaleFixes), 0, 0));
		const char* gmPrioLabel =
			g_nvstfixDemoteTexActive.load(std::memory_order_relaxed) ? "nvSTFix" :
			(g_lastAppliedGmDemote.load(std::memory_order_relaxed) ? "LOW" : "NORM");
		const auto meshSnap      = ReadMeshLodStatsSEH(g_meshSlotTablePtr);
		const auto meshGuardTier = g_meshGuardAppliedTier.load(std::memory_order_relaxed);
		const auto nvstSnap      = GetCachedNvSTFixInterop();
		const std::string nvstPhysSuffix =
			nvstSnap.nvmlTelemetryValid
				? std::format(" | nvSTFix(v{}) phys={}/{}MB free={}MB demoted={}MB uiRecomp={}",
					  nvstSnap.apiVersion,
					  nvstSnap.physUsedMiB,
					  nvstSnap.physTotalMiB,
					  nvstSnap.physFreeMiB,
					  nvstSnap.demotedMiB,
					  nvstSnap.uiRecompositionActive ? 1 : 0)
				: std::string{};

		REX::INFO(
			"STQC v{} SmartCap [{}]: tracked={} (BA2={}, DDS={}) | 4K+={}, 2K={}, 1K={}, <=512px={} | signage1K={}/{} (hits={}) hero={}/{} apparel3P={}/{} (hits={}) pbrAux={}/{} (hits={}) | cam={}({:.2f}x) smoothHold={} | worldDeg=[{},{},{},{}] signDeg=[{},{},{},{}] meshDeg=[{},{},{},{}](n={}) meshGuard=T{} | cap={} | warmOff={} | VRAM local={}/{} MB ({}%), shared={} MB{} | RAM ws={}MB priv={}MB | d3d12ma={}/{}MB rg={}({}) sl={}({}) gm={}({}) | engState={} pendingEvict={} MB (heals={}) | dlss={}.{}.{} (ovr={}, fg={}) | menuDecayPreserved={} | swapRebal=(blk={},clamp={}) | slSyncFree={} | dxgiSync=(b={},u={}) staleFix={} gmPrio={}({})",
			Version::DISPLAY,
			a_reason,
			total,
			ba2Count,
			ddsCount,
			buckets[3],
			buckets[2],
			buckets[1],
			buckets[0],
			protectedCount,
			indexed,
			g_signagePromotedHits.load(std::memory_order_relaxed),
			heroCount,
			heroIndexed,
			apparelCount,
			apparelIndexed,
			g_heroPromotedHits.load(std::memory_order_relaxed),
			pbrAuxCount,
			pbrAuxIndexed,
			g_pbrAuxCappedHits.load(std::memory_order_relaxed),
			camLabel,
			camScale,
			g_smoothHysteresisHits.load(std::memory_order_relaxed),
			worldDeg[0],
			worldDeg[1],
			worldDeg[2],
			worldDeg[3],
			signDeg[0],
			signDeg[1],
			signDeg[2],
			signDeg[3],
			meshSnap.deg[0],
			meshSnap.deg[1],
			meshSnap.deg[2],
			meshSnap.deg[3],
			meshSnap.multiLod,
			meshGuardTier,
			tierName,
			warmLabel,
			vram.localUsageMB,
			vram.localBudgetMB,
			vram.localPct,
			vram.nonLocalUsageMB,
			nvstPhysSuffix,
			ram.workingSetMB,
			ram.privateMB,
			pools.d3d12maBlockMB,
			pools.d3d12maAllocMB,
			pools.rgMB,
			pools.rgSlabs,
			pools.slMB,
			pools.slSlabs,
			pools.gpuMgrMB,
			pools.gpuMgrSlabs,
			eng.valid ? static_cast<int>(eng.budgetState) : -1,
			eng.valid ? (eng.pendingEvictBytes / (1024LL * 1024LL)) : 0LL,
			g_pendingEvictHeals.load(std::memory_order_relaxed),
			dlss.dlssMajor,
			dlss.dlssMinor,
			dlss.dlssPatch,
			dlss.driverOverrideActive || dlss.optiScalerDetected,
			dlss.anyFrameGenActive,
			ReadMenuDecayPreservedCount(),
			g_swapRebalanceBlocked.load(std::memory_order_relaxed),
			g_swapRebalanceClamped.load(std::memory_order_relaxed),
			g_slSyncFreeCount.load(std::memory_order_relaxed),
			g_dxgiBudgetSyncDrops.load(std::memory_order_relaxed),
			g_dxgiUsageSyncSpikes.load(std::memory_order_relaxed),
			staleFixes,
			gmPrioLabel,
			g_gmResidencyChanges.load(std::memory_order_relaxed));
	}

	bool EngineHooks::AreDegradeHooksActive() noexcept
	{
		return g_degradeHooksInstalled.load(std::memory_order_acquire);
	}

	bool EngineHooks::AreSmartCapHooksActive() noexcept
	{
		return g_smartCapHooksInstalled.load(std::memory_order_acquire) &&
		       g_degradeHooksInstalled.load(std::memory_order_acquire) &&
		       g_smartCapEnabled.load(std::memory_order_acquire);
	}

	bool EngineHooks::IsMenuDecayFixActive() noexcept
	{
		return g_menuDecayHookInstalled.load(std::memory_order_acquire) &&
		       g_menuLagFixEnabled.load(std::memory_order_acquire);
	}

	bool EngineHooks::IsMenuLagFixActive() noexcept
	{
		return (g_menuDecayHookInstalled.load(std::memory_order_acquire) ||
		        g_menuLagHookInstalled.load(std::memory_order_acquire)) &&
		       g_menuLagFixEnabled.load(std::memory_order_acquire);
	}

	bool EngineHooks::IsVramWatchdogActive() noexcept
	{
		return g_dxgiReady.load(std::memory_order_acquire) &&
		       g_degradeHooksInstalled.load(std::memory_order_acquire) &&
		       g_menuLagHookInstalled.load(std::memory_order_acquire) &&
		       g_vramWatchdogEnabled.load(std::memory_order_acquire);
	}
}
