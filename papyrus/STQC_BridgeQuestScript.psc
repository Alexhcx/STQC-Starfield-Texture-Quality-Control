Scriptname STQC_BridgeQuestScript extends Quest

; ============================================================================
; STQC v1.0 — Ultra-Thin SFSE Gameplay Options Bridge
; Syncs Starfield's native Settings -> Gameplay Options directly into STQC.dll
; to control the Texture Streamer live in both directions (VRAM saving or
; high-resolution enforcement).
; ============================================================================

Group GameplayOptions
    GameplayOption Property STQC_Opt_TextureQuality Auto Const
    GameplayOption Property STQC_Opt_StreamingSpeed Auto Const
    GameplayOption Property STQC_Opt_VramPolicy Auto Const
    GameplayOption Property STQC_Opt_MipBias Auto Const
EndGroup

Group Messages
    Message Property STQC_Msg_DllMissing Auto Const
EndGroup

bool bDllWarned = false

Event OnQuestInit()
    RegisterForGameplayOptionChangedEvent()
    SyncOptionsToNative(true)
EndEvent

Function HandlePlayerLoadGame()
    RegisterForGameplayOptionChangedEvent()
    SyncOptionsToNative(true)
EndFunction

Event OnGameplayOptionChanged(GameplayOption[] aChangedOptions)
    SyncOptionsToNative(false)
EndEvent

int Function ReadIntOpt(GameplayOption akOpt, int aiDefault)
    if !akOpt
        return aiDefault
    endif
    return Math.Floor(akOpt.GetValue() + 0.5)
EndFunction

Function SyncOptionsToNative(bool abAllowRetry)
    if !STQC_Native.IsDllLoaded()
        if abAllowRetry
            Utility.Wait(0.5)
        endif
        if !STQC_Native.IsDllLoaded()
            if !bDllWarned
                bDllWarned = true
                if STQC_Msg_DllMissing
                    STQC_Msg_DllMissing.Show()
                endif
                Debug.Trace("[STQC] WARNING: STQC.dll is not loaded! Launch Starfield via sfse_loader.exe.")
            endif
            return
        endif
    endif

    ; Defaults calibrated for 8 GB VRAM GPUs:
    ;   TextureQuality = 3 (Medium 2K)
    ;   StreamingSpeed = 0 (Auto -> 128 MB/iter)
    ;   VramPolicy     = 0 (Auto -> Safe 256/640 MB)
    ;   MipBias        = 2 (Sharp -0.25)
    int iQuality = ReadIntOpt(STQC_Opt_TextureQuality, 3)
    int iSpeed   = ReadIntOpt(STQC_Opt_StreamingSpeed, 0)
    int iVram    = ReadIntOpt(STQC_Opt_VramPolicy, 0)
    int iMip     = ReadIntOpt(STQC_Opt_MipBias, 2)

    STQC_Native.SyncGameplayOptions(iQuality, iSpeed, iVram, iMip)
EndFunction
