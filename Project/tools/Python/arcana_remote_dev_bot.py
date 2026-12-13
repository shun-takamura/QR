"""ArcanaRemoteDev Step4: Discord Bot

.env のトークンで Bot を起動し、スラッシュコマンドを受けて自宅PCを駆動する。
まずは /ping → pong! の疎通確認から（動作確認済み）。
ここから /prompt・/refactor・/test_run を足して、Botを
「ai_edit → git_pipeline → test_run」を順に呼ぶオーケストレーターに育てる。
"""

import asyncio
import io
import os
import socket
import sys
import threading
from pathlib import Path

import discord
from discord import app_commands
from dotenv import load_dotenv

import test_run  # 同フォルダの「ゲーム起動＆スクショ」モジュール
import git_pipeline  # 同フォルダの「AI編集→ビルド→push」モジュール
import live_control  # 同フォルダの「配信制御」モジュール
import arcana_auto_player  # 無人ゲーム自動検証(ArcanaAutoPlayer)本体
import claude_chat  # スマホからの設計対話(/ask /plan /plan_save)

# /refactor で使う定型指示（規約クリーンアップ。実際の規約は ai_edit のシステムプロンプト側）
REFACTOR_INSTRUCTION = "コーディング規約に従って変数名・冗長コードを整理してリファクタリングして"

# 多重起動ガード：127.0.0.1 の固定ポートを掴み、掴めなければ既に起動中とみなして終了する。
# ロックファイルと違い、プロセスが死ねばOSがポートを解放するので取り残し(stale lock)が起きない。
_SINGLE_INSTANCE_PORT = 50515  # 他のアプリと被らない適当な未使用ポート
_lock_socket = None  # GC でソケットが閉じてロックが外れないようグローバルで保持


def _ensure_single_instance():
    global _lock_socket
    _lock_socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        _lock_socket.bind(("127.0.0.1", _SINGLE_INSTANCE_PORT))
        _lock_socket.listen(1)
    except OSError:
        print("ArcanaRemoteDev Bot は既に起動しています。多重起動はできません。")
        print("（既存を止めてから起動し直してください）")
        sys.exit(1)


_ensure_single_instance()

# このファイルは tools/Python にあるので、3つ上がリポジトリ直下(CG2)
REPO_DIR = Path(__file__).resolve().parents[3]
# 金庫(.env)を開けて中身を環境変数として読み込む
load_dotenv(REPO_DIR / ".env")

# .env からトークンを取り出す。無ければここで KeyError で落ちる（=設定ミスにすぐ気づける）
TOKEN = os.environ["DISCORD_TOKEN"]
# テストサーバーのID。あれば「そのサーバー限定で即時登録」＝コマンドがすぐ出る
# 無ければ全サーバー共通登録になり、反映に数分かかることがある（任意設定）
GUILD_ID = os.environ.get("DISCORD_GUILD_ID")

# Botが受け取りたい情報の意思表示。スラッシュコマンドだけなら既定でOK（特権インテント不要）
intents = discord.Intents.default()

# 最小構成：素の Client と、スラッシュコマンドを束ねる CommandTree
client = discord.Client(intents=intents)
tree = app_commands.CommandTree(client)


# /ping コマンドを定義。スマホで /ping を選ぶとこの関数が走る
@tree.command(name="ping", description="疎通確認。pong! を返す")
async def ping(interaction: discord.Interaction):
    # 重い処理が無いので3秒以内に即レスして良い
    await interaction.response.send_message("pong!")


# /test_run コマンド：ゲームを起動してキー入力し、前後のスクショを返す
@tree.command(name="test_run", description="ゲームを起動・キー入力してスクショを返す")
@app_commands.describe(
    keys="押すキーをカンマ区切りで（例: q,e,space）。省略時は q,e,space",
    wait_sec="起動から撮影までの待機秒数（省略時は5）",
)
async def test_run_cmd(interaction: discord.Interaction, keys: str = "q,e,space", wait_sec: int = 5):
    # 起動+待機+撮影で3秒を超えるので、まず defer で「考え中…」を出して時間を稼ぐ
    await interaction.response.defer()
    try:
        # "q,e,space" → ["q", "e", "space"]（空白と空要素は捨てる）
        key_list = [k.strip() for k in keys.split(",") if k.strip()]
        # run_test は同期処理（time.sleepでBotが固まる）なので別スレッドに逃がす
        result = await asyncio.to_thread(test_run.run_test, key_list, wait_sec)
        # 撮った2枚を添付して @メンション付きで返信
        files = [
            discord.File(result["before"], filename="before.png"),
            discord.File(result["after"], filename="after.png"),
        ]
        await interaction.followup.send(
            f"{interaction.user.mention} test_run 完了！ 押したキー: {', '.join(result['keys'])}",
            files=files,
        )
    except Exception as e:
        # ウィンドウが見つからない等はここで捕まえてスマホに通知
        await interaction.followup.send(f"{interaction.user.mention} test_run 失敗: {e}")


