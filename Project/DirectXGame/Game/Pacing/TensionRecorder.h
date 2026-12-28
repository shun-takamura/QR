#pragma once
#include <algorithm>
#include <string>
#include <vector>

/// <summary>緊張度の記録 1 プレイ分（33_PacingDirector.md §4.2）。samples[i] は startSec + i × intervalSec 秒の緊張度</summary>
struct TensionRecord {
	std::string stage = "stage1";
	std::string weightSet;          // 使った重みの組（"killHeavy" など）
	float purity = 1.0f;            // 純度
	std::string dateTime;           // 記録を始めた日時（"2026-12-18 12:34:56"）
	float intervalSec = 0.1f;       // 記録の間隔 [秒]
	float startSec = 0.0f;          // 最初の記録の秒
	bool  seeked = false;           // 途中で Seek した（通しのプレイではない）
	std::vector<float> samples;
	std::string fileName;           // 読んだ・書いたファイルの名前（フォルダ抜き）
	bool  visible = true;           // ウィンドウで重ねて描くか（ファイルには書かない）
};

/// <summary>
/// 緊張度を一定の間隔で記録し、プレイの終わりにファイルへ書く（Logs/Pacing/）。書いた記録を読み直して並べて比べる。
/// </summary>
class TensionRecorder {
public:
	/// <summary>記録を始める（前の記録は捨てる）</summary>
	/// <param name="stageSec">始める秒</param>
	/// <param name="weightSet">使っている重みの組の名前</param>
	/// <param name="purity">純度</param>
	/// <param name="intervalSec">記録の間隔 [秒]</param>
	void Begin(float stageSec, const std::string& weightSet, float purity, float intervalSec);

	/// <summary>記録中なら、stageSec までの記録の時刻が来るたびに今の緊張度を足す</summary>
	/// <param name="stageSec">ステージの経過秒</param>
	/// <param name="tension">今の緊張度</param>
	void Update(float stageSec, float tension);

	/// <summary>Seek した：飛んだ先より後の記録を消し、通しのプレイではない印を付ける（先より前へ飛んだら始めからにする）</summary>
	/// <param name="stageSec">飛んだ先の秒</param>
	void OnSeek(float stageSec);

	/// <summary>記録を終えてファイルへ書く（記録が空なら書かない）。書いた記録は読んだ記録の一覧にも足す</summary>
	/// <returns>書いたら true</returns>
	bool Finish();

	/// <summary>記録中か</summary>
	/// <returns>Begin から Finish までなら true</returns>
	bool IsRecording() const { return recording_; }

	/// <summary>今の記録（記録中でなければ最後の記録）</summary>
	/// <returns>記録</returns>
	const TensionRecord& GetCurrent() const { return current_; }

	/// <summary>Logs/Pacing/ の記録を読み直す（新しい順）。表示を切り替えた記録はそのまま、初めて読む記録は新しい方から表示する件数まで表示にする</summary>
	void ReloadRecords();

	/// <summary>最初に表示する記録の件数を決める（新しい記録を書いた時も、これより古い記録は隠す）</summary>
	/// <param name="count">件数（0 なら新しい記録も隠す）</param>
	void SetVisibleCount(int count) { visibleCount_ = (std::max)(0, count); }

	/// <summary>新しい方から表示する件数だけ表示にし、残りを隠す</summary>
	void ShowNewestOnly();

	/// <summary>読んだ記録を全部隠す</summary>
	void HideAll();

	/// <summary>読んだ記録の一覧（ウィンドウで表示を切り替えるので書き換え可）</summary>
	/// <returns>記録の一覧</returns>
	std::vector<TensionRecord>& GetLoaded() { return loaded_; }

	/// <summary>記録を書くフォルダ</summary>
	/// <returns>フォルダのパス</returns>
	static const char* GetRecordFolder();

private:
	/// <summary>記録 1 つをファイルへ書く</summary>
	/// <param name="path">書くファイル</param>
	/// <param name="record">書く記録</param>
	/// <returns>書けたら true</returns>
	static bool SaveRecord(const std::string& path, const TensionRecord& record);

	/// <summary>記録 1 つをファイルから読む</summary>
	/// <param name="path">読むファイル</param>
	/// <param name="out">読み込み先</param>
	/// <returns>読めたら true</returns>
	static bool LoadRecord(const std::string& path, TensionRecord& out);

	TensionRecord current_;
	bool recording_ = false;
	std::vector<TensionRecord> loaded_;
	int visibleCount_ = 0;
};
