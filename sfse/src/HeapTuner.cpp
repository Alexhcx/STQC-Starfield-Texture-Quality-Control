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

// Self-contained D3D12 Heap Slab, D3D12MA, RenderGraph, and Reflection Probe VRAM Tuner.
// Compiled with SKIP_PRECOMPILE_HEADERS ON to stay completely isolated from CommonLibSF/REX headers.

#include "HeapTuner.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace STQC::HeapTuner
{
	namespace
	{
		// Verified against Starfield.exe v1.16.244.0 (ImageBase 0x140000000) in Ghidra.
		// Every hook checks exact prologue bytes before patching so future game updates fail safely.
		constexpr std::uintptr_t kRvaGlobalGpuMemoryManagerCtor   = 0x02AE24C0;
		constexpr std::uintptr_t kRvaRenderGraphResourcePoolCtor  = 0x02B0F790;
		constexpr std::uintptr_t kRvaD3D12MAAllocatorInit         = 0x02ADC280;
		constexpr std::uintptr_t kRvaUpdateReflectionProbes       = 0x029B83A0;
		constexpr std::uintptr_t kRvaReflectionProbeRenderOptsGet = 0x014339B0;

		constexpr std::uintptr_t kRvaEnableTinyTexturesPoolBool   = 0x05940938;
		constexpr std::uintptr_t kRvaReflectionsResolutionU32     = 0x059260D8;
		constexpr std::uintptr_t kRvaReflectionProbeArraySizeU32  = 0x05923A20;
		constexpr std::uintptr_t kRvaReflectionProbeStorageTable  = 0x05975100;

		// 0x142AE24C0: MOV [RSP+8],RCX; PUSH RBP..R14 (15 bytes; next inst PUSH R15 at +15)
		constexpr std::array<std::uint8_t, 15> kPrologueGmCtor = {
			0x48, 0x89, 0x4C, 0x24, 0x08,
			0x55, 0x53, 0x56, 0x57,
			0x41, 0x54, 0x41, 0x55, 0x41, 0x56
		};

		// 0x142B0F790: PUSH RBP; MOV RBP,RSP; SUB RSP,0x80; MOV R8,RCX (15 bytes; next inst XOR R9D,R9D at +15)
		constexpr std::array<std::uint8_t, 15> kPrologueRgCtor = {
			0x40, 0x55,
			0x48, 0x8B, 0xEC,
			0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00,
			0x4C, 0x8B, 0xC1
		};

		// 0x142ADC280: PUSH RDI; PUSH R13; SUB RSP,0x58; MOV RDI,RCX; MOV RCX,[RDX+0x20] (15 bytes)
		constexpr std::array<std::uint8_t, 15> kPrologueD3D12MAInit = {
			0x40, 0x57,
			0x41, 0x55,
			0x48, 0x83, 0xEC, 0x58,
			0x48, 0x8B, 0xF9,
			0x48, 0x8B, 0x4A, 0x20
		};

		// 0x1429B83A0: PUSH RBX; PUSH RSI; PUSH RDI; SUB RSP,0x60; MOV RBX,[RIP+0x02FBCD51] (15 bytes; relocated)
		constexpr std::array<std::uint8_t, 15> kPrologueUpdateRefl = {
			0x40, 0x53,
			0x56,
			0x57,
			0x48, 0x83, 0xEC, 0x60,
			0x48, 0x8B, 0x1D, 0x51, 0xCD, 0xFB, 0x02
		};

		// 0x1414339B0: MOV [RSP+8],RBX; PUSH RDI; SUB RSP,0x40; MOV EDX,0xB8 (15 bytes; zero RIP-relative)
		constexpr std::array<std::uint8_t, 15> kPrologueReflOptsGet = {
			0x48, 0x89, 0x5C, 0x24, 0x08,
			0x57,
			0x48, 0x83, 0xEC, 0x40,
			0xBA, 0xB8, 0x00, 0x00, 0x00
		};

		// BlockAllocator struct offsets (FUN_142AE2400 / FUN_142AE0F50 / FUN_142AE18C0 / FUN_142AE1D60)
		constexpr std::size_t kBlkSlabsBeginOff = 0x00;
		constexpr std::size_t kBlkHeapSizeOff   = 0x18;
		constexpr std::size_t kBlkHeapTypeOff   = 0x20;
		constexpr std::size_t kBlkHeapAlignOff  = 0x38;
		constexpr std::size_t kBlkHeapFlagsOff  = 0x40;
		constexpr std::size_t kBlkMaxSlabOff    = 0xC0;

		// GlobalGpuMemoryManager pointer offsets (FUN_142AE24C0)
		constexpr std::size_t kGmBufferDefaultOff   = 0x38; // idx 0: BUFFERS_ONLY DEFAULT (Align 64KB, vanilla 64 MiB)
		constexpr std::size_t kGmBufferUploadOff    = 0x48; // idx 2: BUFFERS_ONLY UPLOAD  (Align 64KB, vanilla 64 MiB)
		constexpr std::size_t kGmTextureGeneralOff  = 0x68; // idx 6: NON_RT_DS_TEXTURES DEFAULT (Align 4MB, vanilla 64 MiB)
		constexpr std::size_t kGmTextureUploadOff   = 0x78; // idx 8: NON_RT_DS_TEXTURES UPLOAD  (Align 4MB, vanilla 64 MiB)
		constexpr std::size_t kGmTextureStreamedOff = 0x98; // Streamed NON_RT_DS_TEXTURES > 64KB (Align 4MB, vanilla 64 MiB)
		constexpr std::size_t kGmTextureTinyOff     = 0xA0; // Tiny NON_RT_DS_TEXTURES <= 64KB    (Align 4MB, vanilla 8 MiB)

		// RenderGraphResourcePool page size offset (FUN_142B0F790)
		constexpr std::size_t kRgPageSizeOff = 0x5F8;

		// D3D12MA::AllocatorPimpl & BlockVector offsets (FUN_142ADBFF0 / FUN_142ADC280 / FUN_142ADB7D0)
		constexpr std::size_t kD3d12maPreferredBlockSizeOff = 0xC0;
		constexpr std::size_t kD3d12maResourceHeapTierOff   = 0x250;
		constexpr std::size_t kD3d12maBlockVectorsOff       = 0x368;
		constexpr std::size_t kD3d12maBvHeapTypeOff         = 0x08;
		constexpr std::size_t kD3d12maBvHeapFlagsOff        = 0x1C;
		constexpr std::size_t kD3d12maBvPreferredSizeOff    = 0x20;
		constexpr std::size_t kD3d12maBvExplicitSizeOff     = 0x38;

		constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;
		constexpr std::uint64_t kMaxBlockAllocatorSlabBytes = 252ULL * kMiB;

		using CtorFn        = void*(__fastcall*)(void* thisPtr);
		using D3D12MAInitFn = HRESULT(__fastcall*)(void* allocatorPimpl, const void* desc);
		using VoidFn        = void(__fastcall*)();
		using PtrRetFn      = void*(__fastcall*)();

		std::atomic<LogCallback> g_logCb{ nullptr };
		std::atomic<bool>        g_installed{ false };
		Options                  g_opts{};
		std::uintptr_t           g_exeBase = 0;
		std::uint8_t*            g_trampolinePage = nullptr;
		std::size_t              g_trampolineCursor = 0;

		CtorFn        g_origGmCtor      = nullptr;
		CtorFn        g_origRgCtor      = nullptr;
		D3D12MAInitFn g_origD3D12MAInit = nullptr;
		VoidFn        g_origUpdateRefl  = nullptr;
		PtrRetFn      g_origReflOptsGet = nullptr;

		std::uint32_t g_targetReflRes       = 0;
		std::uint32_t g_targetReflArraySize = 0;

		void LogFmt(int a_level, const char* a_fmt, ...) noexcept
		{
			auto cb = g_logCb.load(std::memory_order_acquire);
			if (!cb) {
				return;
			}
			char buf[1024]{};
			va_list ap;
			va_start(ap, a_fmt);
			std::vsnprintf(buf, sizeof(buf), a_fmt, ap);
			va_end(ap);
			cb(a_level, buf);
		}

		void WriteAbsJump14(std::uint8_t* a_dst, std::uintptr_t a_targetAddr) noexcept
		{
			a_dst[0] = 0xFF;
			a_dst[1] = 0x25;
			a_dst[2] = 0x00;
			a_dst[3] = 0x00;
			a_dst[4] = 0x00;
			a_dst[5] = 0x00;
			std::memcpy(a_dst + 6, &a_targetAddr, sizeof(a_targetAddr));
		}

		std::uint8_t* AllocTrampolineSlot64() noexcept
		{
			if (!g_trampolinePage) {
				g_trampolinePage = static_cast<std::uint8_t*>(
					VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
				if (!g_trampolinePage) {
					LogFmt(2, "STQC HeapTuner: VirtualAlloc failed for trampoline page (err=%lu).", GetLastError());
					return nullptr;
				}
			}

			const std::size_t slotOffset = (g_trampolineCursor + 63u) & ~static_cast<std::size_t>(63u);
			if (slotOffset + 64u > 4096u) {
				LogFmt(2, "STQC HeapTuner: Trampoline page exhausted.");
				return nullptr;
			}
			g_trampolineCursor = slotOffset + 64u;
			return g_trampolinePage + slotOffset;
		}

		bool PatchTargetJump(const char* a_name, std::uintptr_t a_targetAddr, std::size_t a_patchLen, void* a_detourAddr) noexcept
		{
			auto* target = reinterpret_cast<std::uint8_t*>(a_targetAddr);
			DWORD oldProt = 0;
			if (!VirtualProtect(target, a_patchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
				LogFmt(2, "STQC HeapTuner: VirtualProtect failed at %s (err=%lu).", a_name, GetLastError());
				return false;
			}

			WriteAbsJump14(target, reinterpret_cast<std::uintptr_t>(a_detourAddr));
			for (std::size_t i = 14u; i < a_patchLen; ++i) {
				target[i] = 0x90;
			}

			DWORD dummyProt = 0;
			VirtualProtect(target, a_patchLen, oldProt, &dummyProt);
			FlushInstructionCache(GetCurrentProcess(), target, a_patchLen);
			return true;
		}

		template <typename FnPtr>
		bool InstallDetour(
			const char* a_name,
			std::uintptr_t a_targetAddr,
			const std::uint8_t* a_expectedPrologue,
			std::size_t a_patchLen,
			void* a_detourAddr,
			FnPtr* a_outTrampoline) noexcept
		{
			if (a_patchLen < 14u || a_patchLen > 18u) {
				return false;
			}

			auto* target = reinterpret_cast<std::uint8_t*>(a_targetAddr);
			if (std::memcmp(target, a_expectedPrologue, a_patchLen) != 0) {
				LogFmt(1, "STQC HeapTuner: Prologue mismatch at %s (0x%llX) — skipping hook (unsupported game version or conflicting mod).",
					a_name, static_cast<unsigned long long>(a_targetAddr));
				return false;
			}

			std::uint8_t* tramp = AllocTrampolineSlot64();
			if (!tramp) {
				return false;
			}

			std::memcpy(tramp, target, a_patchLen);
			WriteAbsJump14(tramp + a_patchLen, a_targetAddr + a_patchLen);
			FlushInstructionCache(GetCurrentProcess(), tramp, 64);

			if (!PatchTargetJump(a_name, a_targetAddr, a_patchLen, a_detourAddr)) {
				return false;
			}

			*a_outTrampoline = reinterpret_cast<FnPtr>(tramp);
			LogFmt(0, "STQC HeapTuner: Hooked %s at 0x%llX.", a_name, static_cast<unsigned long long>(a_targetAddr));
			return true;
		}

		bool InstallUpdateReflDetour(std::uintptr_t a_targetAddr, void* a_detourAddr) noexcept
		{
			auto* target = reinterpret_cast<std::uint8_t*>(a_targetAddr);
			if (std::memcmp(target, kPrologueUpdateRefl.data(), kPrologueUpdateRefl.size()) != 0) {
				LogFmt(1, "STQC HeapTuner: Prologue mismatch at UpdateReflectionProbes (0x%llX) — skipping hook.",
					static_cast<unsigned long long>(a_targetAddr));
				return false;
			}

			std::uint8_t* tramp = AllocTrampolineSlot64();
			if (!tramp) {
				return false;
			}

			// Bytes 0..7: PUSH RBX; PUSH RSI; PUSH RDI; SUB RSP, 0x60
			std::memcpy(tramp, target, 8);
			// Bytes 8..17: MOV RBX, imm64 (address of DAT_145975100)
			const std::uintptr_t storageTablePtrAddr = g_exeBase + kRvaReflectionProbeStorageTable;
			tramp[8] = 0x48;
			tramp[9] = 0xBB;
			std::memcpy(tramp + 10, &storageTablePtrAddr, sizeof(storageTablePtrAddr));
			// Bytes 18..20: MOV RBX, qword ptr [RBX]
			tramp[18] = 0x48;
			tramp[19] = 0x8B;
			tramp[20] = 0x1B;
			// Bytes 21..34: JMP [target + 15]
			WriteAbsJump14(tramp + 21, a_targetAddr + 15);
			FlushInstructionCache(GetCurrentProcess(), tramp, 64);

			if (!PatchTargetJump("UpdateReflectionProbes", a_targetAddr, 15, a_detourAddr)) {
				return false;
			}

			g_origUpdateRefl = reinterpret_cast<VoidFn>(tramp);
			LogFmt(0, "STQC HeapTuner: Hooked UpdateReflectionProbes at 0x%llX.", static_cast<unsigned long long>(a_targetAddr));
			return true;
		}

		void TuneBlockAllocator(std::uint8_t* a_gm, std::size_t a_gmOffset, const char* a_label, std::uint32_t a_targetMB) noexcept
		{
			auto* blk = *reinterpret_cast<std::uint8_t**>(a_gm + a_gmOffset);
			if (!blk) {
				LogFmt(0, "STQC HeapTuner:   %-26s (gm+0x%02zX) -> nullptr (not created)", a_label, a_gmOffset);
				return;
			}

			const auto slabsBegin = *reinterpret_cast<const std::uint64_t*>(blk + kBlkSlabsBeginOff);
			const auto curHeapSz  = *reinterpret_cast<const std::uint64_t*>(blk + kBlkHeapSizeOff);
			const auto curMaxSlab = *reinterpret_cast<const std::uint64_t*>(blk + kBlkMaxSlabOff);
			const auto heapType   = *reinterpret_cast<const std::uint32_t*>(blk + kBlkHeapTypeOff);
			const auto heapAlign  = *reinterpret_cast<const std::uint64_t*>(blk + kBlkHeapAlignOff);
			const auto heapFlags  = *reinterpret_cast<const std::uint32_t*>(blk + kBlkHeapFlagsOff);

			if (a_targetMB == 0) {
				LogFmt(0, "STQC HeapTuner:   %-26s (gm+0x%02zX) -> untouched (%llu MiB, type=%u, align=%llu KiB, flags=0x%X)",
					a_label, a_gmOffset,
					static_cast<unsigned long long>(curHeapSz / kMiB),
					heapType,
					static_cast<unsigned long long>(heapAlign / 1024ULL),
					heapFlags);
				return;
			}

			if (slabsBegin != 0 || curHeapSz != curMaxSlab || heapAlign == 0) {
				LogFmt(1, "STQC HeapTuner:   %-26s (gm+0x%02zX) -> SKIPPED invariant check failed (slabs=0x%llX heap=%llu max=%llu align=%llu)",
					a_label, a_gmOffset,
					static_cast<unsigned long long>(slabsBegin),
					static_cast<unsigned long long>(curHeapSz),
					static_cast<unsigned long long>(curMaxSlab),
					static_cast<unsigned long long>(heapAlign));
				return;
			}

			std::uint64_t newBytes = static_cast<std::uint64_t>(a_targetMB) * kMiB;
			if (newBytes < 4ULL * kMiB) {
				newBytes = 4ULL * kMiB;
			}
			if (newBytes > kMaxBlockAllocatorSlabBytes) {
				newBytes = kMaxBlockAllocatorSlabBytes;
			}
			if ((newBytes % heapAlign) != 0) {
				newBytes = ((newBytes + heapAlign - 1ULL) / heapAlign) * heapAlign;
				if (newBytes > kMaxBlockAllocatorSlabBytes) {
					newBytes = (kMaxBlockAllocatorSlabBytes / heapAlign) * heapAlign;
				}
			}

			*reinterpret_cast<std::uint64_t*>(blk + kBlkHeapSizeOff) = newBytes;
			*reinterpret_cast<std::uint64_t*>(blk + kBlkMaxSlabOff)  = newBytes;

			LogFmt(0, "STQC HeapTuner:   %-26s (gm+0x%02zX) -> %llu MiB -> %llu MiB (type=%u, align=%llu KiB, flags=0x%X, maxCap=%llu MiB)",
				a_label, a_gmOffset,
				static_cast<unsigned long long>(curHeapSz / kMiB),
				static_cast<unsigned long long>(newBytes / kMiB),
				heapType,
				static_cast<unsigned long long>(heapAlign / 1024ULL),
				heapFlags,
				static_cast<unsigned long long>((newBytes / kMiB) * 256ULL));
		}

		void* __fastcall Hook_GlobalGpuMemoryManager_Ctor(void* a_thisPtr)
		{
			if (g_opts.enableTinyTexturesPool >= 0 && g_exeBase != 0) {
				auto* tinyFlag = reinterpret_cast<std::uint8_t*>(g_exeBase + kRvaEnableTinyTexturesPoolBool);
				const std::uint8_t oldVal = *tinyFlag;
				const std::uint8_t newVal = g_opts.enableTinyTexturesPool ? 1u : 0u;
				if (oldVal != newVal) {
					*tinyFlag = newVal;
					LogFmt(0, "STQC HeapTuner: bEnableTinyTexturesPool: %u -> %u", oldVal, newVal);
				}
			}

			void* result = g_origGmCtor(a_thisPtr);
			auto* gm = reinterpret_cast<std::uint8_t*>(result);
			if (!gm) {
				return result;
			}

			LogFmt(0, "STQC HeapTuner: GlobalGpuMemoryManager::ctor completed — tuning BlockAllocator slabs:");
			TuneBlockAllocator(gm, kGmTextureGeneralOff,  "GeneralTextures(DEFAULT)",  g_opts.generalTextureSlabMB);
			TuneBlockAllocator(gm, kGmTextureStreamedOff, "StreamedTextures(DEFAULT)", g_opts.streamedTextureSlabMB);
			TuneBlockAllocator(gm, kGmTextureTinyOff,     "TinyTextures(DEFAULT)",     g_opts.tinyTextureSlabMB);
			TuneBlockAllocator(gm, kGmBufferDefaultOff,   "Buffers(DEFAULT)",          g_opts.bufferSlabMB);
			TuneBlockAllocator(gm, kGmBufferUploadOff,    "Buffers(UPLOAD)",           g_opts.uploadBufferSlabMB);
			TuneBlockAllocator(gm, kGmTextureUploadOff,   "Textures(UPLOAD)",          g_opts.uploadTextureSlabMB);

			return result;
		}

		void* __fastcall Hook_RenderGraphResourcePool_Ctor(void* a_thisPtr)
		{
			void* result = g_origRgCtor(a_thisPtr);
			auto* rg = reinterpret_cast<std::uint8_t*>(result);
			if (!rg || g_opts.renderGraphPageMB == 0) {
				return result;
			}

			const std::uint64_t oldBytes = *reinterpret_cast<const std::uint64_t*>(rg + kRgPageSizeOff);
			std::uint32_t clampedMB = g_opts.renderGraphPageMB;
			if (clampedMB < 16u) clampedMB = 16u;
			if (clampedMB > 256u) clampedMB = 256u;
			clampedMB = ((clampedMB + 3u) / 4u) * 4u;

			const std::uint64_t newBytes = static_cast<std::uint64_t>(clampedMB) * kMiB;
			*reinterpret_cast<std::uint64_t*>(rg + kRgPageSizeOff) = newBytes;

			LogFmt(0, "STQC HeapTuner: RenderGraphResourcePool::ctor pageSize: %llu MiB -> %llu MiB",
				static_cast<unsigned long long>(oldBytes / kMiB),
				static_cast<unsigned long long>(newBytes / kMiB));

			return result;
		}

		HRESULT __fastcall Hook_D3D12MA_AllocatorPimpl_Init(void* a_allocatorPimpl, const void* a_desc)
		{
			auto* alloc = reinterpret_cast<std::uint8_t*>(a_allocatorPimpl);

			std::uint64_t oldBlockBytes = 0;
			std::uint64_t newBlockBytes = 0;
			bool patched = false;

			if (alloc && g_opts.d3d12maBlockMB > 0) {
				oldBlockBytes = *reinterpret_cast<const std::uint64_t*>(alloc + kD3d12maPreferredBlockSizeOff);
				std::uint32_t clampedMB = g_opts.d3d12maBlockMB;
				if (clampedMB < 4u) clampedMB = 4u;
				if (clampedMB > 256u) clampedMB = 256u;
				clampedMB = ((clampedMB + 3u) / 4u) * 4u;
				newBlockBytes = static_cast<std::uint64_t>(clampedMB) * kMiB;

				if (oldBlockBytes > 0 && (oldBlockBytes % (64ULL * 1024ULL)) == 0) {
					*reinterpret_cast<std::uint64_t*>(alloc + kD3d12maPreferredBlockSizeOff) = newBlockBytes;
					patched = true;
				}
			}

			const HRESULT hr = g_origD3D12MAInit(a_allocatorPimpl, a_desc);

			if (SUCCEEDED(hr) && alloc && patched) {
				const auto heapTier = *reinterpret_cast<const std::uint32_t*>(alloc + kD3d12maResourceHeapTierOff);
				const std::size_t bvCount = (heapTier < 2u) ? 9u : 3u;
				const bool setExplicit = (newBlockBytes < 32ULL * kMiB);
				std::size_t explicitCount = 0;

				for (std::size_t i = 0; i < bvCount; ++i) {
					auto* bv = *reinterpret_cast<std::uint8_t**>(alloc + kD3d12maBlockVectorsOff + i * sizeof(void*));
					if (!bv) {
						continue;
					}
					if (setExplicit) {
						*reinterpret_cast<std::uint8_t*>(bv + kD3d12maBvExplicitSizeOff) = 1u;
						++explicitCount;
					}
				}

				LogFmt(0, "STQC HeapTuner: D3D12MA::AllocatorPimpl::Init (Tier=%u) preferredBlock: %llu MiB -> %llu MiB (bvCount=%zu, explicit=%zu)",
					heapTier,
					static_cast<unsigned long long>(oldBlockBytes / kMiB),
					static_cast<unsigned long long>(newBlockBytes / kMiB),
					bvCount,
					explicitCount);
			}

			return hr;
		}

		void __fastcall Hook_UpdateReflectionProbes()
		{
			if (g_targetReflRes != 0 && g_exeBase != 0) {
				auto* pRes = reinterpret_cast<std::uint32_t*>(g_exeBase + kRvaReflectionsResolutionU32);
				const std::uint32_t cur = *pRes;
				if (cur != g_targetReflRes) {
					*pRes = g_targetReflRes;
					LogFmt(0, "STQC HeapTuner: uReflectionsResolution: %u -> %u", cur, g_targetReflRes);
				}
			}

			g_origUpdateRefl();
		}

		void* __fastcall Hook_ReflectionProbeRenderOptions_Get()
		{
			if (g_targetReflArraySize != 0 && g_exeBase != 0) {
				auto* pArr = reinterpret_cast<std::uint32_t*>(g_exeBase + kRvaReflectionProbeArraySizeU32);
				const std::uint32_t cur = *pArr;
				if (cur != g_targetReflArraySize) {
					*pArr = g_targetReflArraySize;
					LogFmt(0, "STQC HeapTuner: uReflectionProbeArraySize: %u -> %u", cur, g_targetReflArraySize);
				}
			}

			return g_origReflOptsGet();
		}

		std::uint32_t SanitizeReflectionRes(std::uint32_t a_val) noexcept
		{
			if (a_val == 0u) return 0u;
			if (a_val <= 64u) return 64u;
			if (a_val <= 128u) return 128u;
			return 256u;
		}

		std::uint32_t SanitizeReflectionArraySize(std::uint32_t a_val) noexcept
		{
			if (a_val == 0u) return 0u;
			if (a_val < 4u) return 4u;
			if (a_val > 32u) return 32u;
			return a_val;
		}
	}

	void SetLogCallback(LogCallback a_cb) noexcept
	{
		g_logCb.store(a_cb, std::memory_order_release);
	}

	bool Install(const Options& a_opts) noexcept
	{
		if (g_installed.exchange(true, std::memory_order_acq_rel)) {
			return true;
		}

		g_opts = a_opts;
		g_targetReflRes       = SanitizeReflectionRes(a_opts.reflectionProbeResolution);
		g_targetReflArraySize = SanitizeReflectionArraySize(a_opts.reflectionProbeArraySize);

		// Coexistence guard: if the standalone experimental VramHeapTuner.dll is still installed, skip to avoid double-hooking.
		if (GetModuleHandleW(L"VramHeapTuner.dll") != nullptr) {
			LogFmt(1, "STQC HeapTuner: Standalone VramHeapTuner.dll detected — skipping STQC HeapTuner hooks (remove VramHeapTuner.dll to use STQC's integrated module).");
			return true;
		}

		const bool anyHeapTuning =
			a_opts.enabled && (
				a_opts.enableTinyTexturesPool >= 0 ||
				a_opts.generalTextureSlabMB > 0 ||
				a_opts.streamedTextureSlabMB > 0 ||
				a_opts.tinyTextureSlabMB > 0 ||
				a_opts.bufferSlabMB > 0 ||
				a_opts.uploadBufferSlabMB > 0 ||
				a_opts.uploadTextureSlabMB > 0 ||
				a_opts.d3d12maBlockMB > 0 ||
				a_opts.renderGraphPageMB > 0);

		const bool anyReflTuning = (g_targetReflRes != 0 || g_targetReflArraySize != 0);

		LogFmt(0, "STQC HeapTuner: Config (heapEnabled=%d tinyPool=%d genTex=%uMiB streamTex=%uMiB tinyTex=%uMiB buf=%uMiB upBuf=%uMiB upTex=%uMiB d3d12ma=%uMiB rgPage=%uMiB | reflRes=%u reflProbes=%u)",
			a_opts.enabled ? 1 : 0,
			a_opts.enableTinyTexturesPool,
			a_opts.generalTextureSlabMB,
			a_opts.streamedTextureSlabMB,
			a_opts.tinyTextureSlabMB,
			a_opts.bufferSlabMB,
			a_opts.uploadBufferSlabMB,
			a_opts.uploadTextureSlabMB,
			a_opts.d3d12maBlockMB,
			a_opts.renderGraphPageMB,
			g_targetReflRes,
			g_targetReflArraySize);

		if (!anyHeapTuning && !anyReflTuning) {
			LogFmt(0, "STQC HeapTuner: All heap & reflection overrides disabled via INI — no hooks installed.");
			return true;
		}

		g_exeBase = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
		if (!g_exeBase) {
			LogFmt(2, "STQC HeapTuner: GetModuleHandleW(nullptr) returned null.");
			return false;
		}

		bool allOk = true;

		if (a_opts.enabled) {
			const bool needGm =
				a_opts.enableTinyTexturesPool >= 0 ||
				a_opts.generalTextureSlabMB > 0 ||
				a_opts.streamedTextureSlabMB > 0 ||
				a_opts.tinyTextureSlabMB > 0 ||
				a_opts.bufferSlabMB > 0 ||
				a_opts.uploadBufferSlabMB > 0 ||
				a_opts.uploadTextureSlabMB > 0;

			if (needGm) {
				allOk &= InstallDetour(
					"GlobalGpuMemoryManager::ctor",
					g_exeBase + kRvaGlobalGpuMemoryManagerCtor,
					kPrologueGmCtor.data(),
					kPrologueGmCtor.size(),
					reinterpret_cast<void*>(&Hook_GlobalGpuMemoryManager_Ctor),
					&g_origGmCtor);
			}

			if (a_opts.renderGraphPageMB > 0) {
				allOk &= InstallDetour(
					"RenderGraphResourcePool::ctor",
					g_exeBase + kRvaRenderGraphResourcePoolCtor,
					kPrologueRgCtor.data(),
					kPrologueRgCtor.size(),
					reinterpret_cast<void*>(&Hook_RenderGraphResourcePool_Ctor),
					&g_origRgCtor);
			}

			if (a_opts.d3d12maBlockMB > 0) {
				allOk &= InstallDetour(
					"D3D12MA::AllocatorPimpl::Init",
					g_exeBase + kRvaD3D12MAAllocatorInit,
					kPrologueD3D12MAInit.data(),
					kPrologueD3D12MAInit.size(),
					reinterpret_cast<void*>(&Hook_D3D12MA_AllocatorPimpl_Init),
					&g_origD3D12MAInit);
			}
		}

		if (g_targetReflRes != 0) {
			allOk &= InstallUpdateReflDetour(
				g_exeBase + kRvaUpdateReflectionProbes,
				reinterpret_cast<void*>(&Hook_UpdateReflectionProbes));
		}

		if (g_targetReflArraySize != 0) {
			allOk &= InstallDetour(
				"ReflectionProbeRenderOptions::GetSingleton",
				g_exeBase + kRvaReflectionProbeRenderOptsGet,
				kPrologueReflOptsGet.data(),
				kPrologueReflOptsGet.size(),
				reinterpret_cast<void*>(&Hook_ReflectionProbeRenderOptions_Get),
				&g_origReflOptsGet);
		}

		return allOk;
	}
}
