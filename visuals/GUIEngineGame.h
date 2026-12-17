#define OLC_PGE_APPLICATION
#include <filesystem>
#include "GUIEngine.h"
#include "../move_generation/General.h"
#include "../moving/General.h"
#include "../engines/General.h"
#include "../engines/TranspositionTable.h" // added: control TT from GUI
#include <future>
#include <chrono>

// Helper: convert 0..63 square index to algebraic coordinate (a1..h8)
inline std::string SquareToAlgebraic(uint8_t sq) {
    if (sq < 0 || sq >= 64) return std::string("-");
    int file = sq % 8;
    int rank = sq / 8; // 0 = rank 1
    std::string s;
    s.push_back(char('a' + file));
    s.push_back(char('1' + rank));
    return s;
}

#define MAX_GAMES 50
int game_index = 0;

// Square size in pixels — configurable at compile time
#ifndef SQUARE_SIZE
#define SQUARE_SIZE 123
#endif

// Outline thickness in pixels for the move-circle (drawn as multiple concentric circles)
#ifndef MOVE_OUTLINE_THICKNESS
#define MOVE_OUTLINE_THICKNESS 10
#endif

const int boardOffsetX = 0; // Or (ScreenWidth() - 8 * SQUARE_SIZE) / 2 for centering
const int boardOffsetY = 0; // Or (ScreenHeight() - 8 * SQUARE_SIZE) / 2 for centering

class Example : public olc::PixelGameEngine {
public:
    GameState gameState;
    std::unordered_map<char, std::unique_ptr<olc::Sprite>> pieceSprites;
    int selectedSquare = -1;
    // Persistent score counters across games
    int scoreWhite = 0;
    int scoreBlack = 0;
    int scoreDraws = 0;
    // Flag to ensure we record the score only once when a game ends
    bool scoreRecorded = false;
    // Engine configuration (choose engine and params here)
    // These are the variables you asked to be editable at the top of the file
    // Change these to switch which engine controls each side and its settings.
    static inline EngineType WHITE_ENGINE = EngineType::MinimaxIterative;
    static inline int WHITE_ENGINE_DEPTH = 15;
    static inline int WHITE_ENGINE_TIME_MS = 1000;
    static inline int WHITE_MC_ITERATIONS = 200;
    static inline bool WHITE_USE_OPENING_BOOK = true;
    static inline bool WHITE_USE_TRANSPOSITION_TABLE = false;

    static inline EngineType BLACK_ENGINE = EngineType::MinimaxIterative;
    static inline int BLACK_ENGINE_DEPTH = 15;        // depth for plain minimax or maxDepth for iterative
    static inline int BLACK_ENGINE_TIME_MS = 1000;  // time limit for iterative deepening (ms)
    static inline int BLACK_MC_ITERATIONS = 200;    // used if MonteCarlo is selected
    static inline bool BLACK_USE_OPENING_BOOK = true;
    static inline bool BLACK_USE_TRANSPOSITION_TABLE = true;

    // Pawn promotion state
    bool promotionPending = false;
    int promoFrom = -1;
    int promoTo = -1;
    bool promoIsWhite = false;

    // The engine thinks on a background thread so the window stays responsive
    std::future<std::pair<int,int>> engineFuture;
    bool engineThinking = false;
    // Search depth of each side's last engine move (0 = none yet, -1 = opening book)
    int lastDepthWhite = 0, lastDepthBlack = 0;

    bool SideToMoveIsHuman() const {
        return (gameState.whiteToMove ? WHITE_ENGINE : BLACK_ENGINE) == EngineType::Human;
    }

    // Stop a running engine search (its move is thrown away)
    void StopEngine() {
        if (engineThinking) {
            g_stopRequested = true;
            engineFuture.wait();
            engineThinking = false;
            g_stopRequested = false;
        }
    }

    ~Example() { StopEngine(); }

    Example() {
        sAppName = "ChessFish5";
    }

