"""ArcanaRemoteDev Web Console: 脱Discordの統合リモート基盤（FastAPI）

Discord(arcana_remote_dev_bot.py)がやっていた devops / ArcanaAutoPlayer制御 / 配信を、サードパーティAPIに
依存しない自作Webコンソールへ集約する。スマホ1枚で自宅PCを完全遠隔制御するのが狙い。

構成（1プロセス・1ポート）:
  GET  /                     : 統合UI console.html（ArcanaVirtualPad操作＋制御パネル）
  MOUNT /virtual_pad -> virtual_pad_server.app  : ArcanaVirtualPadコックピット中継を丸ごと取り込み
                                        （WS /virtual_pad/ws, メーター, Path B注入）
  POST /api/git/push         : たまった作業をGitHubへpush
  POST /api/prompt           : 指示でAI編集→ビルド→push（[C]でClaude）
  POST /api/refactor         : 規約リファクタ→ビルド→push
  POST /api/auto_player/start|stop : 無人自動検証の開始/停止
  GET  /api/auto_player/status    : 稼働状態＋起票イベント一覧
  GET  /api/status           : サーバ全体の状態

まだ載せない（後続フェーズ）:
  - 画面配信 WebRTC（Phase B。/api/rtc/offer。依存 aiortc/av/mss を別途通告して追加）
  - /ask /plan（claude_chat）Web化

依存: pip install fastapi uvicorn websockets （※ virtual_pad_server と同じ本番Pythonに）
起動: python arcana_remote_dev_web.py            （既定 0.0.0.0:8000, ArcanaVirtualPad入力は SIM）
      python arcana_remote_dev_web.py --mode B   （ArcanaVirtualPad操作を vgamepad で実注入・要ViGEmBus）
注意: devops/ArcanaAutoPlayer APIは自宅PCを直接動かす強い操作。外部公開せずTailscale内でのみ使う。
"""

import argparse
import asyncio
import concurrent.futures
import threading
import time
from pathlib import Path

from fastapi import FastAPI, Request
from fastapi.concurrency import run_in_threadpool
from fastapi.responses import HTMLResponse, JSONResponse
from dotenv import load_dotenv

# .env（GITHUB_TOKEN / OBS_WS_* 等）を環境変数へ。arcana_remote_dev_bot.py と条件を揃える。
# ※ Claudeの認証は claude.exe 自身が持つ（.env とは無関係）。
load_dotenv(Path(__file__).resolve().parents[3] / ".env")

import virtual_pad_server           # ArcanaVirtualPad relay（app を /virtual_pad に mount して再利用）
import git_pipeline            # AI編集→ビルド→push
import arcana_auto_player                  # 無人ゲーム自動検証(ArcanaAutoPlayer)

# arcana_remote_dev_bot は import すると多重起動ガード(ポート占有→sys.exit)や DISCORD_TOKEN 必須が
# 副作用で走るため取り込まない。/refactor の定型指示だけ複製する（arcana_remote_dev_bot.py と同一）。
REFACTOR_INSTRUCTION = "コーディング規約に従って変数名・冗長コードを整理してリファクタリングして"

DEFAULT_PORT = 8000
_CONSOLE_PATH = Path(__file__).with_name("console.html")

app = FastAPI(title="ArcanaRemoteDev Web Console")

# ArcanaVirtualPadコックピット中継を丸ごと取り込む。WS=/virtual_pad/ws, メーター/Path Bもそのまま生きる。
app.mount("/virtual_pad", virtual_pad_server.app)


