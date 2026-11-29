// Tic-tac-toe as the example plugin plays it (app 4, docs/PLUGINS.md,
// "The example: tic-tac-toe"), for the bench's bot and its test. The
// plugin itself is Python (plugins/python/tictactoe); this is the same
// game in the same bytes.
//
// Each App record's data is one message:
//   1 game-hi game-lo                 an invitation; the invited plays X
//   2 game-hi game-lo cell...         every cell played so far, in order
//   3 game-hi game-lo                 no thanks, or I resign
// Cells are 0 to 8, row by row from the top left. A move carries the whole
// game, so a lost one is mended by the next; a player who hears the other
// repeat a move it already answered sends its answer again.
#ifndef RAGTIME_TESTS_TIC_TAC_TOE_H
#define RAGTIME_TESTS_TIC_TAC_TOE_H

#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace tictactoe
{

constexpr uint16_t APP = 4;

enum What : uint8_t
{
    INVITE = 1,
    MOVES = 2,
    QUIT = 3,
};

struct Message
{
    uint8_t what = INVITE;
    uint16_t game = 0;
    std::vector<uint8_t> cells;
};

inline std::vector<uint8_t> encode(const Message& m)
{
    std::vector<uint8_t> out{m.what, (uint8_t)(m.game >> 8), (uint8_t)(m.game & 0xFF)};
    if (m.what == MOVES) out.insert(out.end(), m.cells.begin(), m.cells.end());
    return out;
}

// False for anything that isn't a well-formed message: an unknown kind,
// a cell off the board or played twice.
inline bool decode(const std::vector<uint8_t>& data, Message& m)
{
    if (data.size() < 3 || data[0] < INVITE || data[0] > QUIT) return false;
    m.what = data[0];
    m.game = (uint16_t)((data[1] << 8) | data[2]);
    m.cells.assign(data.begin() + 3, data.end());
    if (m.what != MOVES && !m.cells.empty()) return false;
    if (m.cells.size() > 9) return false;
    bool used[9] = {};
    for (uint8_t c : m.cells)
    {
        if (c > 8 || used[c]) return false;
        used[c] = true;
    }
    return m.what != MOVES || !m.cells.empty();
}

// The marks on the board: 0 free, 1 X, 2 O. X plays the first move, the
// third, and so on.
inline void board(const std::vector<uint8_t>& cells, int out[9])
{
    for (int i = 0; i < 9; i++) out[i] = 0;
    for (size_t i = 0; i < cells.size(); i++) out[cells[i]] = i % 2 == 0 ? 1 : 2;
}

// Whose line it is, 1 or 2, or 0.
inline int line(const int b[9])
{
    static const int LINES[8][3] = {{0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6},
                                    {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};
    for (const auto& l : LINES)
    {
        if (b[l[0]] != 0 && b[l[0]] == b[l[1]] && b[l[1]] == b[l[2]]) return b[l[0]];
    }
    return 0;
}

// 0 while it goes on, 1 X has won, 2 O has won, 3 a draw.
inline int outcome(const std::vector<uint8_t>& cells)
{
    int b[9];
    board(cells, b);
    if (int who = line(b)) return who;
    return cells.size() == 9 ? 3 : 0;
}

// The bot's move: a win, else a block, else the centre, a corner, any
// cell; one move in four is any free cell, so it can lose. -1 on a full
// board.
inline int choose(const std::vector<uint8_t>& cells, std::mt19937& random)
{
    int b[9];
    board(cells, b);
    std::vector<int> free;
    for (int c = 0; c < 9; c++)
        if (b[c] == 0) free.push_back(c);
    if (free.empty()) return -1;
    auto pick = [&](const std::vector<int>& from) {
        return from[std::uniform_int_distribution<size_t>(0, from.size() - 1)(random)];
    };
    if (std::uniform_int_distribution<int>(0, 3)(random) == 0) return pick(free);
    const int me = cells.size() % 2 == 0 ? 1 : 2;
    for (int want : {me, 3 - me})
    {
        for (int c : free)
        {
            b[c] = want;
            bool made = line(b) == want;
            b[c] = 0;
            if (made) return c;
        }
    }
    if (b[4] == 0) return 4;
    std::vector<int> corners;
    for (int c : {0, 2, 6, 8})
        if (b[c] == 0) corners.push_back(c);
    return corners.empty() ? pick(free) : pick(corners);
}

inline std::string cellName(int c)
{
    static const char* NAMES[9] = {"top left",    "top middle", "top right",    "middle left", "the centre",
                                   "middle right", "bottom left", "bottom middle", "bottom right"};
    return c >= 0 && c < 9 ? NAMES[c] : "?";
}

} // namespace tictactoe

#endif
