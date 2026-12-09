#pragma once

#include "CoreMinimal.h"
#include "EvsEvents.h"
#include "EvsGameSubsystems.h"

// イベントの編集画面の中身（DEC-291 の 4 節。作る順の 3 段目）。画面（SEvsEventPanel）とは分け、試験から直に動かせる。
// 命令を直すたびに、イベントを JSON の文に書き（EvsEvent::ToJson）、その文を読み直して確かめる（EvsEvent::Parse・Validate）。
// そのため、命令の行の番号・誤りの行・JSON の区画の行が、いつも保存する文と一致する。
// JSON として読めないファイル（手で書いて壊れたもの）は、木では直せない（直すと読めなかった中身が消えるため）。誤りだけを出す。

// 1 つのイベントのファイル。
struct EVSWORLDEDITOR_API FEvsEventDoc
{
	FString Path;		// ファイルの場所（絶対）
	FString File;		// 誤りの頭に付ける名前（GameData/events/<名前>）
	FString SavedText;	// ファイルの中身（読んだ・保存したとき）。新しいイベントは空
	FString Text;		// いまの中身
	FEvsEventDef Def;
	bool bSyntaxOk = true;	// JSON として読めて、形が正しい（偽なら木では直せない）
	TArray<FEvsEventError> Errors;	// このファイルの誤り（形と中身）
	bool IsDirty() const { return Text != SavedText; }
};

// 命令の場所：イベントの do から、塊（Slot）と番号をたどる。
enum class EEvsEvSlot : uint8 { Do, Then, Else, Cases };
struct FEvsEvStep
{
	EEvsEvSlot Slot = EEvsEvSlot::Do;
	int32 Index = 0;
	bool operator==(const FEvsEvStep& Other) const { return Slot == Other.Slot && Index == Other.Index; }
};
using FEvsEvPath = TArray<FEvsEvStep>;

// 命令の並びの 1 行。
enum class EEvsEvRow : uint8
{
	Start,		// 始まり（きっかけ・相手・一度だけ）
	Command,	// 命令（choose の場合も 1 つの命令の行）
	Header,		// 塊の見出し（そうでなければ・受けたら・断ったら）。選ぶと、その塊の頭に足せる
	End,		// 塊の終わり（足す場所の目印。選ぶと、その塊の終わりに足せる）
};
struct EVSWORLDEDITOR_API FEvsEvRow
{
	EEvsEvRow Kind = EEvsEvRow::Command;
	int32 Depth = 0;
	FString Label;
	FEvsEvPath Path;	// Command：その命令。Header・End：塊を持つ命令（do の終わりは空）
	EEvsEvSlot Slot = EEvsEvSlot::Do;	// Header・End：どの塊か
	int32 Line = 0;		// JSON の行（Command と Start）
	FString Error;		// この行の誤り（無ければ空）
};

// 詳しい欄で直す項目。
enum class EEvsEvField : uint8 { Id, Who, Text, Cond, Name };

class EVSWORLDEDITOR_API FEvsEventEditModel
{
public:
	// GameData（マスターデータと events）を全部読む。直したまま保存していないものは捨てる。
	bool Load(const FString& GameDataDir, FString& OutMessage);
	const TArray<FEvsEventDoc>& GetDocs() const { return Docs; }
	const FEvsMasterData& GetMaster() const { return Master; }
	int32 FindDoc(FName EventId) const;
	bool SelectDoc(int32 Index);
	int32 GetSelectedDoc() const { return Selected; }
	const FEvsEventDoc* GetDoc() const { return Docs.IsValidIndex(Selected) ? &Docs[Selected] : nullptr; }
	bool HasDirty() const;
	// 全部のイベントの誤り（イベントの外の誤り、例えば話しかけのイベントの無い人も含む）。
	TArray<FEvsEventError> GetAllErrors() const;

	// 選んだイベントの命令の並び（字下げした木を 1 行ずつ）。
	TArray<FEvsEvRow> BuildRows() const;
	// 行の命令。無ければ nullptr。
	const FEvsEventCommand* FindCommand(const FEvsEvPath& Path) const;

	// 直す（選んだイベント）。どれも直せたら true で、OutSelect に直した後に選ぶ行の命令を返す。
	// Insert：Row が命令なら、その後ろ（choose の場合なら、その場合の do の頭）。見出しならその塊の頭、終わりの印ならその塊の終わり。
	bool Insert(const FEvsEvRow& Row, EEvsEventCommand Kind, FEvsEvPath& OutSelect, FString& OutMessage);
	// choose に場合を足す（Row が choose ならその終わり、場合ならその後ろ）。
	bool AddCase(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage);
	bool Remove(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage);
	bool Move(const FEvsEvRow& Row, int32 Delta, FEvsEvPath& OutSelect, FString& OutMessage);
	bool Copy(const FEvsEvRow& Row, FString& OutMessage);
	bool Paste(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage);
	bool SetField(const FEvsEvPath& Path, EEvsEvField Field, const FString& Value, FString& OutMessage);
	bool SetStart(FName Who, bool bTalk, bool bBump, bool bOnce, FString& OutMessage);

	// 新しいイベントを作る（ID はファイルの名前にもなる。保存するまでファイルは作らない）。
	bool NewEvent(const FString& Id, FName Who, FString& OutMessage);
	// 直したイベントを全部書く。誤りがあっても書く（誤りのある間は、ゲームはそのイベントを動かさない）。書いた数を返す。
	int32 SaveAll(FString& OutMessage);

	// 詳しい欄の選ぶ欄の中身（今あるものだけ）。
	TArray<FName> GetTalkers() const;
	TArray<FName> GetQuestsOf(FName Giver) const;
	TArray<FString> GetConditions() const;	// 選んだイベントで使える条件
	// 窓のプレビュー：命令の行が窓に出すもの（話す人の名前と文）。出さない命令なら false。
	bool GetPreview(const FEvsEvPath& Path, FString& OutSpeaker, FString& OutText) const;
	FString TalkerName(FName Id) const;

private:
	TArray<FEvsEventCommand>* ResolveBlock(FEvsEventDef& Def, const FEvsEvPath& Owner, EEvsEvSlot Slot) const;
	FEvsEventCommand* Resolve(FEvsEventDef& Def, const FEvsEvPath& Path) const;
	bool CanEdit(FString& OutMessage) const;
	// 選んだイベントを JSON に書いて読み直し、全部を確かめ直す。
	void Rebuild();
	void RecheckAll();

	FString GameDataDir;
	FEvsMasterData Master;
	TArray<FEvsEventDoc> Docs;
	TArray<FEvsEventError> OtherErrors;
	int32 Selected = INDEX_NONE;
	TOptional<FEvsEventCommand> Clipboard;
};
