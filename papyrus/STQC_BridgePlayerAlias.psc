; STQC (Starfield Texture Quality Control)  Copyright (C) 2026  Alexhcx
;     This program comes with ABSOLUTELY NO WARRANTY; for details type `show w'.
;     This is free software, and you are welcome to redistribute it
;     under certain conditions.

Scriptname STQC_BridgePlayerAlias extends ReferenceAlias

STQC_BridgeQuestScript Property BridgeQuest Auto Const

Event OnPlayerLoadGame()
    if BridgeQuest
        BridgeQuest.HandlePlayerLoadGame()
    endif
EndEvent
