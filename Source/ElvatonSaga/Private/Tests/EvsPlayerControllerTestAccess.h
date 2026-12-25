#pragma once

#include "EvsGameFramework.h"

// 自動試験から、キーやボタンの行いを直に呼ぶための入口（試験だけが使う）。
struct FEvsPlayerControllerTestAccess
{
	static void Confirm(AEvsPlayerController& C) { C.OnConfirm(); }
	// コマの終わりに回ってくる、待っている決定の行い。
	static void EndOfFrame(AEvsPlayerController& C) { C.ResolveQueuedConfirm(); }
	static void Menu(AEvsPlayerController& C) { C.OnMenu(); }
	static void Inventory(AEvsPlayerController& C) { C.OnToggleInventory(); }
	static void Pause(AEvsPlayerController& C) { C.OnPause(); }
	static void CursorUp(AEvsPlayerController& C) { C.OnCursorUp(); }
	static void CursorDown(AEvsPlayerController& C) { C.OnCursorDown(); }
	static void Pad(AEvsPlayerController& C, EvsPadInput::EPadAct Act) { C.RunPadAct(static_cast<uint8>(Act)); }
	static void PadB(AEvsPlayerController& C) { C.OnPadB(); }
	static bool HasOrder(const AEvsPlayerController& C) { return C.HasActiveOrder(); }
	static void ToggleKeyRing(AEvsPlayerController& C) { C.OnPartyRole(); }
	static void TabPrev(AEvsPlayerController& C) { C.OnTabPrev(); }
	static void PadRingBegin(AEvsPlayerController& C) { C.OnPadRingBegin(); }
	static void PadRingEnd(AEvsPlayerController& C, const FVector2D& Stick) { C.PadRingStick = Stick; C.OnPadRingEnd(); }
	static void TickMouse(AEvsPlayerController& C) { C.TickMouse(); }
	static void Select(AEvsPlayerController& C, const TArray<int32>& Persons) { C.SelectedPersons = Persons; }
	static void OpenMouseRing(AEvsPlayerController& C, const TArray<int32>& Persons) { C.SelectedPersons = Persons; C.OpenRing(FVector2D(640.0, 360.0)); }
};