@app.get("/")
async def index():
    """統合UI。無ければ最小の説明ページを返す。"""
    try:
        return HTMLResponse(_CONSOLE_PATH.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return HTMLResponse("<h1>ArcanaRemoteDev Web Console</h1>"
                            "<p>console.html が見つかりません。</p>")


# ===== devops（git_pipeline を Web から。同期処理は threadpool へ逃がす） =====

@app.post("/api/git/push")
async def api_push():
    try:
        result = await run_in_threadpool(git_pipeline.push_session)
        return {"ok": True, "branch": result.get("branch")}
    except git_pipeline.PipelineError as e:
        return JSONResponse({"ok": False, "error": str(e)}, status_code=400)
    except Exception as e:
        return JSONResponse({"ok": False, "error": str(e)}, status_code=500)


async def _run_pipeline(action, instruction, target_file):
    """prompt/refactor 共通。編集→msbuild→commit を回して結果を返す。"""
    try:
        result = await run_in_threadpool(
            git_pipeline.run_pipeline, action, instruction, target_file)
        return {
            "ok": True,
            "committed": result.get("committed", False),
            "branch": result.get("branch"),
            "note": result.get("note", ""),
        }
    except git_pipeline.PipelineError as e:
        # ビルド失敗等。ログの場所も返してブラウザから辿れるように。
        log = getattr(e, "log_path", None)
        return JSONResponse({"ok": False, "error": str(e), "log_path": str(log) if log else None},
                            status_code=400)
    except Exception as e:
        return JSONResponse({"ok": False, "error": str(e)}, status_code=500)


@app.post("/api/prompt")
async def api_prompt(req: Request):
    body = await req.json()
    instruction = (body.get("instruction") or "").strip()
    target_file = (body.get("target_file") or "").strip() or None
    if not instruction:
        return JSONResponse({"ok": False, "error": "instruction が空です"}, status_code=400)
    return await _run_pipeline("Prompt", instruction, target_file)


@app.post("/api/refactor")
async def api_refactor(req: Request):
    body = await req.json()
    target_file = (body.get("target_file") or "").strip()
    if not target_file:
        return JSONResponse({"ok": False, "error": "target_file が必要です"}, status_code=400)
    return await _run_pipeline("Refactor", REFACTOR_INSTRUCTION, target_file)


# ===== ArcanaAutoPlayer（別スレッドで1つだけ稼働。起票イベントはサーバ内に蓄積してポーリング配信） =====

_auto_player_thread = None
_auto_player_stop = None
_auto_player_events = []          # on_issue で貯まる起票通知（ブラウザが /status で拾う）
_auto_player_lock = threading.Lock()


@app.post("/api/auto_player/start")
async def api_auto_player_start():
    global _auto_player_thread, _auto_player_stop
    if _auto_player_thread and _auto_player_thread.is_alive():
        return JSONResponse({"ok": False, "error": "既に稼働中です"}, status_code=409)

    def on_issue(issue_no, finding):
        # 別スレッド(arcana_auto_player.run)から呼ばれる。ロックして共有リストへ積むだけ（Discord送信の代わり）。
        with _auto_player_lock:
            _auto_player_events.append({
                "issue_no": issue_no,
                "url": f"https://github.com/shun-takamura/CG2/issues/{issue_no}",
                "scene": finding.get("scene"),
                "seed": finding.get("seed"),
                "at": time.time(),
            })

    _auto_player_stop = threading.Event()
    _auto_player_thread = threading.Thread(
        target=arcana_auto_player.run,
        kwargs={"stop_event": _auto_player_stop, "on_issue": on_issue},
        daemon=True,
    )
    _auto_player_thread.start()
    return {"ok": True, "running": True}


@app.post("/api/auto_player/stop")
async def api_auto_player_stop():
    global _auto_player_thread, _auto_player_stop
    if not (_auto_player_thread and _auto_player_thread.is_alive()):
        return JSONResponse({"ok": False, "error": "稼働していません"}, status_code=409)
    _auto_player_stop.set()
    await run_in_threadpool(_auto_player_thread.join, 60.0)
    if _auto_player_thread.is_alive():
        # クラッシュ解析(Ollama/Haiku)中は即停止できない
        return {"ok": True, "running": True, "pending": True}
    _auto_player_thread = None
    _auto_player_stop = None
    return {"ok": True, "running": False}


@app.get("/api/auto_player/status")
async def api_auto_player_status():
    running = bool(_auto_player_thread and _auto_player_thread.is_alive())
    with _auto_player_lock:
        events = list(_auto_player_events)
    return {"ok": True, "running": running, "events": events}


@app.get("/api/status")
async def api_status():
    running = bool(_auto_player_thread and _auto_player_thread.is_alive())
    return {"ok": True, "virtual_pad_mode": virtual_pad_server.MODE, "auto_player_running": running}


# ===== Phase B: WebRTC 画面配信（aiortc）。未導入でもPhase Aを守るため遅延import =====
try:
    from aiortc import RTCPeerConnection, RTCSessionDescription
    from aiortc.mediastreams import VideoStreamTrack
    import av
    import mss
    import numpy as np
    _RTC_OK = True
except Exception as _e:                    # aiortc/av/mss/numpy いずれか欠損
    _RTC_OK = False
    _RTC_ERR = str(_e)

if _RTC_OK:
    # 画面キャプチャは専用の単一スレッドで行う（mssインスタンスはスレッドに固定して使い回す）
    _capture_executor = concurrent.futures.ThreadPoolExecutor(max_workers=1)
    _cap_local = threading.local()

    def _grab_frame():
        sct = getattr(_cap_local, "sct", None)
        if sct is None:
            sct = mss.mss()
            _cap_local.sct = sct
        mon = sct.monitors[1]              # プライマリモニタ全体
        raw = sct.grab(mon)
        img = np.frombuffer(raw.bgra, dtype=np.uint8).reshape(raw.height, raw.width, 4)
        # BGRA→BGR。av は連続メモリを要求するので ascontiguousarray で詰め直す
        return av.VideoFrame.from_ndarray(np.ascontiguousarray(img[:, :, :3]), format="bgr24")

    class ScreenTrack(VideoStreamTrack):
        """自宅PCの画面を毎フレームキャプチャして WebRTC で送る映像トラック。

        next_timestamp() が VIDEO_PTIME(=1/30s)ぶん待ってくれるので実質30fps。
        重いキャプチャはイベントループを塞がないよう executor へ逃がす。"""

        async def recv(self):
            pts, time_base = await self.next_timestamp()
            loop = asyncio.get_event_loop()
            frame = await loop.run_in_executor(_capture_executor, _grab_frame)
            frame.pts = pts
            frame.time_base = time_base
            return frame

    _pcs = set()                           # 生存中の PeerConnection

    @app.post("/api/rtc/offer")
    async def rtc_offer(req: Request):
        """ブラウザの SDP offer を受けて画面トラックを載せた answer を返す。"""
        params = await req.json()
        offer = RTCSessionDescription(sdp=params["sdp"], type=params["type"])
        pc = RTCPeerConnection()
        _pcs.add(pc)

        @pc.on("connectionstatechange")
        async def _on_state():
            if pc.connectionState in ("failed", "closed", "disconnected"):
                await pc.close()
                _pcs.discard(pc)

        pc.addTrack(ScreenTrack())
        await pc.setRemoteDescription(offer)
        answer = await pc.createAnswer()
        await pc.setLocalDescription(answer)
        return {"sdp": pc.localDescription.sdp, "type": pc.localDescription.type}

    @app.on_event("shutdown")
    async def _rtc_shutdown():
        for pc in list(_pcs):
            await pc.close()
        _pcs.clear()

else:
    @app.post("/api/rtc/offer")
    async def rtc_offer_unavailable():
        return JSONResponse(
            {"ok": False, "error": "WebRTC依存が未導入: " + _RTC_ERR}, status_code=503)


def main():
    ap = argparse.ArgumentParser(description="ArcanaRemoteDev Web Console")
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=DEFAULT_PORT)
    ap.add_argument("--mode", choices=["SIM", "B"], default="SIM",
                    help="ArcanaVirtualPad操作: SIM=擬似のみ / B=vgamepad実注入(要ViGEmBus)")
    args = ap.parse_args()
    # ArcanaVirtualPad入力パスを確定（virtual_pad_server 側の注入器を初期化）
    virtual_pad_server._init_mode(args.mode)
    print(f"[ArcanaRemoteDev-WEB] 統合コンソール起動 http://{args.host}:{args.port}/  "
          f"ArcanaVirtualPad mode={virtual_pad_server.MODE}")
    import uvicorn
    uvicorn.run(app, host=args.host, port=args.port, log_level="info")


if __name__ == "__main__":
    main()
