# Minimal Lichess bot connector. Requires: pip install requests
# Usage: LICHESS_TOKEN=<token> python uci/lichess_bot.py --engine ./ChessFish5UCI --depth 4

import os, sys, time, json, argparse, threading, subprocess
import requests
from typing import Optional
import random

LI_URL = "https://lichess.org"
TOKEN = os.environ.get("LICHESS_TOKEN") or os.environ.get("LICHESS_BOT_TOKEN")
if not TOKEN:
    print("Set LICHESS_TOKEN env var to your bot token.")
    sys.exit(1)
HEADERS = {"Authorization": f"Bearer {TOKEN}"}

def get_my_id():
    r = requests.get(LI_URL + "/api/account", headers=HEADERS)
    r.raise_for_status()
    return r.json()["id"]

def accept_challenge(challenge_id):
    url = f"{LI_URL}/api/challenge/{challenge_id}/accept"
    r = requests.post(url, headers=HEADERS)
    return r.status_code == 200

def post_move(game_id, move):  # move in UCI (e2e4)
    # Try bot endpoint first (preferred for bot tokens), then fall back to board endpoint.
    bot_url = f"{LI_URL}/api/bot/game/{game_id}/move/{move}"
    board_url = f"{LI_URL}/api/board/game/{game_id}/move/{move}"

    r_bot = None
    r_board = None

    try:
        r_bot = requests.post(bot_url, headers=HEADERS, timeout=10)
    except requests.exceptions.RequestException as e:
        print(f"[post_move] network error posting to /api/bot endpoint: {e}")
        r_bot = None

    if r_bot is not None and r_bot.status_code == 200:
        print(f"[post_move] used /api/bot endpoint success: {move}")
        return r_bot

    # Try board endpoint as a fallback
    try:
        r_board = requests.post(board_url, headers=HEADERS, timeout=10)
    except requests.exceptions.RequestException as e:
        print(f"[post_move] network error posting to /api/board endpoint: {e}")
        return None

    # Log diagnostics
    if r_bot is not None and r_bot.status_code != 200:
        print(f"[post_move] /api/bot returned {r_bot.status_code}, body={r_bot.text[:300]}")
    if r_board is not None and r_board.status_code != 200:
        print(f"[post_move] /api/board returned {r_board.status_code}, body={r_board.text[:300]}")

    if (r_bot is not None and r_bot.status_code == 403) or (r_board is not None and r_board.status_code == 403):
        print("[post_move] 403 Forbidden: token may lack 'board:play' scope or may not be a bot token.")
        print("[post_move] Ensure you are using a bot token (Account > OAuth tokens) with 'Play as a bot' / board:play scope.")
    return r_board if r_board is not None else r_bot

