// 遊びテスト（-EvsPlayTest）を別プロセスで起動し、結果ファイルを読んで合否を出す。
// 画面（GPU）を使うので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する。
#include "Misc/AutomationTest.h"
#include "UObject/GarbageCollection.h"
#include "AssetCompilingManager.h"
#include "ShaderCompiler.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsPlayTestLaunchFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// 起動した別プロセスの状態。
	struct FEvsPlayTestLaunchState
	{
		FProcHandle Proc;
		FString OutFile;
		double StartSeconds = 0.0;
		bool bLaunched = false;
		bool bTimedOut = false;
		int32 ReturnCode = 0;
		bool bHasReturnCode = false;
	};

	// ゲーム内の全体の時間切れ（900 秒）と、起動とシェーダーの用意（G ドライブでは数分）より長くする。
	constexpr double EvsPlayTestTimeoutSeconds = 1200.0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePlayTestLaunchTest, "EvsGpu.Game.PlayTest", EvsPlayTestLaunchFlags)
bool FEvsGamePlayTestLaunchTest::RunTest(const FString& Parameters)
{
	const FString Exe = FPaths::ConvertRelativePathToFull(FPaths::EngineDir() / TEXT("Binaries/Win64/UnrealEditor-Cmd.exe"));
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath());
	const FString OutFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("PlayTest/result_auto.txt"));
	const FString LogFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work/Logs/playtest_auto.log"));

	if (!FPaths::FileExists(Exe))
	{
		AddError(FString::Printf(TEXT("UnrealEditor-Cmd.exe が見つからない：%s"), *Exe));
		return false;
	}

	// 起動の前に、この（試験を流している）エディターの裏の仕事を終わらせ、前の試験の大きな世界をごみ集めで片付ける（前の試験は終わりに新しい空のマップへ移っている）。
	// 全部の GPU の試験の終わりで流すと、前の試験のシェーダーの組み立てと、8km の Landscape の世界が残ったままになり、
	// 子のゲームの起動が 10 分以上かかって時間切れになったことがあった（DEC-133）。
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
	FAssetCompilingManager::Get().FinishAllCompilation();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);

	// 古い結果を消す。
	IFileManager::Get().Delete(*OutFile, false, true, true);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutFile), true);

	const FString Args = FString::Printf(
		TEXT("\"%s\" -game -RenderOffscreen -ResX=1280 -ResY=720 -unattended -nosplash -nosound -EvsPlayTest -EvsPlayTestOut=\"%s\" -abslog=\"%s\""),
		*Project, *OutFile, *LogFile);

	TSharedRef<FEvsPlayTestLaunchState> State = MakeShared<FEvsPlayTestLaunchState>();
	State->OutFile = OutFile;
	State->Proc = FPlatformProcess::CreateProc(*Exe, *Args, false, true, true, nullptr, 0, nullptr, nullptr);
	if (!State->Proc.IsValid())
	{
		AddError(TEXT("遊びテストのプロセスを起動できなかった。"));
		return false;
	}
	State->bLaunched = true;
	State->StartSeconds = FPlatformTime::Seconds();
	AddInfo(TEXT("遊びテストを別プロセスで起動した。"));

	// プロセスの終了を待つ。EvsPlayTestTimeoutSeconds で打ち切る。
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([State]() -> bool
	{
		if (FPlatformProcess::IsProcRunning(State->Proc))
		{
			if (FPlatformTime::Seconds() - State->StartSeconds > EvsPlayTestTimeoutSeconds)
			{
				FPlatformProcess::TerminateProc(State->Proc, true);
				State->bTimedOut = true;
				return true;
			}
			return false;
		}
		State->bHasReturnCode = FPlatformProcess::GetProcReturnCode(State->Proc, &State->ReturnCode);
		return true;
	}));

	// 結果ファイルを読んで合否を出す。
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]() -> bool
	{
		FPlatformProcess::CloseProc(State->Proc);

		if (State->bTimedOut)
		{
			AddError(FString::Printf(TEXT("遊びテストが %.0f 秒で終わらず、打ち切った。"), EvsPlayTestTimeoutSeconds));
		}
		else if (State->bHasReturnCode && State->ReturnCode != 0)
		{
			AddError(FString::Printf(TEXT("遊びテストの終了コードが 0 ではない：%d"), State->ReturnCode));
		}

		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *State->OutFile) || Lines.Num() == 0)
		{
			AddError(FString::Printf(TEXT("結果ファイルがない、または空：%s"), *State->OutFile));
			return true;
		}

		for (const FString& Line : Lines)
		{
			AddInfo(Line);
			// まとめの行（「不合格 0」）は数えず、不合格になった段階の行と中断の行だけを誤りにする。
			if (Line.Contains(TEXT("→ 不合格")) || Line.StartsWith(TEXT("中断")))
			{
				AddError(Line);
			}
		}

		if (Lines[0].TrimStartAndEnd() != TEXT("PASS"))
		{
			AddError(FString::Printf(TEXT("結果の1行目が PASS ではない：%s"), *Lines[0]));
		}
		return true;
	}));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