    bool OnUserCreate() override {
    // Set up default starting position (use ResetBoard so we can reuse it)
    ResetBoard();


        // Load piece images once (SVG filenames)
        struct PieceFile {
            char symbol;
            const char* filename;
        };
        const PieceFile pieceFiles[] = {
            {'P', "pawn-w.png"},
            {'N', "knight-w.png"},
            {'B', "bishop-w.png"},
            {'R', "rook-w.png"},
            {'Q', "queen-w.png"},
            {'K', "king-w.png"},
            {'p', "pawn-b.png"},
            {'n', "knight-b.png"},
            {'b', "bishop-b.png"},
            {'r', "rook-b.png"},
            {'q', "queen-b.png"},
            {'k', "king-b.png"}
        };
        // Find the pieces folder: the source tree path baked in by CMake first,
        // then paths relative to the current working directory.
        std::string piecesDir = "../assets/pieces/";
        {
            const char* candidates[] = {
#ifdef CHESSFISH_ASSETS_DIR
                CHESSFISH_ASSETS_DIR "/pieces/",
#endif
                "assets/pieces/",
                "../assets/pieces/",
                "../../assets/pieces/",
                "../../../assets/pieces/"
            };
            for (const char* dir : candidates) {
                if (std::filesystem::exists(std::string(dir) + "pawn-w.png")) { piecesDir = dir; break; }
            }
        }
        for (const auto& pf : pieceFiles) {
            std::string filename = piecesDir;
            filename += pf.filename;
            pieceSprites[pf.symbol] = std::make_unique<olc::Sprite>(filename);
        }
        return true;
    }

    void ResetBoard() {
        StopEngine(); // a search for the old game must not touch the new one
        lastDepthWhite = lastDepthBlack = 0;
        gameState.bitboards.whitePawns   = 0x000000000000FF00ULL;
        gameState.bitboards.whiteRooks   = 0x0000000000000081ULL;
        gameState.bitboards.whiteKnights = 0x0000000000000042ULL;
        gameState.bitboards.whiteBishops = 0x0000000000000024ULL;
        gameState.bitboards.whiteQueens  = 0x0000000000000008ULL;
        gameState.bitboards.whiteKing    = 0x0000000000000010ULL;
        gameState.bitboards.blackPawns   = 0x00FF000000000000ULL;
        gameState.bitboards.blackRooks   = 0x8100000000000000ULL;
        gameState.bitboards.blackKnights = 0x4200000000000000ULL;
        gameState.bitboards.blackBishops = 0x2400000000000000ULL;
        gameState.bitboards.blackQueens  = 0x0800000000000000ULL;
        gameState.bitboards.blackKing    = 0x1000000000000000ULL;
        gameState.whiteToMove = true;
        gameState.castlingRights = 0b1111; // KQkq
        gameState.enPassantSquare = 0;
        gameState.halfmoveClock = 0;
        gameState.fullmoveNumber = 1;
        gameState.zobristHash = 0;
        gameState.positionHistory.clear(); // new game: forget the previous game's positions
        selectedSquare = -1;
    // Keep score counters but mark that we haven't recorded the new game's outcome yet
    scoreRecorded = false;

    // Clear transposition table when starting/resetting a game so entries don't leak across games
    ClearTranspositionTable();
    }

