#pragma once

#include "CoreMinimal.h"
#include "EvsEvents.h"
#include "EvsGameSubsystems.h"

// イベントの編集画面の中身（DEC-291 の 4 節）。画面（SEvsEventPanel）とは分け、試験から直に動かせる。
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
	TArray<FEvsEventError> RewriteErrors;	// 画面で直した文を読み直して出た誤り（Errors にも入る）
	bool IsDirty() const { return !Text.Equals(SavedText, ESearchCase::CaseSensitive); }	// 大文字と小文字だけの直しも数える
};

// 映像の資産の名前か場所が変わった：章のデータ（GameData/chapters.json）の openingCinematic と cinematic の古い名前だけを書き直す（ほかは 1 字も変えない）。
// 書き直した数を返す。読めない・書けないときは 0 を返し、理由を OutMessage に入れる。当たる物が無ければ、ファイルに触らず、OutMessage も空。
EVSWORLDEDITOR_API int32 EvsRenameChapterCinematics(const FString& GameDataDir, const FString& OldObjectPath, const FString& NewObjectPath, FString& OutMessage);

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

// ファイルの側の変化（テキストエディタや AI が書き換えたもの。DEC-291(5)）。
struct EVSWORLDEDITOR_API FEvsEventDiskChanges
{
	TArray<FString> Changed;	// 書き換わった・増えた・消えたファイル（FEvsEventDoc の File の形）
	TArray<FString> Conflicts;	// そのうち、ここに保存していない直しがあり、中身も違うもの（どちらを残すか聞く）
	bool IsEmpty() const { return Changed.Num() == 0; }
};

// 映像の役の 1 つ（詳しい欄の「役の当てはめ」。DEC-291(5)(7)）。
struct EVSWORLDEDITOR_API FEvsEvCastRow
{
	FName Role;		// シーケンスの人物に付けた役の名前
	FName Who;		// 当てはめる人。空なら当てはめない
	bool bInSequence = true;	// 今のシーケンスにその役があるか（偽なら、台本にだけ書いてある）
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
	// 塊に入れる：すぐ上の命令（もし・場合を選ぶ・依頼。台詞なら映像も）の、中身のある最後の塊の終わりへ移す。出す：塊を持つ命令のすぐ後ろへ移す。
	// 入れてすぐ出すと元の並びに戻る。場合（when）そのものは入れることも出すこともできない。
	bool PushIn(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage);
	bool PullOut(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage);
	bool Copy(const FEvsEvRow& Row, FString& OutMessage);
	bool Paste(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage);
	bool SetField(const FEvsEvPath& Path, EEvsEvField Field, const FString& Value, FString& OutMessage);
	bool SetStart(FName Who, bool bTalk, bool bBump, bool bOnce, FString& OutMessage, bool bUse = false);

	// 映像の命令（手引き 43）。Path が映像の命令か、その中の台詞なら、その映像の命令。違えば nullptr。
	const FEvsEventCommand* FindCinematicOf(const FEvsEvPath& Path) const;
	// 「シーケンサーで開く」で開く映像の名前。選んだ行が映像の命令でも、その中でもなければ、理由を入れて false。
	bool GetCinematicToOpen(const FEvsEvRow& Row, FString& OutName, FString& OutMessage) const;
	// 映像の役の一覧：シーケンスにある役と、台本にだけ書いてある役。
	TArray<FEvsEvCastRow> GetCast(const FEvsEvPath& Path) const;
	// 役に人を当てはめる。Who が空なら、当てはめをやめる。
	bool SetCast(const FEvsEvPath& Path, FName Role, FName Who, FString& OutMessage);
	// 全部のイベントを確かめ直す（イベントは直さずに、シーケンスの側が変わったとき）。
	void RecheckAll();

	// 新しいイベントを作る（ID はファイルの名前にもなる。保存するまでファイルは作らない）。
	bool NewEvent(const FString& Id, FName Who, FString& OutMessage);
	// 直したイベントを全部書く。誤りがあっても書く（誤りのある間は、ゲームはそのイベントを動かさない）。書いた数を返す。
	// 読んだあとに、ほかでファイルが書き換えられていたら、そのファイルは書かずに知らせる（黙って上書きしない）。
	int32 SaveAll(FString& OutMessage);

	// ファイルの側の変化を探す。自分で保存した中身と同じなら、変化とは数えない。
	FEvsEventDiskChanges FindDiskChanges() const;
	// 変化を取り込む。ぶつかるもの（Conflicts）は、bKeepMine ならここの直しを残し（保存するとファイルを上書きする）、偽ならファイルの中身にする。
	// 変わったファイルの数を返す。
	int32 ApplyDiskChanges(bool bKeepMine, FString& OutMessage);

	// 映像の資産の名前か場所が変わった（資産の場所で渡す。例 /Game/A/SEQ_X.SEQ_X）：playCinematic の古い名前だけを、ファイルとここの両方で書き直す。
	// 台詞の文と、保存していないほかの直しには触らない。書き直したファイルの数を返す。書き直せなかったものは OutMessage に入れる。
	int32 RenameCinematic(const FString& OldObjectPath, const FString& NewObjectPath, FString& OutMessage);

	// 試しの印（4・7 節）：分かれ道のどちらを通すか。選べるのは、選んだイベントの条件に出るものだけ（出てくる順）。
	// 印はこの画面の中だけにあり、イベントにも遊びの記録にも書かない。
	TArray<FString> GetTrialConditions() const;
	bool IsTrialOn(const FString& Cond) const { return TrialOn.Contains(Cond); }
	void SetTrial(const FString& Cond, bool bOn);
	// 試しの印で進めたとき、Path の命令の次に窓に出る命令（台詞・依頼・報告）。Path が空なら、最初に出る命令。もう無ければ false。
	// 依頼は受けたものとして進む【仮】。印の分かれ道では通らない命令を選んでいれば、その命令から進めた先を返す。
	bool FindNextShown(const FEvsEvPath& Path, FEvsEvPath& OutNext) const;
	// 試しの場へ渡すものを作る（いまの文で流す）。From が空なら始めから。誤りのあるイベントは流せない。
	bool MakeTrial(const FEvsEvPath& From, FEvsEventTrial& Out, FString& OutMessage) const;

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
	static void ReadDoc(FEvsEventDoc& Doc, const FString& SavedText, const FString& Text);
	TMap<FString, bool> TrialValues() const;
	// 選んだイベントを JSON に書いて読み直し、全部を確かめ直す。
	void Rebuild();

	FString GameDataDir;
	FEvsMasterData Master;
	TArray<FEvsEventDoc> Docs;
	TArray<FEvsEventError> OtherErrors;
	int32 Selected = INDEX_NONE;
	TOptional<FEvsEventCommand> Clipboard;
	TSet<FString> TrialOn;	// 当てはまることにする条件
};
