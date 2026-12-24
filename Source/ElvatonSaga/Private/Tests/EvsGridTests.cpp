#include "Misc/AutomationTest.h"
#include "../EvsGrid.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsUiGridTest, "Evs.Game.Hud.Grid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEvsUiGridTest::RunTest(const FString& Parameters)
{
	using namespace EvsGrid;
	const TArray<FColumn> Columns = { { TEXT("name"), TEXT("名前") }, { TEXT("level"), TEXT("Lv") } };
	TArray<FRow> Rows;
	Rows.Add({ 1, { FCell(TEXT("い")), FCell(TEXT("9"), 9) } });
	Rows.Add({ 2, { FCell(TEXT("あ")), FCell(TEXT("10"), 10) } });
	Rows.Add({ 3, { FCell(TEXT("う")), FCell(FString()) } });

	FView View;
	TestEqual(TEXT("何も選ばなければ、もとの並び"), Apply(Columns, Rows, View), TArray<int32>({ 1, 2, 3 }));
	ClickHeader(View, TEXT("level"));
	TestEqual(TEXT("見出しを押すと小さい順（数は大小で。空は後ろ）"), Apply(Columns, Rows, View), TArray<int32>({ 1, 2, 3 }));
	ClickHeader(View, TEXT("level"));
	TestEqual(TEXT("もう一度で大きい順（空は後ろのまま）"), Apply(Columns, Rows, View), TArray<int32>({ 2, 1, 3 }));
	ClickHeader(View, TEXT("level"));
	TestTrue(TEXT("3 度目で、もとの並びに戻る"), View.IsDefault());
	ClickHeader(View, TEXT("name"));
	TestEqual(TEXT("名前の順"), Apply(Columns, Rows, View), TArray<int32>({ 2, 1, 3 }));

	SetShown(View, TEXT("name"), TEXT("い"), false);
	TestEqual(TEXT("印を外した値の行は出ない"), Apply(Columns, Rows, View), TArray<int32>({ 2, 3 }));
	TestEqual(TEXT("絞り込みの欄の値は、隠した値も含めて小さい順"), Values(Rows, 1), TArray<FString>({ FString(), TEXT("9"), TEXT("10") }));
	SetShown(View, TEXT("name"), TEXT("い"), true);
	TestEqual(TEXT("印を戻すと出る"), Apply(Columns, Rows, View).Num(), 3);

	const TArray<FVector2D> Spans = { { 0, 10 }, { 11, 21 }, { 22, 32 } };
	TestEqual(TEXT("矩形に少しでも重なる行"), RowsInRange(Spans, 25, 15), TArray<int32>({ 1, 2 }));
	TestEqual(TEXT("すき間だけなら、何も選ばない"), RowsInRange(Spans, 10.2, 10.8), TArray<int32>());

	double Length = 0.0;
	for (const TPair<FVector2D, FVector2D>& Dash : Dashes({ 0, 0 }, { 100, 40 }, 8, 6, 0))
	{
		Length += FVector2D::Distance(Dash.Key, Dash.Value);
	}
	TestTrue(TEXT("点線の長さは、周のおよそ 8/14"), FMath::IsNearlyEqual(Length, 280.0 * 8.0 / 14.0, 8.0));
	TestNotEqual(TEXT("時間がたつと点線の位置が動く"), Dashes({ 0, 0 }, { 100, 40 }, 8, 6, 3)[0].Value.X, Dashes({ 0, 0 }, { 100, 40 }, 8, 6, 0)[0].Value.X);
	return true;
}

#endif