def run_uci_and_get_move(engine_path, moves_san, depth):
    # start engine, send UCI commands, read bestmove
    try:
        p = subprocess.Popen([engine_path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    except FileNotFoundError:
        print(f"[engine] executable not found: {engine_path}")
        return None
    except Exception as e:
        print(f"[engine] failed to start engine process: {e}")
        return None

    def send(cmd):
        try:
            p.stdin.write(cmd + "\n")
            p.stdin.flush()
        except Exception:
            pass

    # basic uci handshake (some engines ignore)
    send("uci")
    send("isready")
    # position and search
    if moves_san.strip():
        send("position startpos moves " + moves_san.strip())
    else:
        send("position startpos")
    send(f"go depth {depth}")

    best = None
    while True:
        line = p.stdout.readline()
        if not line:
            continue
        line = line.strip()
        # debug output for engine lines (optional)
        if line:
            print(f"[engine] {line}")
        if line.startswith("bestmove"):
            parts = line.split()
            if len(parts) >= 2:
                best = parts[1]
            break
    try:
        p.kill()
    except:
        pass
    return best

# New: quick smoke-test to validate engine binary inside container/host.
def smoke_test_engine(engine_path, depth=1, timeout=6):
    print(f"[smoke] testing engine at '{engine_path}' with depth={depth}")
    # Use a short-lived process and communicate with timeout
    try:
        p = subprocess.Popen([engine_path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    except FileNotFoundError:
        print(f"[smoke] engine binary not found: {engine_path}")
        return False
    except Exception as e:
        print(f"[smoke] failed to start engine: {e}")
        return False

    cmds = "uci\nisready\nposition startpos\ngo depth %d\n" % depth
    try:
        out, err = p.communicate(cmds, timeout=timeout)
    except subprocess.TimeoutExpired:
        try:
            p.kill()
        except:
            pass
        print(f"[smoke] timeout after {timeout}s (engine hung or too slow at depth {depth})")
        return False
    except Exception as e:
        print(f"[smoke] communicate failed: {e}")
        try:
            p.kill()
        except:
            pass
        return False

    if "bestmove" in out:
        print("[smoke] engine responded with bestmove")
        return True
    else:
        print("[smoke] engine did not return bestmove. stdout:\n", out[:1000], "\nstderr:\n", err[:1000])
        return False

## Active game tracking for coordination
active_games = 0
active_games_lock = threading.Lock()
# track last posted open seek id so we don't post duplicates and can cancel
last_seek_id = None
last_seek_lock = threading.Lock()

def mark_game_started():
    global active_games
    with active_games_lock:
        active_games += 1

def mark_game_finished():
    global active_games
    with active_games_lock:
        if active_games > 0:
            active_games -= 1

def cancel_open_seek(seek_id: str):
    """Cancel an open seek by id (best-effort). Skip placeholder ids."""
    if not seek_id:
        return False
    if isinstance(seek_id, str) and seek_id.startswith("posted:"):
        print(f"[open_seek] seek id is placeholder ({seek_id}); nothing to cancel")
        return False
    url = f"{LI_URL}/api/challenge/{seek_id}"
    try:
        r = requests.delete(url, headers=HEADERS, timeout=10)
    except requests.exceptions.RequestException as e:
        print(f"[open_seek] network error cancelling seek {seek_id}: {e}")
        return False
    if r.status_code in (200,204):
        print(f"[open_seek] cancelled seek {seek_id} (status {r.status_code})")
        return True
    else:
        print(f"[open_seek] failed to cancel seek {seek_id}: {r.status_code} body={r.text[:300]}")
        return False

def post_open_seek(base_time_s:int=300, inc_s:int=0, rated:bool=True, color:str="random"):
    """
    Create a public open seek. Returns JSON response on success or None on error.
    Sets global last_seek_id when successful (or to a placeholder if no id found).
    """
    global last_seek_id
    url = f"{LI_URL}/api/challenge/open"
    data = {
        "rated": "true" if rated else "false",
        "clock.limit": str(int(base_time_s)),
        "clock.increment": str(int(inc_s)),
        "color": color
    }
    print(f"[open_seek] posting seek: {data}")
    try:
        r = requests.post(url, headers=HEADERS, data=data, timeout=15)
    except requests.exceptions.RequestException as e:
        print(f"[open_seek] network error posting open seek: {e}")
        return None
    print(f"[open_seek] response status: {r.status_code}")
    if r.status_code in (200,201):
        js = None
        cid = None
        try:
            js = r.json()
        except Exception:
            js = None

        # Try several likely locations for the challenge id
        if isinstance(js, dict):
            try:
                if "challenge" in js and isinstance(js["challenge"], dict) and "id" in js["challenge"]:
                    cid = js["challenge"]["id"]
                elif "id" in js:
                    cid = js["id"]
                elif "challengeId" in js:
                    cid = js["challengeId"]
            except Exception:
                cid = None

        # Try Location header if JSON did not contain id
        if cid is None:
            loc = r.headers.get("Location") or r.headers.get("location")
            if loc:
                try:
                    # extract last path segment
                    import urllib.parse
                    path = urllib.parse.urlparse(loc).path
                    seg = path.rstrip("/").split("/")[-1]
                    if seg:
                        cid = seg
                except Exception:
                    cid = None

        with last_seek_lock:
            if cid:
                last_seek_id = cid
                print(f"[open_seek] posted seek ok id={cid}")
            else:
                # store placeholder so we don't immediately repost; keep debugging info
                placeholder = "posted:" + str(int(time.time()))
                last_seek_id = placeholder
                print(f"[open_seek] posted seek but no id found; storing placeholder {placeholder}")
                # log response body for debugging (trimmed)
                try:
                    txt = r.text
                    print(f"[open_seek] response body (trimmed): {txt[:1000]}")
                except Exception:
                    pass
        return js
    else:
        print(f"[open_seek] failed to post seek: {r.status_code} body={r.text[:300]}")
        return None

def open_seek_loop(interval_s:int, base_time_s:int, inc_s:int, rated:bool, color:str):
    """Background loop: post open seeks when not currently playing."""
    global last_seek_id
    print(f"[open_seek] starting open-seek loop (interval={interval_s}s, time={base_time_s}s+{inc_s}s inc, rated={rated}, color={color})")
    while True:
        with active_games_lock:
            have_active = active_games > 0
        with last_seek_lock:
            have_seek = last_seek_id is not None
            cur_seek = last_seek_id
        if have_active:
            # cancel any existing seek while in-game
            if have_seek:
                print(f"[open_seek] in-game detected; cancelling existing seek {cur_seek}")
                cancelled = cancel_open_seek(cur_seek)
                with last_seek_lock:
                    last_seek_id = None if cancelled else cur_seek
        else:
            # If we have no seek recorded, post one
            if not have_seek:
                print("[open_seek] idle and no active seek; posting a new open seek")
                post_open_seek(base_time_s=base_time_s, inc_s=inc_s, rated=rated, color=color)
            else:
                # Optionally, could verify seek still exists; for now just log that it's present
                print(f"[open_seek] idle and existing seek recorded: {cur_seek}")
        time.sleep(max(1, interval_s))

def get_online_bots(my_rating: int, rating_range: int):
    """Fetch a list of online bot usernames from the Lichess API and filter by rating."""
    try:
        r = requests.get(f"{LI_URL}/api/bot/online", headers=HEADERS, timeout=15, stream=True)
        r.raise_for_status()
        bots = []
        # Iterate over each line in the response (newline-delimited JSON)
        for line in r.iter_lines(decode_unicode=True):
            if not line.strip():
                continue
            try:
                bot = json.loads(line)
                if isinstance(bot, dict) and 'id' in bot and 'perfs' in bot:
                    # Extract the bot's blitz rating
                    blitz_rating = bot.get('perfs', {}).get('blitz', {}).get('rating', 0)
                    # Check if the bot's rating is within the acceptable range
                    if my_rating - rating_range <= blitz_rating <= my_rating + rating_range:
                        bots.append(bot['id'])
            except json.JSONDecodeError as e:
                print(f"[challenge_bots] Error decoding bot JSON: {e}")
        return bots
    except Exception as e:
        print(f"[challenge_bots] Error fetching online bots: {e}")
        return []

def challenge_bots_loop(my_id: str, my_rating: int, rating_range: int, interval_s: int, time_s: int, inc_s: int, rated: bool):
    """Periodically challenge a random online bot within the rating range when idle."""
    print(f"[challenge_bots] Starting bot challenge loop (interval={interval_s}s, time={time_s}s+{inc_s}s inc, rated={rated}, rating_range={rating_range})")
    while True:
        with active_games_lock:
            have_active = active_games > 0
        
        if not have_active:
            print("[challenge_bots] Idle. Fetching online bots...")
            bots = get_online_bots(my_rating, rating_range)
            if my_id:
                bots = [b for b in bots if b.lower() != my_id.lower()]
            
            if not bots:
                print("[challenge_bots] No other online bots found within rating range. Waiting...")
            else:
                opponent = random.choice(bots)
                print(f"[challenge_bots] Challenging random online bot: {opponent}")
                url = f"{LI_URL}/api/challenge/{opponent}"
                data = {"rated": str(rated).lower(), "clock.limit": time_s, "clock.increment": inc_s}
                try:
                    requests.post(url, headers=HEADERS, data=data, timeout=10)
                except Exception as e:
                    print(f"[challenge_bots] Failed to send challenge to {opponent}: {e}")
        
        time.sleep(interval_s)

def handle_game(game_id, my_id, engine_path, depth, max_wait_ms):
    # mark game active for coordination
    mark_game_started()
    try:
        # stream game state (non-persistent mode)
        url_board = f"{LI_URL}/api/board/game/stream/{game_id}"
        url_bot = f"{LI_URL}/api/bot/game/stream/{game_id}"
        resp = None

        # Try board stream first, but if we get a 403 try the bot-specific endpoint.
        try:
            resp = requests.get(url_board, headers=HEADERS, stream=True, timeout=60)
            if resp.status_code == 403:
                print(f"[{game_id}] /api/board stream returned 403, trying bot endpoint...")
                resp.close()
                resp = requests.get(url_bot, headers=HEADERS, stream=True, timeout=60)
                if resp.status_code == 403:
                    print(f"[{game_id}] Forbidden (403) on both /api/board and /api/bot stream endpoints. Check token scope and that the bot is part of this game.")
                    return
            resp.raise_for_status()
        except requests.exceptions.RequestException as e:
            # If the request raised and has a response with 403, try bot endpoint as fallback.
            resp_obj = getattr(e, "response", None)
            if resp_obj is not None and resp_obj.status_code == 403:
                try:
                    print(f"[{game_id}] initial stream request failed with 403, trying bot endpoint...")
                    resp = requests.get(url_bot, headers=HEADERS, stream=True, timeout=60)
                    if resp.status_code == 403:
                        print(f"[{game_id}] Forbidden (403) on both endpoints. Ensure token is a bot token with 'Play as a bot' scope and that the bot joined the game.")
                        return
                    resp.raise_for_status()
                except requests.exceptions.RequestException as e2:
                    print(f"[{game_id}] failed to open bot stream endpoint: {e2}")
                    return
            else:
                print(f"[{game_id}] network/HTTP error when opening stream: {e}")
                return

        # At this point 'resp' is an open stream (from board or bot endpoint)
        try:
            moves_seen = ""
            color = None
            for raw in resp.iter_lines(decode_unicode=True):
                if raw is None or raw == b'':
                    continue
                try:
                    ob = json.loads(raw)
                except Exception:
                    continue
                t = ob.get("type","")
                if t == "gameFull":
                    # determine color and initial moves
                    white = ob.get("white",{}).get("id","")
                    color = "white" if white == my_id else "black"
                    moves_seen = ob.get("state",{}).get("moves","").strip()
                elif t == "gameState":
                    moves_seen = ob.get("moves","").strip()
                else:
                    continue
                # decide if it's our turn
                moves_list = moves_seen.split() if moves_seen else []
                moves_count = len(moves_list)
                our_turn = (color == "white" and moves_count % 2 == 0) or (color == "black" and moves_count % 2 == 1)
                if our_turn:
                    moves_san = " ".join(moves_list)
                    print(f"[{game_id}] our_turn. moves so far: '{moves_san}'  (non-persistent)")
                    # max_wait_ms is milliseconds; convert to seconds for timeout_seconds (None means auto heuristic)
                    timeout_seconds = (max_wait_ms / 1000.0) if (max_wait_ms and max_wait_ms > 0) else None
                    best = run_uci_and_get_move(engine_path, moves_san, depth)
                    print(f"[{game_id}] engine returned: {best}")
                    if not best:
                        print(f"[{game_id}] engine returned no move (timeout or error)")
                        break
                    rpost = post_move(game_id, best)
                    if rpost is None:
                        print(f"[{game_id}] post_move returned None")
                        break
                    if rpost.status_code == 200:
                        print(f"[{game_id}] played {best}")
                    else:
                        print(f"[{game_id}] failed move {best}, status {rpost.status_code}, body={rpost.text}")
                        break
        finally:
            if resp is not None:
                try:
                    resp.close()
                except:
                    pass
    finally:
        # mark finished for coordination
        mark_game_finished()

def event_loop(engine_path, depth, max_wait):
    my_id = get_my_id()
    print("Bot id:", my_id)
    url = LI_URL + "/api/stream/event"
    with requests.get(url, headers=HEADERS, stream=True) as r:
        r.raise_for_status()
        for raw in r.iter_lines(decode_unicode=True):
            if not raw:
                continue
            try:
                ev = json.loads(raw)
            except:
                continue
            et = ev.get("type","")
            if et == "challenge":
                chal = ev.get("challenge",{})
                cid = chal.get("id")
                print("Incoming challenge:", cid, "from", chal.get("challenger",{}).get("id"))
                accept_challenge(cid)
            elif et == "gameStart":
                game = ev.get("game",{})
                gid = game.get("id")
                print("Game started:", gid)
                # spawn thread to handle game stream
                th = threading.Thread(target=handle_game, args=(gid,my_id,engine_path,depth,max_wait), daemon=True)
                th.start()

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--engine", required=True, help="path to UCI engine binary")
    ap.add_argument("--depth", type=int, default=7, help="search depth for engine go depth")
    ap.add_argument("--max-wait", type=int, default=1000, help="max milliseconds to wait for engine per move (0 = auto heuristic)")
    # Open seeks (auto-find opponents)
    ap.add_argument("--open-seeks", action="store_true", help="create public open seeks so opponents can play the bot")
    ap.add_argument("--seek-interval", type=int, default=30, help="seconds between open seek posts")
    ap.add_argument("--seek-time", type=int, default=300, help="base clock time in seconds for open seeks")
    ap.add_argument("--seek-inc", type=int, default=0, help="clock increment in seconds for open seeks")
    ap.add_argument("--seek-rated", action="store_true", help="make open seeks rated (default false if not provided)")
    ap.add_argument("--seek-color", choices=["white","black","random"], default="random", help="color preference for open seeks")
    # Challenge online bots
    ap.add_argument("--challenge-bots", action="store_true", help="Automatically challenge other online bots.")
    ap.add_argument("--challenge-interval", type=int, default=60, help="Seconds between challenging bots.")
    ap.add_argument("--challenge-time", type=int, default=300, help="Base clock time for challenges.")
    ap.add_argument("--challenge-inc", type=int, default=0, help="Clock increment for challenges.")
    ap.add_argument("--challenge-rated", action="store_true", help="Make challenges to bots rated.")
    ap.add_argument("--rating-range", type=int, default=200, help="Acceptable rating range for bot challenges.")
    args = ap.parse_args()

    # Run smoke-test before connecting to lichess
    ok = smoke_test_engine(args.engine, depth=1, timeout=6)
    if not ok:
        print("Engine smoke-test failed. Fix engine binary (executable, correct platform, libraries) before running the bot.")
        sys.exit(1)

    # If open seeks requested, start background poster thread (will post only when not in a game)
    if args.open_seeks:
        t = threading.Thread(target=open_seek_loop, args=(args.seek_interval, args.seek_time, args.seek_inc, args.seek_rated, args.seek_color), daemon=True)
        t.start()

    # If challenging bots, start that loop
    if args.challenge_bots:
        my_id = get_my_id()
        my_rating = requests.get(f"{LI_URL}/api/account", headers=HEADERS).json().get("perfs", {}).get("blitz", {}).get("rating", 1500)
        t_challenge = threading.Thread(target=challenge_bots_loop, args=(my_id, my_rating, args.rating_range, args.challenge_interval, args.challenge_time, args.challenge_inc, args.challenge_rated), daemon=True)
        t_challenge.start()

    try:
        event_loop(args.engine, args.depth, args.max_wait)
    except KeyboardInterrupt:
        print("Exiting")
        t.start()

    # If challenging bots, start that loop
    if args.challenge_bots:
        my_id = get_my_id()
        my_rating = requests.get(f"{LI_URL}/api/account", headers=HEADERS).json().get("perfs", {}).get("blitz", {}).get("rating", 1500)
        t_challenge = threading.Thread(target=challenge_bots_loop, args=(my_id, my_rating, args.rating_range, args.challenge_interval, args.challenge_time, args.challenge_inc, args.challenge_rated), daemon=True)
        t_challenge.start()

    try:
        event_loop(args.engine, args.depth, args.max_wait)
    except KeyboardInterrupt:
        print("Exiting")
        my_rating = requests.get(f"{LI_URL}/api/account", headers=HEADERS).json().get("perfs", {}).get("blitz", {}).get("rating", 1500)
        t_challenge = threading.Thread(target=challenge_bots_loop, args=(my_id, my_rating, args.rating_range, args.challenge_interval, args.challenge_time, args.challenge_inc, args.challenge_rated), daemon=True)
        t_challenge.start()

    try:
        event_loop(args.engine, args.depth, args.max_wait)
    except KeyboardInterrupt:
        print("Exiting")
