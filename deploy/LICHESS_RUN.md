Quick steps to let your engine play on Lichess

0) Preconditions
- You have a Lichess bot account and a bot API token with "Play as a bot" permission.
- You built the UCI engine binary (ChessFish5UCI). Ensure it's executable.

1) Test engine locally (quick UCI smoke test)
$ echo -e "uci\nisready\nposition startpos\ngo depth 2\n" | ./ChessFish5UCI
You should see a "bestmove ..." line within a short time.

2) Run the connector locally (Python script)
$ export LICHESS_TOKEN="your_bot_token_here"
$ python uci/lichess_bot.py --engine /full/path/to/ChessFish5UCI --depth 4

- The script auto-accepts incoming challenges. It prints game starts and moves to stdout.

3) Run via Docker (if you built the image)
$ docker run -e LICHESS_TOKEN=your_bot_token --rm chessfish5-bot
(Ensure the binary is included in the image or mounted to /opt/engine/ChessFish5UCI.)

4) Challenge your bot
- From a normal Lichess account (not the bot), open: https://lichess.org/@/YourBotUsername
- Click "Challenge", select time control and settings, then "Challenge".
- The connector will auto-accept and start playing.

5) Monitoring and logs
- If running locally: watch console output where you started the connector.
- If running in Docker: use `docker logs -f <container-id>` to follow logs.
- The script prints when it plays moves and any failures returned by Lichess.

6) Common problems & quick fixes
- "no move" or engine silent: re-run the UCI smoke test (step 1) and ensure engine path is correct and executable.
- Token errors / 401: verify token and scopes, and that it's pasted correctly into LICHESS_TOKEN.
- Slow moves or timeouts: reduce depth, use, or increase resources.
- If games don't start: ensure the account is a bot account (Lichess bot policy) and token is correct.

7) Advanced
- To have the bot challenge others automatically, you can use Lichess APIs (POST /api/challenge/{username}) — not covered here.
- For production, run the Docker container on a VPS and configure a systemd service or container orchestrator.
- The connector starts one engine process per game and reuses it for every move, sends the real game clock to the engine,
  accepts standard and from-position challenges (other variants are declined), and restarts the engine if it crashes or hangs.

That's it — challenge your bot from a regular Lichess account and watch the connector accept and the engine play. If you want, I can:
- add a small health-check endpoint or log file,
- or add per-game process limits / resource controls.
