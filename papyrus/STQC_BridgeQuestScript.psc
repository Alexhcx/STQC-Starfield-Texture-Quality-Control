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
    GameplayOption Property STQC_Opt_LargeTextureOverride Auto Const
    GameplayOption Property STQC_Opt_DistanceReach Auto Const
EndGroup

Group Messages
    Message Property STQC_Msg_DllMissing Auto Const
EndGroup

bool bDllWarned = false

Event OnQuestInit()
    HandlePlayerLoadGame()
EndEvent

Function HandlePlayerLoadGame()
    RegisterForGameplayOptionChangedEvent()
    CancelTimer(805)
    if CheckNative(true)
        RefreshSpaceState()
    endif
EndFunction

; A takeoff or landing can occur without changing the player's ship interior.
; Only Space Only mode re-arms this real-time timer. Never save a location to the INI.
Function RefreshSpaceState()
    Actor playerRef = Game.GetPlayer()
    bool inSpace = false
    if playerRef
        SpaceshipReference ship = playerRef.GetSpaceship()
        if ship
            inSpace = ship.IsInSpace()
        else
            inSpace = playerRef.IsInSpace()
        endif
    endif
    if STQC_Native.UpdateSpaceState(inSpace)
        StartTimer(1.0, 805)
    endif
EndFunction

Event OnTimer(int aiTimerID)
    if aiTimerID == 805
        RefreshSpaceState()
    endif
EndEvent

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
    int iOverride = -1
    int iReach = -1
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
    GameplayOption overrideOpt = STQC_Opt_LargeTextureOverride
    if !overrideOpt
        ; An existing save may have initialized the quest before this property existed.
        overrideOpt = Game.GetFormFromFile(0x000805, "STQC.esm") as GameplayOption
    endif
    if overrideOpt && aChangedOptions.Find(overrideOpt) >= 0
        iOverride = ReadIntOpt(overrideOpt, 1)
    endif
    GameplayOption reachOpt = STQC_Opt_DistanceReach
    if !reachOpt
        reachOpt = Game.GetFormFromFile(0x000806, "STQC.esm") as GameplayOption
    endif
    if reachOpt && aChangedOptions.Find(reachOpt) >= 0
        iReach = ReadIntOpt(reachOpt, 0)
    endif
    if iQuality >= 0 || iSpeed >= 0 || iVram >= 0 || iMip >= 0 || iOverride >= 0 || iReach >= 0
        if CheckNative(false)
            STQC_Native.SyncGameplayOptionsV3(iQuality, iSpeed, iVram, iMip, iOverride, iReach)
            if iOverride >= 0
                CancelTimer(805)
                RefreshSpaceState()
            endif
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