# パイプライン共通：run_pipeline を別スレッドで回し、結果を @メンション返信する
async def _run_pipeline_and_report(interaction, action, instruction, target_file):
    try:
        # 編集→msbuild→push は数分かかる同期処理なので別スレッドへ逃がす
        result = await asyncio.to_thread(
            git_pipeline.run_pipeline, action, instruction, target_file
        )
        if result["committed"]:
            text = (
                f"{interaction.user.mention} ✅ {action} 完了！\n"
                f"ビルド成功 → ローカルcommit済み（未push）\n"
                f"ブランチ: `{result['branch']}`\n"
                f"まとめて送るときは `/push`"
            )
        else:
            # ビルドは通ったがAIが何も変えなかった等
            text = (
                f"{interaction.user.mention} ⚠️ {action} 終了（{result.get('note', '')}）\n"
                f"ブランチ: `{result['branch']}`"
            )
        await interaction.followup.send(text)
    except git_pipeline.PipelineError as e:
        # ビルド失敗等。ログファイルがあれば添付してスマホに送る
        files = []
        if e.log_path and Path(e.log_path).exists():
            files.append(discord.File(e.log_path, filename="build_error.log"))
        await interaction.followup.send(
            f"{interaction.user.mention} ❌ {action} 失敗:\n```{e}```", files=files
        )
    except Exception as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ {action} 失敗: {e}")


# /prompt コマンド：自由記述の指示でファイルをAI編集→ビルド→push
# 指示の先頭に [C] か クロード があれば Claude、それ以外は Ollama（要 target_file）
@tree.command(name="prompt", description="指示でファイルをAI編集→ビルド→push（[C]でClaude指定）")
@app_commands.describe(
    instruction="編集指示（先頭に [C] でClaude。例: [C] main.cppにコメント追記）",
    target_file="対象ファイル（Ollama使用時は必須。Claudeは省略可）",
)
async def prompt_cmd(interaction: discord.Interaction, instruction: str, target_file: str = None):
    await interaction.response.defer()  # 数分かかるので即「考え中」で3秒制限を回避
    await _run_pipeline_and_report(interaction, "Prompt", instruction, target_file)


# /refactor コマンド：定型のクリーンアップ（Ollamaで規約整理）→ビルド→push
@tree.command(name="refactor", description="対象ファイルを規約に沿ってリファクタ→ビルド→push")
@app_commands.describe(target_file="リファクタするファイル（例: Project/DirectXGame/main.cpp）")
async def refactor_cmd(interaction: discord.Interaction, target_file: str):
    await interaction.response.defer()
    await _run_pipeline_and_report(interaction, "Refactor", REFACTOR_INSTRUCTION, target_file)


# /push コマンド：たまった作業（セッションブランチ）をまとめてGitHubへ送る
@tree.command(name="push", description="たまった作業をまとめてGitHubへpushする")
async def push_cmd(interaction: discord.Interaction):
    await interaction.response.defer()
    try:
        result = await asyncio.to_thread(git_pipeline.push_session)
        await interaction.followup.send(
            f"{interaction.user.mention} ⬆️ push 完了！\n"
            f"ブランチ `{result['branch']}` を GitHub へ送りました。"
        )
    except git_pipeline.PipelineError as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ push 失敗: {e}")
    except Exception as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ push 失敗: {e}")


# /live_start コマンド：ゲーム起動→OBS仮想カメラ→DiscordカメラONで配信開始
@tree.command(name="live_start", description="ゲームを起動してVCにライブ配信を開始する")
async def live_start_cmd(interaction: discord.Interaction):
    await interaction.response.defer()  # 起動+待機で3秒を超えるので即「考え中」
    try:
        # ArcanaAutoPlayer稼働中は既にゲーム窓が開いているので、新規起動せず間借りする（二重起動防止）。
        # start_live 側でも窓の有無を見て二重起動を防ぐ（別プロセスのArcanaAutoPlayer/手動起動にも効く）。
        auto_player_running = bool(_auto_player_thread and _auto_player_thread.is_alive())
        result = await asyncio.to_thread(live_control.start_live, not auto_player_running)
        mode = "🆕 新規にゲームを起動して配信" if result.get("launched") else "🔗 既存のゲーム窓に接続して配信"
        await interaction.followup.send(
            f"{interaction.user.mention} 🔴 配信開始！（{mode}） ボイスチャンネルでゲーム画面を視聴できます。"
        )
    except Exception as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ 配信開始失敗: {e}")


