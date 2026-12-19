"""2本の独立したUSIエンジンを同一局面・同一持ち時間で比較する。"""

import argparse
import contextlib
import json
import os
from pathlib import Path
import queue
import re
import shlex
import signal
import statistics
import subprocess
import sys
import threading
import time

# 先後交換には先頭から指定組数を使う。手数の奇偶にかかわらず先手・後手を入れ替える。
OPENINGS = [
    "",
    "7g7f 3c3d 2g2f 8c8d 2f2e 8d8e 2e2d 2c2d 2h2d",
    "2g2f 8c8d 2f2e 8d8e 6i7h 4a3b 2e2d 2c2d 2h2d P*2c 2d2f 8e8f 8g8f 8b8f P*8g 8f8b",
    "7g7f 3c3d 2g2f 8c8d 6i7h 4a3b 8h2b+ 3a2b 7i8h 8d8e 8h7g 2b3c",
    "7g7f 3c3d 6g6f 8c8d 2h6h 6a5b 3i3h 5a4b 5i4h 4b3b 4h3i 3a4b 3i2h",
    "7g7f 3c3d 7f7e 8c8d 2h7h 8d8e 8h7g 5a4b 5i4h 4b3b",
    "5g5f 3c3d 2h5h 8c8d 7g7f 8d8e 8h7g 6a5b 5f5e 5a4b",
    "7g7f 8c8d 7i6h 3c3d 6g6f 7a6b 5g5f 5c5d 6i7h 4a3b 6h7g 3a4b 5i6i 5a4a 6i7i 4a3a",
    "2g2f",
    "7g7f",
]
OPTIONS = {
    "Threads": "1", "USI_Hash": "16", "USI_OwnBook": "false", "BookFile": "no_book",
    "FV_SCALE": "24", "NetworkDelay": "0", "NetworkDelay2": "0",
    "MinimumThinkingTime": "1", "RoundUpToFullSecond": "false",
}
EVAL = re.compile(r"Final evaluation:\s*([+-]?\d+)\s*cp\s*\(side to move\),\s*([+-]?\d+)\s*\(internal units\)")
METRIC = re.compile(r"\b(depth|time|nodes|nps)\s+(\d+)\b")
MAX_PLIES = 160


