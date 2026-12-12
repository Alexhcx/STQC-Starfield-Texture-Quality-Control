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
    CheckNative(true)
EndEvent

Function HandlePlayerLoadGame()
    RegisterForGameplayOptionChangedEvent()
    CheckNative(true)
EndFunction

Event OnGameplayOptionChanged(GameplayOption[] aChangedOptions)
    ; The INI owns startup values. -1 leaves unrelated fields untouched, even
    ; when the save's menu values differ from manually edited INI settings.
    if !aChangedOptions
        return
    endif
    int iQuality = -1
    int iSpeed = -1
    int iVram = -1
    int iMip = -1
    if STQC_Opt_TextureQuality && aChangedOptions.Find(STQC_Opt_TextureQuality) >= 0
        iQuality = ReadIntOpt(STQC_Opt_TextureQuality, 2)
    endif
    if STQC_Opt_StreamingSpeed && aChangedOptions.Find(STQC_Opt_StreamingSpeed) >= 0
        iSpeed = ReadIntOpt(STQC_Opt_StreamingSpeed, 0)
    endif
    if STQC_Opt_VramPolicy && aChangedOptions.Find(STQC_Opt_VramPolicy) >= 0
        iVram = ReadIntOpt(STQC_Opt_VramPolicy, 0)
    endif
    if STQC_Opt_MipBias && aChangedOptions.Find(STQC_Opt_MipBias) >= 0
        iMip = ReadIntOpt(STQC_Opt_MipBias, 2)
    endif
    if iQuality >= 0 || iSpeed >= 0 || iVram >= 0 || iMip >= 0
        if CheckNative(false)
            STQC_Native.SyncGameplayOptions(iQuality, iSpeed, iVram, iMip)
        endif
    endif
EndEvent

int Function ReadIntOpt(GameplayOption akOpt, int aiDefault)
    if !akOpt
        return aiDefault
    endif
    return Math.Floor(akOpt.GetValue() + 0.5)
EndFunction

bool Function CheckNative(bool abAllowRetry)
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
            return false
        endif
    endif

    return true
EndFunction