    bool OnUserUpdate(float fElapsedTime) override {
    // Check endgame state at the start of the frame
    EndGameResult eg = GetEndGameResult(gameState);
    bool gameOver = (eg != EndGameResult::Ongoing);

    // If the game just ended and we haven't recorded score yet, update counters once
    if (gameOver && !scoreRecorded) {
        switch (eg) {
            case EndGameResult::WhiteCheckmated: ++scoreBlack; break;
            case EndGameResult::BlackCheckmated: ++scoreWhite; break;
            case EndGameResult::Stalemate: ++scoreDraws; break;
            case EndGameResult::FiftyMoveRule: ++scoreDraws; break;
            case EndGameResult::InsufficientMaterial: ++scoreDraws; break;
            case EndGameResult::ThreefoldRepetition: ++scoreDraws; break;
            default: break;
        }
        scoreRecorded = true;
        if (!(WHITE_ENGINE == EngineType::Human || BLACK_ENGINE == EngineType::Human) && MAX_GAMES > (game_index + 1)){
            ResetBoard();
            game_index += 1;
        }
    }

        // Handle promotion selection clicks first
        if (promotionPending && GetMouse(0).bPressed) {
            int mx = GetMouseX();
            int my = GetMouseY();
            int boardW = 8 * SQUARE_SIZE;
            int uiX = boardOffsetX + boardW + 12;
            int choicesX = uiX;
            int choicesY = boardOffsetY + 300; // below status area
            int choiceW = 120, choiceH = 120;
            for (int i = 0; i < 4; ++i) {
                int cx = choicesX;
                int cy = choicesY + i * (choiceH + 8);
                if (mx >= cx && mx <= cx + choiceW && my >= cy && my <= cy + choiceH) {
                    // Map selection to piece
                    char sel;
                    if (promoIsWhite) {
                        const char opts[4] = {'Q','R','B','N'};
                        sel = opts[i];
                    } else {
                        const char opts[4] = {'q','r','b','n'};
                        sel = opts[i];
                    }
                    // First perform the move (so MovePiece handles en-passant, clocks, etc.)
                    MovePiece(gameState, promoFrom, promoTo);
                    // Replace pawn with selected piece at promoTo
                    uint64_t toMask = (1ULL << promoTo);
                    auto &bb = gameState.bitboards;
                    if (promoIsWhite) {
                        bb.whitePawns &= ~toMask;
                        // clear any existing white piece at to (shouldn't be needed, but safe)
                        bb.whiteKnights &= ~toMask; bb.whiteBishops &= ~toMask; bb.whiteRooks &= ~toMask; bb.whiteQueens &= ~toMask;
                        switch (sel) {
                            case 'Q': bb.whiteQueens |= toMask; break;
                            case 'R': bb.whiteRooks |= toMask; break;
                            case 'B': bb.whiteBishops |= toMask; break;
                            case 'N': bb.whiteKnights |= toMask; break;
                        }
                    } else {
                        bb.blackPawns &= ~toMask;
                        bb.blackKnights &= ~toMask; bb.blackBishops &= ~toMask; bb.blackRooks &= ~toMask; bb.blackQueens &= ~toMask;
                        switch (sel) {
                            case 'q': bb.blackQueens |= toMask; break;
                            case 'r': bb.blackRooks |= toMask; break;
                            case 'b': bb.blackBishops |= toMask; break;
                            case 'n': bb.blackKnights |= toMask; break;
                        }
                    }
                    promotionPending = false;
                    promoFrom = promoTo = -1;
                    return true;
                }
            }
            // If we reached here and promotion is still pending, consume the click so it doesn't trigger other actions
            return true;
        }

    // Handle mouse click: select square, or if a piece is selected and you click a legal destination, move it
    // Only allow selection/moves when the game is not over. Reset button remains active below.
    if (!gameOver && SideToMoveIsHuman() && GetMouse(0).bPressed) {
            int mx = GetMouseX();
            int my = GetMouseY();
            int fx = (mx - boardOffsetX) / SQUARE_SIZE;
            int ry = (my - boardOffsetY) / SQUARE_SIZE;
            if (fx >= 0 && fx < 8 && ry >= 0 && ry < 8) {
                // Convert screen row (ry, 0 at top) to board rank (0 at bottom)
                int boardRank = 7 - ry;
                uint8_t sq = boardRank * 8 + fx;

                // Compute occupancy for both sides
                uint64_t whiteOcc = 0ULL;
                whiteOcc |= gameState.bitboards.whitePawns;
                whiteOcc |= gameState.bitboards.whiteKnights;
                whiteOcc |= gameState.bitboards.whiteBishops;
                whiteOcc |= gameState.bitboards.whiteRooks;
                whiteOcc |= gameState.bitboards.whiteQueens;
                whiteOcc |= gameState.bitboards.whiteKing;

                uint64_t blackOcc = 0ULL;
                blackOcc |= gameState.bitboards.blackPawns;
                blackOcc |= gameState.bitboards.blackKnights;
                blackOcc |= gameState.bitboards.blackBishops;
                blackOcc |= gameState.bitboards.blackRooks;
                blackOcc |= gameState.bitboards.blackQueens;
                blackOcc |= gameState.bitboards.blackKing;

                // Ensure any existing selection belongs to the side to move; otherwise clear it
                if (selectedSquare >= 0) {
                    if (gameState.whiteToMove) {
                        if (!(whiteOcc & (1ULL << selectedSquare))) selectedSquare = -1;
                    } else {
                        if (!(blackOcc & (1ULL << selectedSquare))) selectedSquare = -1;
                    }
                }

                // If clicking the already-selected square, deselect it.
                if (sq == selectedSquare) {
                    selectedSquare = -1;
                } else if (selectedSquare >= 0) {
                    // If we have a selection, check if this click is a legal destination
                    uint64_t moves = GenerateMovesForSquare(static_cast<const GameState&>(gameState), selectedSquare);
                    if ((moves >> sq) & 1ULL) {
                        // Only allow move if the selected piece belongs to the side to move
                        bool selectedIsWhite = (whiteOcc & (1ULL << selectedSquare));
                        if ((gameState.whiteToMove && selectedIsWhite) || (!gameState.whiteToMove && !selectedIsWhite)) {
                            // detect pawn promotion (white promotes when reaching rank 7, black at rank 0)
                            bool isPawn = selectedIsWhite ? (gameState.bitboards.whitePawns & (1ULL << selectedSquare)) : (gameState.bitboards.blackPawns & (1ULL << selectedSquare));
                            int destRank = sq / 8;
                            if (isPawn && ((selectedIsWhite && destRank == 7) || (!selectedIsWhite && destRank == 0))) {
                                // queue promotion and wait for user selection
                                promotionPending = true;
                                promoFrom = selectedSquare;
                                promoTo = sq;
                                promoIsWhite = selectedIsWhite;
                            } else {
                                MovePiece(gameState, selectedSquare, sq);
                            }
                        }
                        selectedSquare = -1;
                    } else {
                        // Clicking another piece: only allow selecting pieces of the side to move
                        if (gameState.whiteToMove && (whiteOcc & (1ULL << sq))) selectedSquare = sq;
                        else if (!gameState.whiteToMove && (blackOcc & (1ULL << sq))) selectedSquare = sq;
                        else selectedSquare = -1;
                    }
                } else {
                    // No selection: only allow selecting pieces that belong to the side to move
                    if (gameState.whiteToMove && (whiteOcc & (1ULL << sq))) selectedSquare = sq;
                    else if (!gameState.whiteToMove && (blackOcc & (1ULL << sq))) selectedSquare = sq;
                    else selectedSquare = -1;
                }
            }
        }

    // Handle reset button click (click on side UI area to the right of the board)
        if (GetMouse(0).bPressed) {
            int mx = GetMouseX();
            int my = GetMouseY();
            int boardW = 8 * SQUARE_SIZE;
            int boardH = 8 * SQUARE_SIZE;
            int uiX = boardOffsetX + boardW + 12; // small gap to the right of board
            int uiY = boardOffsetY; // align to top of board
            int btnW = 180; // enlarged button
            int btnH = 60;  // enlarged button
            if (mx >= uiX && mx <= uiX + btnW && my >= uiY && my <= uiY + btnH) {
                ResetBoard();
            }
        }
        // If the side to move is an engine: start it on a background thread, and play its move
        // once it's ready (skip while waiting for a promotion choice or when the game is over).
        if (!promotionPending && !gameOver && !SideToMoveIsHuman()) {
            if (!engineThinking) {
                bool white = gameState.whiteToMove;
                EngineType engine = white ? WHITE_ENGINE : BLACK_ENGINE;
                int depth = white ? WHITE_ENGINE_DEPTH : BLACK_ENGINE_DEPTH;
                int timeMs = white ? WHITE_ENGINE_TIME_MS : BLACK_ENGINE_TIME_MS;
                int mcIterations = white ? WHITE_MC_ITERATIONS : BLACK_MC_ITERATIONS;
                bool useBook = white ? WHITE_USE_OPENING_BOOK : BLACK_USE_OPENING_BOOK;
                bool useTT = white ? WHITE_USE_TRANSPOSITION_TABLE : BLACK_USE_TRANSPOSITION_TABLE;
                GameState snapshot = gameState; // the engine works on its own copy
                engineFuture = std::async(std::launch::async, [=]() mutable {
                    UseTranspositionTable(useTT);
                    auto mv = RunEngine(engine, snapshot, depth, timeMs, useBook, mcIterations);
                    UseTranspositionTable(false);
                    return mv;
                });
                engineThinking = true;
            } else if (engineFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                auto mv = engineFuture.get();
                engineThinking = false;
                int d = g_lastMoveFromBook ? -1 : g_lastCompletedDepth.load();
                if (gameState.whiteToMove) lastDepthWhite = d; else lastDepthBlack = d;
                // MovePiece handles promotions itself (piece encoded in mv.second)
                if (mv.first >= 0 && mv.second >= 0) MovePiece(gameState, mv.first, mv.second);
            }
        }

        DrawChessBoard(gameState);
        return true;
    }