class Engine:
    def __init__(self, label, command):
        self.label = label
        self.lines = queue.Queue()
        self.process = subprocess.Popen(
            shlex.split(command), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            text=True, encoding="utf-8", errors="replace", start_new_session=os.name == "posix",
        )
        # 標準出力の読み取りが止まっても制御側で期限を判定できるようにする。
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        with self.process.stdout as stream:
            for line in stream:
                self.lines.put(line.strip())
        self.lines.put(None)

    def send(self, text):
        if "\n" in text or "\r" in text:
            raise ValueError("USIコマンドに改行は使えません")
        print(text, file=self.process.stdin, flush=True)

    def responses(self, command, timeout):
        # 途中でinfoが出続けても期限を延長しない。
        deadline = time.monotonic() + timeout
        self.send(command)
        last = ""
        while True:
            remaining = deadline - time.monotonic()
            try:
                if remaining <= 0:
                    raise queue.Empty
                line = self.lines.get(timeout=remaining)
            except queue.Empty:
                raise TimeoutError(f"{self.label}: {command} 応答期限超過、最終行: {last}") from None
            if line is None:
                raise RuntimeError(f"{self.label}: {command} 中に出力が途絶えました: {last}")
            if line.startswith(("info string invalid ", "info string error")):
                raise RuntimeError(f"{self.label}: {line}")
            last = line
            yield line

    def configure(self, extra):
        name = self.label
        available = set()
        for line in self.responses("usi", 30):
            if line == "usiok":
                break
            if line.startswith("id name "):
                name = line[8:]
            if line.startswith("option name "):
                available.add(line[12:].partition(" type ")[0])
        required = set(extra)
        if "Policy" not in extra:
            required.update(("Threads", "USI_Hash", "USI_OwnBook", "FV_SCALE"))
        if missing := required - available:
            raise RuntimeError(f"{name}: 未対応の設定: {sorted(missing)}")
        options = {k: v for k, v in (OPTIONS | extra).items() if k in available}
        for key, value in options.items():
            self.send(f"setoption name {key} value {value}")
        return {"name": name, "options": options}

    def new_game(self):
        for line in self.responses("isready", 60):
            if line == "readyok":
                break
        self.send("usinewgame")

    def position(self, moves):
        self.send("position startpos" + (" moves " + " ".join(moves) if moves else ""))

    def status(self):
        for line in self.responses("game_status", 5):
            if line.startswith("status "):
                return line.removeprefix("status ")

    def evaluate(self):
        for line in self.responses("eval", 10):
            if line == "Final evaluation: none (in check)":
                return None
            match = EVAL.search(line)
            if match:
                return {"cp": int(match[1]), "internal": int(match[2])}

    def go(self, ms):
        stats = dict.fromkeys(("time", "nodes", "nps", "depth"))
        start = time.monotonic()
        for line in self.responses(f"go movetime {ms}", ms / 1000 + 5):
            if line.startswith("bestmove "):
                if len(line.split()) < 2:
                    raise RuntimeError(f"{self.label}: 指し手のないbestmove")
                return {**stats, "bestmove": line.split()[1],
                        "elapsed_ms": round((time.monotonic() - start) * 1000, 3)}
            if line.startswith("info ") and not line.startswith("info string "):
                stats.update({key: int(value) for key, value in METRIC.findall(line)})

    def close(self):
        with contextlib.suppress(BrokenPipeError):
            self.send("quit")
            self.process.stdin.close()
        try:
            self.process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            # ラッパー経由の実行では、停止しない子プロセスも回収する。
            if os.name == "posix":
                with contextlib.suppress(ProcessLookupError):
                    os.killpg(self.process.pid, signal.SIGKILL)
            else:
                self.process.kill()
            self.process.wait(timeout=2)


def benchmark(engines, opening, ms):
    data = {"moves": opening.split()}
    for label, engine in engines.items():
        engine.new_game()
        engine.position(data["moves"])
        evaluation = engine.evaluate()
        if evaluation is None:
            raise RuntimeError("固定局面で評価値を取得できません")
        data[label] = {**evaluation, **engine.go(ms)}
        engine.send("gameover draw")
    data["eval_equal"] = data["ours"]["internal"] == data["reference"]["internal"]
    return data


def play(engines, opening, black, white, ms):
    for engine in engines.values():
        engine.new_game()
    moves = opening.split()
    record = {"black": black, "white": white, "opening": moves.copy(), "moves": moves,
              "winner": None, "reason": "limit", "searches": []}
    while True:
        # 対局履歴を含めて再生し、千日手等を「投了」として数えない。
        judge = engines["ours"]
        judge.position(moves)
        status = judge.status()
        if status in ("black", "white", "draw"):
            record["reason"] = "terminal"
            record["winner"] = {"black": black, "white": white, "draw": None}[status]
            break
        if len(moves) >= MAX_PLIES:
            break
        side = len(moves) % 2
        label = (black, white)[side]
        engine = engines[label]
        if engine is not judge:
            engine.position(moves)
        result = engine.go(ms)
        record["searches"].append({"engine": label, **result})
        move = result["bestmove"]
        if move == "win" and status != "declaration":
            raise RuntimeError("宣言条件を満たさない勝ち宣言")
        if move in ("win", "resign"):
            record["reason"] = move
            record["winner"] = label if move == "win" else (white, black)[side]
            break
        moves.append(move)
    for label, engine in engines.items():
        winner = record["winner"]
        status = "draw" if winner is None else ("win" if winner == label else "lose")
        engine.send(f"gameover {status}")
    return record


