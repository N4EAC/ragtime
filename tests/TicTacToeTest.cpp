// The bench's tic-tac-toe (tests/TicTacToe.h): the bytes, who has won, and
// the bot's moves.
#include <cstdint>
#include <random>
#include <vector>

#include "Check.h"
#include "TicTacToe.h"

namespace
{

void testBytes()
{
    tictactoe::Message m;
    m.what = tictactoe::MOVES;
    m.game = 0x1234;
    m.cells = {4, 0, 8};
    std::vector<uint8_t> bytes = tictactoe::encode(m);
    CHECK_EQ(bytes.size(), (size_t)6);
    CHECK_EQ((int)bytes[0], 2);
    CHECK_EQ((int)bytes[1], 0x12);
    CHECK_EQ((int)bytes[2], 0x34);
    tictactoe::Message back;
    CHECK(tictactoe::decode(bytes, back));
    CHECK_EQ((int)back.what, (int)tictactoe::MOVES);
    CHECK_EQ((int)back.game, 0x1234);
    CHECK(back.cells == m.cells);

    tictactoe::Message invite;
    invite.game = 7;
    CHECK(tictactoe::decode(tictactoe::encode(invite), back));
    CHECK_EQ((int)back.what, (int)tictactoe::INVITE);
    CHECK(back.cells.empty());

    // Out of shape: too short, an unknown kind, a cell twice or off the
    // board, an invitation with cells, moves with none.
    CHECK(!tictactoe::decode({2, 0}, back));
    CHECK(!tictactoe::decode({9, 0, 1}, back));
    CHECK(!tictactoe::decode({2, 0, 1, 4, 4}, back));
    CHECK(!tictactoe::decode({2, 0, 1, 9}, back));
    CHECK(!tictactoe::decode({1, 0, 1, 4}, back));
    CHECK(!tictactoe::decode({2, 0, 1}, back));
}

void testOutcome()
{
    CHECK_EQ(tictactoe::outcome({}), 0);
    // X: 0 1 2 across the top; O: 3 4.
    CHECK_EQ(tictactoe::outcome({0, 3, 1, 4, 2}), 1);
    // O down the middle column.
    CHECK_EQ(tictactoe::outcome({0, 1, 2, 4, 3, 7}), 2);
    // A full board with no line.
    CHECK_EQ(tictactoe::outcome({0, 1, 2, 4, 3, 5, 7, 6, 8}), 3);
}

void testMoves()
{
    std::mt19937 random(1);
    int wins = 0, blocks = 0, centres = 0;
    for (int i = 0; i < 200; i++)
    {
        // X has 0 and 1 and moves: 2 wins.
        if (tictactoe::choose({0, 3, 1, 4}, random) == 2) wins++;
        // O to move with X on 0 and 1: 2 blocks.
        if (tictactoe::choose({0, 4, 1}, random) == 2) blocks++;
        if (tictactoe::choose({}, random) == 4) centres++;
        // Never a cell already played.
        std::vector<uint8_t> cells = {4, 0, 8, 2};
        int c = tictactoe::choose(cells, random);
        CHECK(c >= 0 && c < 9 && c != 4 && c != 0 && c != 8 && c != 2);
    }
    // Three moves in four think; one is any free cell.
    CHECK(wins > 130);
    CHECK(blocks > 130);
    CHECK(centres > 130);
    CHECK_EQ(tictactoe::choose({0, 1, 2, 4, 3, 5, 7, 6, 8}, random), -1);
}

} // namespace

int main()
{
    testBytes();
    testOutcome();
    testMoves();
    return ragtime_test::finish();
}
