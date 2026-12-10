Scriptname STQC_Native Hidden Native

; ============================================================================
; STQC v1.0 — Native SFSE C++23 Bindings (STQC.dll)
; ============================================================================

bool Function IsDllLoaded() global native

Function SyncGameplayOptions( \
    int aiTextureQuality, \
    int aiStreamingSpeed, \
    int aiVramPolicy, \
    int aiMipBias) global native

Function LogMessage(string asMessage) global native
