# Makes the board pictures for docs/src/Tests.html (docs/src/img/tests/*.svg).
# Needs python-chess:  pip install chess      Run:  python3 docs/tools/test_boards.py
import os, sys, chess, chess.svg
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', 'src', 'img', 'tests')
os.makedirs(OUT, exist_ok=True)
COLORS = {'square light': '#eef0f3', 'square dark': '#b4bac3', 'margin': '#ffffff', 'coord': '#5b6069',
          'square light lastmove': '#f6d3cf', 'square dark lastmove': '#e8a29b'}
RED, GREEN, GREY = '#e3261ccc', '#1f9d55cc', '#5b6069aa'

def sq(name): return chess.parse_square(name)

def _center(name):
    f, r = chess.square_file(sq(name)), chess.square_rank(sq(name))
    return 15 + f * 45 + 22.5, 15 + (7 - r) * 45 + 22.5

def _arrow(f, t, color):
    """An arrow from square f to square t, drawn over the board (same units as the board: 45 per square)."""
    import math
    (x1, y1), (x2, y2) = _center(f), _center(t)
    d = math.hypot(x2 - x1, y2 - y1); ux, uy = (x2 - x1) / d, (y2 - y1) / d
    hx, hy = x2 - ux * 18, y2 - uy * 18                     # where the head starts
    px, py = -uy, ux
    head = f"{x2 - ux * 4:.1f},{y2 - uy * 4:.1f} {hx + px * 12:.1f},{hy + py * 12:.1f} {hx - px * 12:.1f},{hy - py * 12:.1f}"
    return (f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{hx:.1f}" y2="{hy:.1f}" stroke="{color}" stroke-width="9" stroke-linecap="round"/>'
            f'<polygon points="{head}" fill="{color}"/>')

def board(name, fen, arrows=(), fill=None, size=200, lastmove=None):
    """fen: the board part or a full FEN. arrows: (from, to, colour) tuples."""
    b = chess.BaseBoard(fen.split()[0])
    svg = chess.svg.board(b, size=size, coordinates=True, colors=COLORS,
        fill={sq(k): v for k, v in (fill or {}).items()},
        lastmove=chess.Move(sq(lastmove[0]), sq(lastmove[1])) if lastmove else None)
    if arrows:
        svg = svg[:svg.rindex('</svg>')] + ''.join(_arrow(f, t, c) for f, t, c in arrows) + '</svg>'
    open(os.path.join(OUT, name + '.svg'), 'w').write(svg)
    return 'img/tests/' + name + '.svg'