def check_evaluations(engines, path):
    # 最初の4局に加え、成り・持ち駒の増減を必ず含む短い手順を照合する。
    sequences = ["7g7f 3c3d 2g2f 8c8d 8h2b+ 3a2b B*4e".split()]
    with path.open(encoding="utf-8") as stream:
        for line in stream:
            if line.startswith("position startpos moves "):
                sequences.append(line.split()[3:])
                if len(sequences) == 5:
                    break
    if len(sequences) != 5:
        raise ValueError("自己対局の棋譜が4局必要です")
    matches = skipped = 0
    for engine in engines.values():
        engine.new_game()
    for moves in sequences:
        for ply in range(len(moves) + 1):
            for engine in engines.values():
                engine.position(moves[:ply])
            ours, reference = engines["ours"].evaluate(), engines["reference"].evaluate()
            if reference is None:
                skipped += 1
            elif ours is None or ours["internal"] != reference["internal"]:
                raise RuntimeError(f"内部値が不一致: {moves[:ply]} {ours} {reference}")
            else:
                matches += 1
    for engine in engines.values():
        engine.send("gameover draw")
    return {"matches": matches, "in_check": skipped}


def compare(args, report):
    with contextlib.ExitStack() as stack:
        engines = {}
        for label, command in (("ours", args.ours), ("reference", args.reference)):
            engine = Engine(label, command)
            stack.callback(engine.close)
            engines[label] = engine
            extra = {"EvalDir": str(args.eval_dir)}
            if label == "ours" or args.reference_mini:
                extra["Policy"] = "Mini"
            report["engines"][label] = engine.configure(extra)
        if args.eval_games:
            report["evaluations"] = check_evaluations(engines, args.eval_games)
        for opening in OPENINGS[:args.positions]:
            row = benchmark(engines, opening, args.ms)
            report["benchmarks"].append(row)
            if not row["eval_equal"]:
                raise RuntimeError("内部評価値が異なります。モデルとFV_SCALEを確認してください")
        for opening in OPENINGS[:args.pairs]:
            for black, white in (("ours", "reference"), ("reference", "ours")):
                game = play(engines, opening, black, white, args.ms)
                report["games"].append(game)
                print(f"{len(report['games'])}局終了: {game['winner']} ({game['reason']})", file=sys.stderr)


def fixed_summary(rows):
    summary = {
        "eval_matches": sum(row["eval_equal"] for row in rows),
        "move_matches": sum(row["ours"]["bestmove"] == row["reference"]["bestmove"] for row in rows),
    }
    for label in ("ours", "reference"):
        medians = {}
        for name in ("nps", "depth", "nodes", "elapsed_ms"):
            values = [row[label][name] for row in rows if row[label][name] is not None]
            medians[name] = statistics.median(values) if values else None
        summary[label + "_median"] = medians
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ours", required=True)
    parser.add_argument("--reference", required=True)
    parser.add_argument("--reference-mini", action="store_true", help="比較対象もChinpansyのMiniで実行")
    parser.add_argument("--eval-dir", required=True, type=Path)
    parser.add_argument("--eval-games", type=Path, help="selfplay 2 の出力から各手の内部評価値を照合")
    parser.add_argument("--ms", type=int, default=100)
    parser.add_argument("--pairs", type=int, choices=range(6), default=0)
    parser.add_argument("--positions", type=int, choices=range(len(OPENINGS) + 1), default=len(OPENINGS))
    args = parser.parse_args()
    if args.ms < 1 or not args.eval_dir.is_absolute():
        parser.error("--ms は正の整数、--eval-dir は絶対パスで指定してください")
    if args.pairs and not args.positions and not args.eval_games:
        parser.error("対局の前に固定局面または棋譜で評価値を照合してください")
    report = {"ms": args.ms, "engines": {}, "benchmarks": [], "games": []}
    try:
        compare(args, report)
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
        report["error"] = str(error)
        print(error, file=sys.stderr)
    games = report["games"]
    report["summary"] = {
        **fixed_summary(report["benchmarks"]),
        "ours": sum(game["winner"] == "ours" for game in games),
        "reference": sum(game["winner"] == "reference" for game in games),
        "limit": sum(game["reason"] == "limit" for game in games),
        "draw": sum(game["reason"] == "terminal" and game["winner"] is None for game in games),
    }
    json.dump(report, sys.stdout, ensure_ascii=False, indent=2)
    print()
    return 1 if "error" in report else 0


if __name__ == "__main__":
    sys.exit(main())
