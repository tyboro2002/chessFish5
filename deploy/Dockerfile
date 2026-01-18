FROM python:3.11-slim

# Apply OS security updates and install minimal tools
RUN apt-get update \
 && apt-get upgrade -y \
 && apt-get install -y --no-install-recommends ca-certificates libpng16-16 libstdc++6 libgl1 \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /opt/bot

# Copy lichess bot script
COPY uci/lichess_bot.py ./uci/lichess_bot.py

# Copy engine binary into the image
COPY cmake-build-release/ChessFish5UCI /opt/engine/ChessFish5UCI
# Ensure engine is executable
RUN chmod +x /opt/engine/ChessFish5UCI

# Upgrade pip and install runtime Python deps
RUN python -m pip install --upgrade pip setuptools wheel \
 && pip install requests

# Do NOT bake secrets into the image. Provide LICHESS_TOKEN at runtime:
# docker run -e LICHESS_TOKEN=your_token_here --rm chessfish5-bot

CMD ["python", "uci/lichess_bot.py", "--engine", "/opt/engine/ChessFish5UCI", "--depth", "6", "--max-wait", "3000", "--challenge-bots", "--challenge-rated"]