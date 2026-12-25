// 窓での確認の一覧（開発用）。手での確認（仕様書/実装仕様/手での確認.md）の「未」の項目を、遊びの中で一つずつ見られるようにする。
// 座標は cm。座標が無い項目は矢印を出さない（場所は地図で探す）。配る版には出さない（-EvsReview のときだけ使う）。
#include "EvsReviewChecks.h"
#include "EvsReviewSettings.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

const TArray<FEvsReviewItem>& EvsReviewChecks::Items()
{
	static const TArray<FEvsReviewItem> Table = {
	{ TEXT("H-233"), TEXT("右ドラッグしながら歩く"), TEXT("窓をクリックしても矢印は消えない（右ボタンを押して動かしている間だけ消え、離すと押した所に戻る）。カメラを回している間も W・A・S・D で歩ける（回し続けると円を描く）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-234"), TEXT("町のいずみと札の神官"), TEXT("矢印はラムルーンの神殿の札の神官。いずみは イシュ かアーカサス城下の広場（青い印）。いずみで同行者の体力が全快し、毒と MP は残る。神官は、札が無いと「まもりふだ を 1 まい もらった」、持っていると「もう持っている。使ったら また来なさい」と出す"), true, FVector2D(318298.0, 210250.0) },
	{ TEXT("H-235"), TEXT("ダンジョンの中のいずみ"), TEXT("宝箱と敵のいない部屋にいずみがあり、同行者の体力が全快する。毒と MP は残る"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-236"), TEXT("いずみの詩人"), TEXT("いずみの横に詩人が立ち、話すと歌の一節が出る。泉ごとに歌が違い、順に聞くとファウの話がつながる"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-237"), TEXT("窓の枠"), TEXT("どの窓も、中が透けない黒・縁が白い線・角が丸い。字が縁に重ならない"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-238"), TEXT("ラバン城"), TEXT("町よりずっと大きい城（広い敷地に建物が多い）があり、広場のまわりに宿・道具屋・いずみ・詩人がいる。いずみで体力が全快し、詩人が歌を聞かせる"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-239"), TEXT("色つきのたま"), TEXT("ユリア島の洞窟で「みどりのたま」、ゴルゴンの迷宮で「あおのたま」が手に入る（持ち物に出る）。あかのたまはまだ無い"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-240"), TEXT("ラバン城の王と人々"), TEXT("王が尊大に話す。頼み事を受けて、がんやくを渡すと、あかのたまが手に入る。城の人々は 26 人いて、それぞれ台詞がある。武器屋で 10 品が買える"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-241"), TEXT("スレトのつめ（火）"), TEXT("火に強い敵には、ふつうの敵の半分の威力で当たる（守りを引く前に半分）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-242"), TEXT("ラバン城の 2 階のいずみ"), TEXT("2 階に敵はいない。いずみで全員の体力が全快する。詩人が歌を歌う。ラバン城の町の中にはいずみが無い"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-243"), TEXT("アルデラの位置"), TEXT("山の中の町アルデラ（仕様書の呼び名はラゴン城）に入れ、宿に泊まれる。水の上や急な坂に建っていない（DEC-307・455）"), true, FVector2D(-206000.0, 231200.0) },
	{ TEXT("H-244"), TEXT("ダンジョンの仕掛け（扉・スイッチ・鍵穴）"), TEXT("閉じた扉は石の壁のように通れない。スイッチのマスを踏むと扉が開き、鍵穴は「かぎ」を持って隣に立つと開いて鍵が 1 つ減る。扉の手前の部屋に鍵の宝箱がある。開けた扉は開いたまま残り、保存を読み込み直しても閉じ直らない（DEC-310・312）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-245"), TEXT("押す岩"), TEXT("岩（茶色の箱）が 0.5 秒ほどで 1 マス動く。壁・扉・宝箱の先へは動かない。板（床の印）に岩がのると扉が開く。ダンジョンを出て入り直すと岩が始めの場所へ戻り、開けた扉は開いたまま。押し心地（向きの判定・待ち時間）が合わなければ知らせる【仮】（DEC-312）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-246"), TEXT("アルデラの老王と神殿の関門"), TEXT("老王がいちばん上の段の広場に立ち、町の人 39 人が 6 つの段に分かれて立つ。話すと台詞が出る。関門の鍵穴は、鍵が無ければ通れず、鍵を持って隣に立つと開く（開けたら保存を読み込み直しても開いたまま）。台詞は【仮】なので、直したい所を知らせる（DEC-313・455）"), true, FVector2D(-206000.0, 231200.0) },
	{ TEXT("H-247"), TEXT("足場の悪い所（ぬかるみ・岩場）"), TEXT("川底に入ると歩く速さが落ち（ふだんの 0.4 倍・秒速 1.6m が 0.64m）、出ると元へ戻る。岩場の中はさらに遅い（0.3 倍・秒速 0.48m）。仲間は追従を続け、岩の列で進路が塞がると主人公の通った側へ回り込む。川底や岩場にいる敵も遅い。ぬかるみと岩場が重なる所は遅い方（0.3 倍）。遅すぎ・速すぎ、境目の位置が合わなければ知らせる【仮】（DEC-314。値は `GameData/footing_areas.json`）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-248"), TEXT("海・湖の岸で止まる"), TEXT("岸で止まり、水の中へ入らない。斜めに歩くと岸に沿って進む。仲間も水へ入らない。止まるときに引っかかったり、がたついたりしない。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-249"), TEXT("倒木・大岩の回り道（谷）"), TEXT("平地からは大岩の列で止まり、山崩れのまわりの輪も越えられない。川底の入口からだけ入れ、倒木を左右によけながら進む。町の中心から山崩れまで約 3 分。仲間も列を越えない。列で引っかかったり、がたついたりしない。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-250"), TEXT("第 1 章「舟の出ない朝」を通す"), TEXT("市場口の魚屋のそばで始まる。右上に「第 1 章　舟の出ない朝｜…」が出て、手順が進むと書き替わる。順番より先の人に話しても進まない。場所の手順は着いたときに場面の台詞が会話の窓に出る。小山の上から湖が見える。西の道の先に石段の上の城があり、門衛は階段の脇に立つ。門衛に話すと章が終わる。読み直しても手順が戻らない。人が建物や川底の段差に埋まっていない。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-251"), TEXT("第 2 章「城門を開く」を通す"), TEXT("第 1 章を終えると右上が「第 2 章　城門を開く｜城の石段を上り、王に会う」に変わる。石段を上って城の中を歩ける（床に埋まらない）。王の場面のあと空が夜になり、橋の場面のあと朝になる。広場でノバンの場面が出て、右上が「第 2 章おわり（第 3 章へ続く）」になる。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-252"), TEXT("第 3 章「二つの岸と三つの仕事」を通す"), TEXT("第 3 章では、エナ・魚屋・ノバンが新しい持ち場にいて、元の場所にはいない。章の間は空が昼のまま。城の右の坂を歩いて上れ、荷入れ口から城の中に入れる。高台の斜面を歩いて上れ、上から橋と城が見える。三筋を終えて橋に戻ると夕方になり、橋番に話すと「避難を始めよう」の場面で章が終わる。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-253"), TEXT("第 4 章「二度目の鐘」を通す"), TEXT("一度目の鐘と二度目の鐘の場面で、カメラが坂・高台・城などへなめらかに移り、場面の窓を閉じると主人公の後ろへ戻る。留め具を抜くと朝になり、古い橋の真ん中が無くなって両端だけが残り、町の川に水が見え、川床にも橋の真ん中にも入れない。渡し守に話すと向こう岸へ移り、水の中に立たない。書記の場面のあと、右上・仲間の画面・保存の枠の主人公の名が「レオン」になる。留め具の前の保存を読むと、橋と川が元に戻り、名は「主人公」に戻る。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-254"), TEXT("第 5 章「昼の井戸に星がある」を通す"), TEXT("第 4 章を終えた前の保存を読むと、右上が第 5 章の最初の目的になる。市門に着くと朝になり、カメラが神殿の回廊・店先・荷車へ移って主人公へ戻る。共同井戸は石の井戸で、暗い水面に光る点が見える。井戸を調べると昼になる。神殿の係に話すと、台詞ごとにカメラが市門の坂・井戸・神殿へ移り、窓を閉じると主人公の後ろへ戻る。神殿の係でも水運びでも章が終わり、右上が「第 5 章おわり（第 6 章へ続く）」になり、もう一方にも話せる。中央神殿と療養所の建物が町の南西にあり、人が建物の中に立っていない。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-255"), TEXT("第 6 章「封印の内側」を通す"), TEXT("階段を調べると古い水路の入口に移り、壁の中に立たない。水路は石の壁の洞窟で、敵はいない。水門を調べるとハーン（白く光る人）が現れ、場面の途中でカメラが町の上へ移って、井戸の区画と大階段を囲む光る線が地面に見え、窓を閉じると線が消えて主人公の後ろへ戻る。大階段は石段・踊り場・脇の坂があり、坂を歩いて踊り場へ上がれる。踊り場に着くと右上が「中央神殿の前のノバンに…」になる。回廊の場面でも光る線が出て消える。大階段の下で「第 6 章おわり（第 7 章へ続く）」。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-256"), TEXT("第 7 章「光が階段を閉じる」を通す"), TEXT("踊り場に着くと鐘の場面になり、カメラが坂の下と市門を見せてから主人公へ戻る。乳白色の番人が踊り場の上に立ち（地面に埋まらない）、踊り場から遠くへは追ってこない。倒すと経験値とお金は増えず、場面で住民が上へ抜け、ノバンが番人を止める。2 体目は踊り場の端で動かない。水運びに声をかけると空の桶の場面になり、神殿の前の敷石に星が見える。読み直すと、倒す前なら番人がまた出て、倒した後なら出ない。右上が「第 7 章おわり（第 8 章へ続く）」になる。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-257"), TEXT("第 8 章「石に残る名」を通す"), TEXT("広場に着くと、カメラが広場と地下への階段の口を見せてから主人公へ戻る。暗い大きな敵が広場に立つ。体力を半分削ると口へ走り、誰もいなければ体力が戻って広場へ戻ってくる。仲間を口に立たせると口へ走ってもすぐ広場で戦い直す。戦いの間は地下への階段を下りられない。倒すと地下と広場の場面のあと朝になり、井戸に着くと終幕の場面でカメラがサイナスの渡し場を映し、主人公へ戻る。右上が「物語おわり（このまま世界を歩けます）」になり、そのまま歩ける。井戸の水面に星が無い。"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-258"), TEXT("説明書の地形を歩く"), TEXT("(1) 赤い床に乗ると「溶岩が体を焼く」と出て体力が減り続け、仲間も乗れば減る。かわを持つと「サラマンダのかわが、溶岩の熱を防いでいる」と出て減らない。赤い床を通らないと奥の部屋と出口へ行けない。(2) 床より低い暗い水面があり、入れない。宝箱には回って行ける。(3) 「流砂に飲み込まれた……」と出て、一行がハダルの町の外れに移る。持ち物と体力は変わらない。(4) 岸では歩きが遅くなる。(5) 深い海の上に白い霧の壁が立ち、陸の上には立たない。色と大きさが自然かを知らせてほしい（DEC-327）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-259"), TEXT("溶岩のそばの熱・流砂の後の話・霧の奥の光"), TEXT("(1) 「溶岩の熱で、そばにいるだけで体が焼ける」と出て、体力がゆっくり減る（赤い床の上より遅い）。かわを持てば減らない。(2) 前は砂の言い伝え、運ばれた後は「流砂に救われた」話になる。(3) 霧の壁の向こうの空に、淡い光の玉がぽつぽつ見える。数・明るさ・高さが自然かを知らせてほしい（DEC-328）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-260"), TEXT("山の中の塔とアイスパレス・町の名前"), TEXT("アラナスの塔（北西の山）・デルランの塔（南東の山）・エルダの塔（カリュオンの西の山）・アグーラの塔（ガレリアの北の山脈）・アイスパレス（アイスパレスの洞窟の北の山）が山の中にある。ヴォルタからアイスパレスへの街道が無い。町の名前がローラン・モルト（武器屋がある）・ケルダになっている（DEC-329）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-261"), TEXT("段々の町アルデラ"), TEXT("6 段の平らな段が山の斜面に重なり、段の境は壁になっている（下の 1〜2 段目の境だけは低い）。真ん中の坂の道で、下の段から上の段まで歩いて上がれる。建物は段の上に並び、壁に食い込んでいない。どの段も、坂の道から家の扉まで歩ける。低い側からは何階もの町に見えるか。（石の壁は H-262 で見る。DEC-330・455）"), true, FVector2D(-206000.0, 231200.0) },
	{ TEXT("H-262"), TEXT("段の境の石垣"), TEXT("段の境に灰色の石積みの壁が付いている。壁は下の段の側へ少し傾き、天端が上の段より少し高い。真ん中の階段の道には壁が無く、そのまま歩いて上がれる。壁の両端が町の外へ向かって自然に低くなって消える。壁に当たって下の段へ落ちたり、壁の中に入り込んだりしない（DEC-331）"), false, FVector2D(0.0, 0.0) },
	{ TEXT("H-263"), TEXT("山道（ミレト→アルデラ）"), TEXT("ゆるい坂の道が、山の斜面を折り返しながら山の中のアルデラへ続いている。道は幅 10m ほどの平らな棚で、曲がり角の内側が崖や段になっていない。折り返しの脚どうしの間に壁のような斜面がある。道だけを歩いて、アルデラの門まで着ける（DEC-332）"), true, FVector2D(-256100.0, 207800.0) },
	{ TEXT("H-264"), TEXT("ラゴンの坑道（ミレト→アルデラ）"), TEXT("洞窟の中を、敵や宝箱を越えて奥の輪まで着ける。輪に立つと「出口を抜けて、外へ出た」と出て、アルデラの門のそば（山道の終わり）に着く。仲間も一緒に来る。洞窟の中でいのりの輪を使うと、入口の外へ戻る（DEC-333）"), true, FVector2D(-269200.0, 199200.0) },
	{ TEXT("H-265"), TEXT("紙の地図の町名"), TEXT("町の赤い円の真下に町名が読める。文字が紙の色や山の色に埋もれない。札どうしが重なって読めないところがあれば教える（避ける仕組みはまだ。DEC-335）"), false, FVector2D(0.0, 0.0) },
	};
	return Table;
}

bool EvsReviewChecks::IsEnabled()
{
	// 引数（-EvsReview）か、UE5 の「プロジェクトの設定」の切り替えのどちらかで入る。
	return FParse::Param(FCommandLine::Get(), TEXT("EvsReview")) || GetDefault<UEvsReviewSettings>()->bEnableReviewChecks;
}

float EvsReviewChecks::MoveSpeedScale()
{
	// 設定はエディターの再生の途中でも変わるので、毎回調べる（調べる中身は小さい）。
	return IsEnabled() ? 4.f : 1.f;
}

FString EvsReviewChecks::AnswerWord(EEvsReviewAnswer Answer)
{
	switch (Answer)
	{
	case EEvsReviewAnswer::Ok: return TEXT("ok");
	case EEvsReviewAnswer::Ng: return TEXT("ng");
	case EEvsReviewAnswer::Unsure: return TEXT("unsure");
	default: return FString();
	}
}

FString EvsReviewChecks::DefaultAnswersPath()
{
	return FPaths::ProjectDir() / TEXT("Work/Review/answers.json");
}

bool EvsReviewChecks::SaveAnswers(const FString& Path, const TMap<FString, EEvsReviewAnswer>& Answers)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	for (const TPair<FString, EEvsReviewAnswer>& Pair : Answers)
	{
		const FString Word = AnswerWord(Pair.Value);
		if (!Word.IsEmpty())
		{
			Root->SetStringField(Pair.Key, Word);
		}
	}
	FString Out;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveStringToFile(Out, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool EvsReviewChecks::LoadAnswers(const FString& Path, TMap<FString, EEvsReviewAnswer>& OutAnswers)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Root->Values)
	{
		FString Word;
		if (!Pair.Value.IsValid() || !Pair.Value->TryGetString(Word))
		{
			continue;
		}
		if (Word == TEXT("ok")) { OutAnswers.Add(Pair.Key, EEvsReviewAnswer::Ok); }
		else if (Word == TEXT("ng")) { OutAnswers.Add(Pair.Key, EEvsReviewAnswer::Ng); }
		else if (Word == TEXT("unsure")) { OutAnswers.Add(Pair.Key, EEvsReviewAnswer::Unsure); }
	}
	return true;
}

void FEvsReviewState::Toggle()
{
	bOpen = !bOpen;
}

void FEvsReviewState::Move(int32 Delta)
{
	const int32 Count = EvsReviewChecks::Items().Num();
	if (Count > 0)
	{
		Index = ((Index + Delta) % Count + Count) % Count;
	}
}

void FEvsReviewState::SetAnswer(EEvsReviewAnswer Answer)
{
	Answers.Add(FString(Current().Id), Answer);
}

const FEvsReviewItem& FEvsReviewState::Current() const
{
	const TArray<FEvsReviewItem>& Table = EvsReviewChecks::Items();
	return Table[FMath::Clamp(Index, 0, Table.Num() - 1)];
}