# /live_stop コマンド：DiscordカメラOFF→OBS仮想カメラ停止→ゲーム終了
@tree.command(name="live_stop", description="ライブ配信を停止してゲームを閉じる")
async def live_stop_cmd(interaction: discord.Interaction):
    await interaction.response.defer()
    try:
        # ArcanaAutoPlayer稼働中はゲーム窓を閉じない（閉じるとArcanaAutoPlayerがクラッシュと誤検知するため）
        auto_player_running = bool(_auto_player_thread and _auto_player_thread.is_alive())
        await asyncio.to_thread(live_control.stop_live, auto_player_running)
        tail = "ゲームはArcanaAutoPlayerが使用中なので開いたままです。" if auto_player_running else "ゲームを閉じました。"
        await interaction.followup.send(
            f"{interaction.user.mention} ⏹️ 配信終了。{tail}"
        )
    except Exception as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ 配信停止失敗: {e}")


# ArcanaAutoPlayer の稼働状態（Botプロセス内で同時に1つだけ動かす）
_auto_player_thread = None   # arcana_auto_player.run を回している別スレッド
_auto_player_stop = None     # その停止フラグ（threading.Event）


# /auto_player_start コマンド：無人ゲーム自動検証を別スレッドで開始する
@tree.command(name="auto_player_start", description="無人ゲーム自動検証(ArcanaAutoPlayer)を開始する")
async def auto_player_start_cmd(interaction: discord.Interaction):
    global _auto_player_thread, _auto_player_stop
    await interaction.response.defer()
    if _auto_player_thread and _auto_player_thread.is_alive():
        await interaction.followup.send(
            f"{interaction.user.mention} ⚠️ ArcanaAutoPlayer は既に稼働中です。停止は `/auto_player_stop`。")
        return

    # 通知先チャンネルと asyncio ループを今のうちに掴んでおく
    # （arcana_auto_player.run は別スレッドで回るので、Discord送信はこのループへ橋渡しする必要がある）
    channel = interaction.channel
    loop = asyncio.get_running_loop()

    def on_issue(issue_no, finding):
        # 別スレッド(arcana_auto_player.run)から呼ばれる。discord送信はループ上でしか出来ないので投げ込む。
        url = f"https://github.com/shun-takamura/CG2/issues/{issue_no}"
        msg = (f"ArcanaAutoPlayer がクラッシュを検知し Issue #{issue_no} を起票/更新しました。\n"
               f"シーン: `{finding.get('scene')}`  seed: `{finding.get('seed')}`\n{url}")
        asyncio.run_coroutine_threadsafe(channel.send(msg), loop)

    _auto_player_stop = threading.Event()
    _auto_player_thread = threading.Thread(
        target=arcana_auto_player.run,
        kwargs={"stop_event": _auto_player_stop, "on_issue": on_issue},
        daemon=True,  # Botを閉じたら一緒に落とす
    )
    _auto_player_thread.start()
    await interaction.followup.send(
        f"{interaction.user.mention} ▶️ ArcanaAutoPlayer 開始。無人でゲームを遊び続け、"
        f"再現性のあるクラッシュを見つけたらこのチャンネルに Issue 番号を通知します。停止は `/auto_player_stop`。")


# /auto_player_stop コマンド：無人ゲーム自動検証を停止する
@tree.command(name="auto_player_stop", description="無人ゲーム自動検証(ArcanaAutoPlayer)を停止する")
async def auto_player_stop_cmd(interaction: discord.Interaction):
    global _auto_player_thread, _auto_player_stop
    await interaction.response.defer()
    if not (_auto_player_thread and _auto_player_thread.is_alive()):
        await interaction.followup.send(
            f"{interaction.user.mention} ⚠️ ArcanaAutoPlayer は稼働していません。")
        return

    _auto_player_stop.set()  # ループに停止を依頼（現在のセッション/再生は速やかに畳まれる）
    # クラッシュ解析中(Ollama/Haiku)だと止まるまで時間がかかるので、待ち過ぎない範囲で join
    await asyncio.to_thread(_auto_player_thread.join, 60.0)
    if _auto_player_thread.is_alive():
        await interaction.followup.send(
            f"{interaction.user.mention} ⏳ 停止要求を送りました。"
            f"クラッシュ解析中のため、現在の処理が終わり次第停止します。")
    else:
        _auto_player_thread = None
        _auto_player_stop = None
        await interaction.followup.send(f"{interaction.user.mention} ⏹️ ArcanaAutoPlayer 停止しました。")