    void DrawChessBoard(const GameState& state) {
    // Precompute occupancy for quick checks
    uint64_t occAll = 0ULL;
    occAll |= state.bitboards.whitePawns;
    occAll |= state.bitboards.whiteKnights;
    occAll |= state.bitboards.whiteBishops;
    occAll |= state.bitboards.whiteRooks;
    occAll |= state.bitboards.whiteQueens;
    occAll |= state.bitboards.whiteKing;
    occAll |= state.bitboards.blackPawns;
    occAll |= state.bitboards.blackKnights;
    occAll |= state.bitboards.blackBishops;
    occAll |= state.bitboards.blackRooks;
    occAll |= state.bitboards.blackQueens;
    occAll |= state.bitboards.blackKing;

    // Draw squares
        // Draw board with rank 0 at the bottom (white on bottom)
        for (int screenRow = 0; screenRow < 8; ++screenRow) {
            int rank = 7 - screenRow; // internal rank (0 is bottom)
            for (int file = 0; file < 8; ++file) {
                bool isLight = (rank + file) % 2 == 0;
                olc::Pixel color = isLight ? olc::Pixel(240, 217, 181) : olc::Pixel(181, 136, 99);
                uint8_t sq = rank * 8 + file;
                if (sq == selectedSquare) {
                    color = olc::Pixel(100, 200, 140); // highlight color
                }
                FillRect(boardOffsetX + file * SQUARE_SIZE, boardOffsetY + screenRow * SQUARE_SIZE, SQUARE_SIZE, SQUARE_SIZE, color);
            }
        }

        // If a square is selected, compute its moves and draw markers on destination squares
        // Draw markers now (before pieces) so outline annulus doesn't overlap piece rendering.
        if (selectedSquare >= 0) {
            uint64_t moves = GenerateMovesForSquare(state, selectedSquare);
            if (moves) {
                olc::Pixel lightColor = olc::Pixel(240, 217, 181);
                olc::Pixel darkColor  = olc::Pixel(181, 136, 99);
                olc::Pixel markerColor = olc::Pixel(128,128,128);
                for (int dsq = 0; dsq < 64; ++dsq) {
                    if (!(moves & (1ULL << dsq))) continue;
                        int drank = dsq / 8; // internal rank
                        int dfile = dsq % 8;
                        int screenRow = 7 - drank; // convert so rank 0 is bottom
                        int centerX = boardOffsetX + dfile * SQUARE_SIZE + (SQUARE_SIZE / 2);
                        int centerY = boardOffsetY + screenRow * SQUARE_SIZE + (SQUARE_SIZE / 2);

                    int outerR = (SQUARE_SIZE / 2) - 1; // to square edge
                    int innerR = outerR - MOVE_OUTLINE_THICKNESS + 1;
                    if (innerR < 0) innerR = 0;

                    if (occAll & (1ULL << dsq)) {
                        // Fill outer circle with marker color then cut out center with square color
                        FillCircle(centerX, centerY, outerR, markerColor);
                        olc::Pixel base = ((drank + dfile) % 2 == 0) ? lightColor : darkColor;
                        if (innerR > 0) FillCircle(centerX, centerY, innerR, base);
                    } else {
                        int dotSize = SQUARE_SIZE / 4;
                        if (dotSize < 2) dotSize = 2;
                        int radius = dotSize / 2;
                        if (radius < 1) radius = 1;
                        FillCircle(centerX, centerY, radius, markerColor);
                    }
                }
            }
        }
        // Helper lambda to draw pieces from a bitboard
        auto drawBitboard = [this](uint64_t bitboard, char piece) {
            for (uint8_t sq = 0; sq < 64; ++sq) {
                if (bitboard & (1ULL << sq)) {
                    int rank = sq / 8; // internal rank (0 bottom)
                    int file = sq % 8;
                    int screenRow = 7 - rank;
                    DrawPiece(file, screenRow, piece);
                }
            }
        };
        // Draw all pieces
        drawBitboard(state.bitboards.whitePawns,   'P');
        drawBitboard(state.bitboards.whiteKnights, 'N');
        drawBitboard(state.bitboards.whiteBishops, 'B');
        drawBitboard(state.bitboards.whiteRooks,   'R');
        drawBitboard(state.bitboards.whiteQueens,  'Q');
        drawBitboard(state.bitboards.whiteKing,    'K');
        drawBitboard(state.bitboards.blackPawns,   'p');
        drawBitboard(state.bitboards.blackKnights, 'n');
        drawBitboard(state.bitboards.blackBishops, 'b');
        drawBitboard(state.bitboards.blackRooks,   'r');
        drawBitboard(state.bitboards.blackQueens,  'q');
        drawBitboard(state.bitboards.blackKing,    'k');

    // ...markers drawn earlier before pieces...

    // Draw UI to the right of the board: Reset button, turn, castling rights, en-passant
    int boardW = 8 * SQUARE_SIZE;
    int boardH = 8 * SQUARE_SIZE;
    int uiX = boardOffsetX + boardW + 12; // 12px gap to the right
    int uiY = boardOffsetY; // align to top of board

    // Clear UI area to avoid overlapping text from previous frames
    int btnW = 200; int btnH = 60; // enlarged button
    int uiAreaW = 340; // width of UI column
    int uiAreaH = boardH; // full height of board area
    FillRect(uiX-12, uiY, uiAreaW, uiAreaH, olc::Pixel(24, 24, 24));

    // Button
    FillRect(uiX, uiY, btnW, btnH, olc::Pixel(80, 80, 80));
    DrawRect(uiX, uiY, btnW, btnH, olc::WHITE);
    DrawString(uiX + 16, uiY + 12, "Reset Board", olc::WHITE, 2);

    // Larger status text below the button
    int textX = uiX;
    int textY = uiY + btnH + 12;
    std::string turn = state.whiteToMove ? "White to move" : "Black to move";
    DrawString(textX, textY, turn, olc::WHITE, 2);
    if (engineThinking) DrawString(textX, textY + 66, "Thinking...", olc::Pixel(160,200,255), 2);

    // Endgame result (if any)
    EndGameResult eg = GetEndGameResult(state);
    if (eg != EndGameResult::Ongoing) {
        std::string res;
        switch (eg) {
            case EndGameResult::WhiteCheckmated: res = "White is checkmated"; break;
            case EndGameResult::BlackCheckmated: res = "Black is checkmated"; break;
            case EndGameResult::Stalemate: res = "Stalemate"; break;
            case EndGameResult::FiftyMoveRule: res = "Draw: 50 moves"; break;
            case EndGameResult::InsufficientMaterial: res = "Draw: insufficient material"; break;
            case EndGameResult::ThreefoldRepetition: res = "Draw: 3fold rep"; break;
            default: res = "Game over"; break;
        }
        DrawString(textX, textY + 88, res, olc::Pixel(220,180,40), 2);
    }

    // Draw running score (persistent across games until program exit)
    std::string score = "Score W-B-D: " + std::to_string(scoreWhite) + "-" + std::to_string(scoreBlack) + "-" + std::to_string(scoreDraws);
    DrawString(textX, textY + 120, score, olc::WHITE, 2);

    // Search depth per side: the last move's depth, or the live depth while that side thinks
    auto depthLine = [&](bool white) -> std::string {
        std::string name = white ? "White" : "Black";
        EngineType eng = white ? WHITE_ENGINE : BLACK_ENGINE;
        if (eng == EngineType::Human) return name + ": human";
        if (eng == EngineType::Random || eng == EngineType::MonteCarlo) return name + ": no depth";
        if (engineThinking && state.whiteToMove == white)
            return name + " depth: " + std::to_string(g_lastCompletedDepth.load()) + "..";
        int d = white ? lastDepthWhite : lastDepthBlack;
        if (d < 0) return name + ": book move";
        if (d == 0) return name + " depth: -";
        return name + " depth: " + std::to_string(d);
    };
    DrawString(textX, textY + 152, depthLine(true), olc::Pixel(200,200,200), 2);
    DrawString(textX, textY + 174, depthLine(false), olc::Pixel(200,200,200), 2);

    // Castling rights
    auto rights = state.castlingRights;
    std::string cr = "Castling: ";
    if (rights & 1) cr += "K"; else cr += "-";
    cr += '/';
    if (rights & 2) cr += "Q"; else cr += "-";
    cr += '/';
    if (rights & 4) cr += "k"; else cr += "-";
    cr += '/';
    if (rights & 8) cr += "q"; else cr += "-";
    DrawString(textX, textY + 22, cr, olc::WHITE, 2);

    // En-passant square
    std::string ep = "En-passant: ";
    if (state.enPassantSquare != 0) {
        uint8_t sq = state.enPassantSquare - 1; // stored as 1-based
        int file = sq % 8;
        int rank = sq / 8;
        char filec = 'a' + file;
        char rankc = '1' + rank;
        ep += std::string(1, filec) + std::string(1, rankc);
    } else ep += "-";
    DrawString(textX, textY + 44, ep, olc::WHITE, 2);

    // If a promotion is pending, draw choice buttons in the UI column
    if (promotionPending) {
        int choicesX = uiX;
        int choicesY = boardOffsetY + 200; // matches click handling
        int choiceW = 120, choiceH = 120;
        DrawString(choicesX, choicesY - 60, "Promote to:", olc::WHITE, 2);
        for (int i = 0; i < 4; ++i) {
            int cx = choicesX;
            int cy = choicesY + i * (choiceH + 8);
            FillRect(cx, cy, choiceW, choiceH, olc::Pixel(100, 100, 100));
            DrawRect(cx, cy, choiceW, choiceH, olc::WHITE);
            char pieceChar;
            if (promoIsWhite) {
                const char opts[4] = {'Q','R','B','N'};
                pieceChar = opts[i];
            } else {
                const char opts[4] = {'q','r','b','n'};
                pieceChar = opts[i];
            }
            if (pieceSprites.count(pieceChar)) {
                olc::Sprite* spr = pieceSprites[pieceChar].get();
                int sw = spr->width;
                int sh = spr->height;
                int drawX = cx + (choiceW - sw) / 2;
                int drawY = cy + (choiceH - sh) / 2;
                if (drawX < cx) drawX = cx;
                if (drawY < cy) drawY = cy;
                SetPixelMode(olc::Pixel::ALPHA);
                DrawSprite(drawX, drawY, spr, 1);
                SetPixelMode(olc::Pixel::NORMAL);
            } else {
                // fallback: draw letter
                std::string s(1, (char)toupper(pieceChar));
                DrawString(cx + 8, cy + 8, s, olc::WHITE, 2);
            }
        }
    }
    }

    void DrawPiece(int file, int screenRow, char piece) {
        if (pieceSprites.count(piece)) {
            // Use DrawSprite with alpha blending
            SetPixelMode(olc::Pixel::ALPHA);
            DrawSprite(boardOffsetX + file * SQUARE_SIZE, boardOffsetY + screenRow * SQUARE_SIZE, pieceSprites[piece].get(), 1);
            SetPixelMode(olc::Pixel::NORMAL); // Reset to default after drawing
            return;
        }
        // Fallback: Draw piece letter in center of square
        std::string s(1, piece);
        DrawString(boardOffsetX + file * SQUARE_SIZE + 8, boardOffsetY + screenRow * SQUARE_SIZE + 8, s, olc::WHITE, 2);
    }
};