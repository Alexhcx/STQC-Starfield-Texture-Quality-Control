Scriptname STQC_BridgePlayerAlias extends ReferenceAlias

STQC_BridgeQuestScript Property BridgeQuest Auto Const

Event OnPlayerLoadGame()
    if BridgeQuest
        BridgeQuest.HandlePlayerLoadGame()
    endif
EndEvent