# ===== スマホ単独で設計まで完結する対話系（/ask /plan /plan_save） =====

# 進行中の設計対話セッションID（/plan で継続、/plan_new で破棄）
_plan_session_id = None


# Discordの2000字制限に合わせて返す。長ければ .md ファイルで添付する
async def _send_reply(interaction, header, body):
    if len(header) + len(body) + 1 <= 1900:
        await interaction.followup.send(f"{header}\n{body}")
    else:
        f = discord.File(io.BytesIO(body.encode("utf-8")), filename="claude.md")
        await interaction.followup.send(f"{header}（長いのでファイルで返します）", file=f)


# /ask コマンド：読み取り専用の単発相談（コードは編集しない）
@tree.command(name="ask", description="Claudeに相談（読み取り専用・コード編集なし）")
@app_commands.describe(question="質問・相談内容")
async def ask_cmd(interaction: discord.Interaction, question: str):
    await interaction.response.defer()
    try:
        text = await asyncio.to_thread(claude_chat.ask, question, REPO_DIR)
        await _send_reply(interaction, f"{interaction.user.mention} 💬", text)
    except Exception as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ ask 失敗: {e}")


# /plan コマンド：設計対話（会話継続・編集なし）
@tree.command(name="plan", description="Claudeと設計対話（会話継続・編集なし）")
@app_commands.describe(instruction="設計の指示・追記（前回の続きから対話する）")
async def plan_cmd(interaction: discord.Interaction, instruction: str):
    global _plan_session_id
    await interaction.response.defer()
    try:
        text, sid = await asyncio.to_thread(
            claude_chat.plan, instruction, REPO_DIR, _plan_session_id
        )
        if sid:
            _plan_session_id = sid  # 次回はこのセッションを継続
        await _send_reply(interaction, f"{interaction.user.mention} 🧭 plan", text)
    except Exception as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ plan 失敗: {e}")


# /plan_new コマンド：設計対話をリセットして新しく始める
@tree.command(name="plan_new", description="設計対話をリセットして新規に始める")
async def plan_new_cmd(interaction: discord.Interaction):
    global _plan_session_id
    _plan_session_id = None
    await interaction.response.send_message(
        f"{interaction.user.mention} 🆕 設計対話をリセットしました。次の /plan から新規セッションです。")


# /plan_save コマンド：設計対話の結論を Chat/<name>.md に保存
@tree.command(name="plan_save", description="設計対話の結論を Chat/<名前>.md に保存する")
@app_commands.describe(name="保存名（拡張子なし）")
async def plan_save_cmd(interaction: discord.Interaction, name: str):
    await interaction.response.defer()
    if not _plan_session_id:
        await interaction.followup.send(
            f"{interaction.user.mention} ⚠️ まだ /plan の対話がありません。先に /plan で設計してください。")
        return
    try:
        dest, _ = await asyncio.to_thread(
            claude_chat.save_plan, name, REPO_DIR, _plan_session_id
        )
        rel = dest.relative_to(REPO_DIR)
        await interaction.followup.send(
            f"{interaction.user.mention} 💾 設計を `{rel}` に保存しました。\n"
            f"実装は `/prompt` で「{rel} の通りに実装して」と送ってください。")
    except Exception as e:
        await interaction.followup.send(f"{interaction.user.mention} ❌ plan_save 失敗: {e}")


# Botがログインしてオンラインになった瞬間に1度だけ呼ばれる
@client.event
async def on_ready():
    if GUILD_ID:
        # テストサーバー限定で登録（即座にコマンドが反映される）
        guild = discord.Object(id=int(GUILD_ID))
        tree.copy_global_to(guild=guild)
        await tree.sync(guild=guild)
    else:
        # 全サーバー共通で登録（反映までDiscord側で時間がかかることがある）
        await tree.sync()
    print(f"起動完了: {client.user} としてログインしました")


# トークンでDiscordに接続してBotを動かし続ける（Ctrl+Cで停止）
client.run(TOKEN)
