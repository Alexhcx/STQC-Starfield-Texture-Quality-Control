; STQC (Starfield Texture Quality Control)  Copyright (C) 2026  Alexhcx
;     This program comes with ABSOLUTELY NO WARRANTY; for details type `show w'.
;     This is free software, and you are welcome to redistribute it
;     under certain conditions.

Scriptname STQC_Native Hidden Native

; ============================================================================
; STQC v1.0 — Native SFSE C++23 Bindings (STQC.dll)
; ============================================================================

bool Function IsDllLoaded() global native

; Pass -1 for each setting not present in the change event.
Function SyncGameplayOptions( \
    int aiTextureQuality, \
    int aiStreamingSpeed, \
    int aiVramPolicy, \
    int aiMipBias) global native

Function SyncGameplayOptionsEx( \
    int aiTextureQuality, \
    int aiStreamingSpeed, \
    int aiVramPolicy, \
    int aiMipBias, \
    int aiLargeTextureOverride) global native

Function SyncGameplayOptionsV3( \
    int aiTextureQuality, \
    int aiStreamingSpeed, \
    int aiVramPolicy, \
    int aiMipBias, \
    int aiLargeTextureOverride, \
    int aiDistanceReach) global native

; Returns true only while the effective mode is Space Only.
bool Function UpdateSpaceState(bool abInSpace) global native

Function LogMessage(string asMessage) global native
