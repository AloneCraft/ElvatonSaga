"""自動試験の報告（index.json）を読み、結果を表示する。

合格の条件：1件以上の試験が実行され、失敗・未実行・実行中が 0 件で、警告つきの合格も 0 件。
ログの文字列ではなく報告ファイルで判定する（終了時にログの末尾が書き出されないことがあるため）。
終了コード：合格 0、不合格 1、報告が読めない 2。
"""
import json
import sys


def main():
    if len(sys.argv) < 2:
        print('usage: check_tests.py <index.json>')
        return 2
    try:
        with open(sys.argv[1], encoding='utf-8-sig') as f:
            report = json.load(f)
    except (OSError, ValueError) as error:
        print('報告を読めません: %s' % error)
        return 2
    tests = report.get('tests', [])
    bad = [t for t in tests if t.get('state') != 'Success' or t.get('warnings', 0) or t.get('errors', 0)]
    for t in tests:
        mark = 'OK ' if t not in bad else 'NG '
        print('%s %-45s %s  警告 %d  エラー %d' % (mark, t.get('fullTestPath'), t.get('state'), t.get('warnings', 0), t.get('errors', 0)))
        for entry in t.get('entries', []):
            event = entry.get('event', {})
            if event.get('type') in ('Warning', 'Error') or t in bad:
                print('      [%s] %s' % (event.get('type'), event.get('message', '')[:300]))
    print('合計 %d 件：合格 %d、警告つき %d、失敗 %d、未実行 %d、実行中 %d' % (
        len(tests), report.get('succeeded', 0), report.get('succeededWithWarnings', 0),
        report.get('failed', 0), report.get('notRun', 0), report.get('inProcess', 0)))
    if not tests:
        print('試験が1件も実行されていません（合格に数えません）')
        return 1
    return 1 if bad or report.get('failed', 0) or report.get('notRun', 0) or report.get('inProcess', 0) else 0


if __name__ == '__main__':
    sys.exit(main())