# ---------------------------------------------------------------- 2 · move generation
PERFT = [
    ('perft_start', 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'),
    ('perft_kiwipete', 'r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1'),
    ('perft_pos3', '8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1'),
    ('perft_pos4', 'r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1'),
    ('perft_pos4m', 'r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1'),
    ('perft_pos5', 'rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8'),
    ('perft_pos6', 'r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10'),
]
for n, f in PERFT: board(n, f, size=210)

FLIP = [  # (name, fen, from, to)
    ('flip_w1', '8/8/8/8/8/8/4P3/8', 'e2', 'e4'), ('flip_w2', '8/8/8/8/8/8/p7/R7', 'a1', 'a2'),
    ('flip_w3', '8/8/8/8/8/8/8/4K2R', 'e1', 'g1'), ('flip_w4', '8/8/8/3pP3/8/8/8/8', 'e5', 'd6'),
    ('flip_w5', '8/4P3/8/8/8/8/8/8', 'e7', 'e8'),
    ('flip_b1', '8/4p3/8/8/8/8/8/8', 'e7', 'e6'), ('flip_b2', 'r7/P7/8/8/8/8/8/8', 'a8', 'a7'),
    ('flip_b3', '4k2r/8/8/8/8/8/8/8', 'e8', 'g8'), ('flip_b4', '8/8/8/8/3Pp3/8/8/8', 'e4', 'd3'),
    ('flip_b5', '8/8/8/8/8/8/4p3/8', 'e2', 'e1'), ('flip_b6', '8/4p3/8/8/8/8/8/8', 'e7', 'e5'),
]
for n, f, a, b in FLIP: board(n, f, arrows=[(a, b, RED)], size=150)

HAS = [  # (letter, name, fen, has moves)
    ('A', 'Stalemate example', '7k/5Q2/6K1/8/8/8/8/8 b', False), ('B', 'Castling available', '4k3/8/8/8/8/8/8/4K2R w', True),
    ('C', 'Pawn single push', '4k3/8/8/8/8/8/4P3/4K3 w', True), ('D', 'En passant available', '4k3/8/8/3pP3/8/8/8/4K3 w', True),
    ('E', 'Promotion available', '4k3/4P3/8/8/8/8/8/4K3 w', True), ('F', 'King moves available', '4k3/8/8/8/3K4/8/8/8 w', True),
    ('G', 'Blocked pawns, no moves', '4k3/8/8/8/3q1q2/4p3/4P3/4K3 w', False), ('H', 'Black king moves', '8/8/8/3k4/8/8/8/4K3 b', True),
    ('I', 'In check, capture escapes', '4k3/8/8/8/8/8/4r3/4K1N1 w', True), ('J', 'Checkmate', '4k3/8/2P5/8/2B4Q/4RR2/8/4K3 b', False),
    ('K', 'Protected pawn, no moves', '4k3/4P3/4Q3/8/8/8/8/4K3 b', False), ('L', 'Kings close, not adjacent', '8/8/8/8/8/4k3/8/4K3 w', True),
    ('M', 'Lone queen has moves', '4k3/8/8/8/7Q/8/8/4K3 w', True), ('N', 'Knight has moves', '4k3/8/8/8/8/8/8/1N2K3 w', True),
    ('O', 'Rook has moves', '4k3/8/8/8/8/8/8/R3K3 w', True), ('P', 'Rook blocked, no moves', '4k3/8/3p4/2pPp3/2PRP3/3P4/2q3q1/4K3 w', False),
    ('Q', 'King in check can escape', '4k3/8/8/8/8/8/4r3/4K3 w', True), ('R', 'Another checkmate', '7k/6QR/8/8/8/8/8/4K3 b', False),
    ('S', 'Pawn capture available', '4k3/8/8/2p5/3P4/8/8/4K3 w', True), ('T', 'Blocked promotion, no moves', '4n3/4P3/8/8/8/1nn3nn/8/k3K3 w', False),
    ('U', 'Several pieces have moves', '4k3/8/8/8/8/8/8/RN2K3 w', True), ('V', 'Queen boxed in, no moves', '1rr1k3/8/8/8/8/p7/PN6/QK6 w', False),
    ('W', 'Queen has moves', '4k3/8/8/8/3Q4/8/8/4K3 w', True), ('X', 'Seven queens, no moves', 'QQQQQQQ1/1K6/8/8/8/8/8/7k b', False),
    ('Y', 'Pawn double push', '4k3/8/8/8/8/8/4P3/4K3 w', True), ('Z', 'Kings far apart, black', '4k3/8/8/8/8/8/8/4K3 b', True),
]
for L, n, f, has in HAS: board('has_' + L, f, size=150)

# ---------------------------------------------------------------- 3 · Zobrist
board('zob_ep', '4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1', fill={'d6': '#e3261c55'}, size=180)
board('zob_transpo', 'r1bqkb1r/pppppppp/2n2n2/8/8/2N2N2/PPPPPPPP/R1BQKB1R w KQkq - 4 3', size=180)
board('zob_castle', 'r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1', size=180)

# ---------------------------------------------------------------- 4 · special moves: before (arrow) and after
SPECIAL = [  # (name, before, move, after)
    ('wOO', 'r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1', 'e1g1', 'r3k2r/8/8/8/8/8/8/R4RK1 b kq - 1 1'),
    ('wOOO', 'r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1', 'e1c1', 'r3k2r/8/8/8/8/8/8/2KR3R b kq - 1 1'),
    ('bOO', 'r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1', 'e8g8', 'r4rk1/8/8/8/8/8/8/R3K2R w KQ - 1 2'),
    ('bOOO', 'r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1', 'e8c8', '2kr3r/8/8/8/8/8/8/R3K2R w KQ - 1 2'),
    ('kstep', 'r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1', 'e1e2', 'r3k2r/8/8/8/8/8/4K3/R6R b kq - 1 1'),
    ('rookh1', 'r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1', 'h1h2', 'r3k2r/8/8/8/8/8/7R/R3K3 b Qkq - 1 1'),
    ('rooka1', 'r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1', 'a1a2', 'r3k2r/8/8/8/8/8/R7/4K2R b Kkq - 1 1'),
    ('rxa8', 'r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1', 'a1a8', 'R3k2r/8/8/8/8/8/8/4K2R b Kk - 0 1'),
    ('epset', 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1', 'e2e4', 'rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1'),
    ('epclear', 'rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1', 'g8f6', 'rnbqkb1r/pppppppp/5n2/8/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 1 2'),
    ('epwhite', '4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1', 'e5d6', '4k3/8/3P4/8/8/8/8/4K3 b - - 0 1'),
    ('epblack', '4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1', 'd4e3', '4k3/8/8/8/8/4p3/8/4K3 w - - 0 2'),
    ('promoQ', '4k3/1P6/8/8/8/8/8/4K3 w - - 0 1', 'b7b8', '1Q2k3/8/8/8/8/8/8/4K3 b - - 0 1'),
    ('promoR', '4k3/1P6/8/8/8/8/8/4K3 w - - 0 1', 'b7b8', '1R2k3/8/8/8/8/8/8/4K3 b - - 0 1'),
    ('promoB', '4k3/1P6/8/8/8/8/8/4K3 w - - 0 1', 'b7b8', '1B2k3/8/8/8/8/8/8/4K3 b - - 0 1'),
    ('promoN', '4k3/1P6/8/8/8/8/8/4K3 w - - 0 1', 'b7b8', '1N2k3/8/8/8/8/8/8/4K3 b - - 0 1'),
    ('promoXN', 'r3k3/1P6/8/8/8/8/8/4K3 w q - 0 1', 'b7a8', 'N3k3/8/8/8/8/8/8/4K3 b - - 0 1'),
    ('promoBlack', '4k3/8/8/8/8/8/6p1/K7 b - - 0 1', 'g2g1', '4k3/8/8/8/8/8/8/K5q1 w - - 0 2'),
    ('quiet', '4k3/8/8/8/8/8/4P3/R3K3 w - - 7 20', 'a1a2', '4k3/8/8/8/8/8/R3P3/4K3 b - - 8 20'),
    ('pawnclock', '4k3/8/8/8/8/8/4P3/R3K3 w - - 7 20', 'e2e3', '4k3/8/8/8/8/4P3/8/R3K3 b - - 0 20'),
    ('captureclock', 'r3k3/8/8/8/8/8/8/R3K3 w - - 7 20', 'a1a8', 'R3k3/8/8/8/8/8/8/4K3 b - - 0 20'),
    ('fullmove', '4k3/8/8/8/8/8/8/R3K3 b - - 0 20', 'e8d7', '8/3k4/8/8/8/8/8/R3K3 w - - 1 21'),
]
for n, before, mv, after in SPECIAL:
    board('sp_' + n + '_a', before, arrows=[(mv[:2], mv[2:4], RED)], size=150)
    board('sp_' + n + '_b', after, lastmove=(mv[:2], mv[2:4]), size=150)

# ---------------------------------------------------------------- 5 · game-end rules
END = [
    ('fools', 'rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3'),
    ('backrank', 'R5k1/5ppp/8/8/8/8/8/6K1 b - - 0 1'),
    ('stalemate', '7k/5Q2/6K1/8/8/8/8/8 b - - 0 1'),
    ('start', 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'),
    ('kk', '4k3/8/8/8/8/8/8/4K3 w - - 0 1'), ('kbk', '4k3/8/8/8/8/8/8/2B1K3 w - - 0 1'),
    ('knk', '4k3/8/8/8/8/8/8/1N2K3 w - - 0 1'), ('krk', '4k3/8/8/8/8/8/8/R3K3 w - - 0 1'),
    ('kpk', '4k3/8/8/8/8/8/4P3/4K3 w - - 0 1'),
]
for n, f in END: board('end_' + n, f, size=150)
board('end_fifty', '4k3/8/8/8/8/8/8/R3K3 w - - 99 60', arrows=[('a1', 'a2', GREY)], size=150)
board('end_mate100', '6k1/5ppp/8/8/8/8/8/R5K1 w - - 99 80', arrows=[('a1', 'a8', RED)], size=150)
board('end_threefold', 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1',
      arrows=[('g1', 'f3', GREY), ('f3', 'g1', GREY), ('g8', 'f6', GREY), ('f6', 'g8', GREY)], size=150)

# ---------------------------------------------------------------- 6/7 · FEN and evaluation symmetry
board('fen_example', 'r3k2r/8/8/3pP3/8/8/8/R3K2R w Kq d6 13 42', fill={'d6': '#e3261c55'}, size=180)
board('sym_a', 'r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10', size=180)
flipped = chess.Board('r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10').mirror()
board('sym_b', flipped.fen(), size=180)

# ---------------------------------------------------------------- 8 · search sanity
board('s_mate1w', '6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1', arrows=[('a1', 'a8', GREEN)], size=170)
board('s_mate1b', 'r5k1/8/8/8/8/8/5PPP/6K1 b - - 0 1', arrows=[('a8', 'a1', GREEN)], size=170)
board('s_mate2', 'kbK5/pp6/1P6/8/8/8/8/R7 w - - 0 1', arrows=[('a1', 'a6', GREEN)], size=170)
board('s_queenw', '4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1', arrows=[('d1', 'd5', GREEN)], size=170)
board('s_queenb', '3rk3/8/8/8/3Q4/8/8/4K3 b - - 0 1', arrows=[('d8', 'd4', GREEN)], size=170)
board('s_stalemate', '7k/8/6K1/8/8/8/8/5Q2 w - - 0 1', arrows=[('f1', 'f8', GREEN)], fill={'f7': '#e3261c88'}, size=170)
board('s_only', '7k/8/8/8/8/8/6q1/7K w - - 0 1', arrows=[('h1', 'g2', GREEN)], size=170)
board('s_mated', 'rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3', size=170)

# ---------------------------------------------------------------- 10 · UCI
board('u_startmoves', 'rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2', lastmove=('g1', 'f3'), size=170)
board('u_kiwicastled', 'r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R4RK1 b kq - 1 1', lastmove=('e1', 'g1'), size=170)
board('u_promo', '4k3/1P6/8/8/8/8/8/4K3 w - - 0 1', arrows=[('b7', 'b8', GREEN)], size=170)
board('u_promoN', '1N2k3/8/8/8/8/8/8/4K3 b - - 0 1', lastmove=('b7', 'b8'), size=170)
board('u_time', 'r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10', size=170)
print('boards written to', OUT)
