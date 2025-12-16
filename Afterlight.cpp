// Afterlight.cpp
// Minimal Pac-Man style copycat for terminal (POSIX). Compile with: g++ -std=c++11 Afterlight.cpp -o afterlight

#include <iostream>
#include <vector>
#include <string>
#include <cstdlib>
#include <ctime>
#include <unistd.h>
#include <termios.h>
#include <sys/select.h>

using namespace std;

struct TermGuard {
    termios oldt;
    TermGuard() {
        tcgetattr(STDIN_FILENO, &oldt);
        termios newt = oldt;
        newt.c_lflag &= ~(ICANON | ECHO);
        newt.c_cc[VMIN] = 0;
        newt.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &newt);
    }
    ~TermGuard() {
        tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    }
};

int kbhit() {
    timeval tv = {0, 0};
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    return select(STDIN_FILENO + 1, &fds, NULL, NULL, &tv) > 0;
}

int getch_noblock() {
    if (!kbhit()) return -1;
    char c;
    if (read(STDIN_FILENO, &c, 1) <= 0) return -1;
    return (int)c;
}

struct Entity { int r, c; bool alive; };

vector<string> level = {
    "####################",
    "#........##........#",
    "#.####.#.##.#.####.#",
    "#o#  #.#.##.#.#  #o#",
    "#.####.#.##.#.####.#",
    "#........P.........#",
    "####.#.######.#.####",
    "   #.#....##....#.# ",
    "####.#.######.#.####",
    "#........##........#",
    "#.####.#.##.#.####.#",
    "#o...#.#.##.#.#...o#",
    "####################"
};

int rows = level.size();
int cols = level[0].size();

void clear_screen() {
    // Move cursor to top-left and clear display
    cout << "\033[H\033[2J";
}

void draw(const vector<string>& m, const vector<Entity>& ghosts, const Entity& player, int score, int lives, int powerTicks) {
    clear_screen();
    vector<string> tmp = m;
    // place pellets/walls remain; overwrite with ghosts and player
    for (size_t i = 0; i < ghosts.size(); ++i) {
        if (ghosts[i].alive && ghosts[i].r >= 0 && ghosts[i].r < rows)
            tmp[ghosts[i].r][ghosts[i].c] = (powerTicks > 0 ? 'g' : 'G');
    }
    if (player.r >= 0 && player.r < rows)
        tmp[player.r][player.c] = 'P';
    for (auto &line : tmp) {
        cout << line << "\n";
    }
    cout << "Score: " << score << "   Lives: " << lives << (powerTicks>0 ? "   POWER!" : "") << "\n";
    cout << "Controls: WASD or arrow keys. 'q' to quit.\n";
    cout.flush();
}

bool walkable(char ch) {
    return ch != '#' && ch != ' ';
}

vector<pair<int,int>> neighbors(int r, int c) {
    return {{r-1,c},{r+1,c},{r,c-1},{r,c+1}};
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    srand(time(nullptr));
    TermGuard tg;

    // ensure consistent width by padding spaces to all rows
    for (auto &s : level) if ((int)s.size() < cols) s += string(cols - s.size(), ' ');

    Entity player{-1,-1,true};
    vector<Entity> ghosts;

    // find initial positions
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            char ch = level[r][c];
            if (ch == 'P') {
                player.r = r; player.c = c;
                level[r][c] = '.'; // replace with pellet so player stands on pellet initially
            } else if (ch == 'G') {
                ghosts.push_back({r,c,true});
                level[r][c] = '.';
            }
        }
    }

    if (player.r == -1) {
        // default spawn if none
        player = {5,10,true};
    }

    // spawn two simple ghosts
    ghosts.push_back({5,9,true});
    ghosts.push_back({5,11,true});

    int score = 0;
    int lives = 3;
    int powerTicks = 0;
    const int POWER_DURATION = 40;
    int tickDelayUs = 120000; // 120ms per tick

    bool running = true;
    while (running) {
        // input
        int ch = getch_noblock();
        int dr = 0, dc = 0;
        if (ch != -1) {
            if (ch == 'q' || ch == 'Q') break;
            // simple arrow key handling: arrow sequences start with 27
            if (ch == 27) {
                int ch2 = getch_noblock();
                if (ch2 == 91) {
                    int ch3 = getch_noblock();
                    if (ch3 == 'A') { dr = -1; dc = 0; } // up
                    else if (ch3 == 'B') { dr = 1; dc = 0; } // down
                    else if (ch3 == 'C') { dr = 0; dc = 1; } // right
                    else if (ch3 == 'D') { dr = 0; dc = -1; } // left
                }
            } else {
                char c = (char)ch;
                if (c == 'w' || c == 'W') { dr = -1; dc = 0; }
                else if (c == 's' || c == 'S') { dr = 1; dc = 0; }
                else if (c == 'a' || c == 'A') { dr = 0; dc = -1; }
                else if (c == 'd' || c == 'D') { dr = 0; dc = 1; }
            }
        }

        // attempt move player
        int nr = player.r + dr, nc = player.c + dc;
        if (dr != 0 || dc != 0) {
            if (nr >= 0 && nr < rows && nc >= 0 && nc < cols && walkable(level[nr][nc])) {
                player.r = nr; player.c = nc;
            }
        }

        // collect pellet or power
        char &cell = level[player.r][player.c];
        if (cell == '.') { score += 10; cell = ' '; }
        else if (cell == 'o') { score += 50; cell = ' '; powerTicks = POWER_DURATION; }

        // move ghosts
        for (auto &g : ghosts) {
            if (!g.alive) continue;
            // If power active, ghosts run away: choose neighbor maximizing Manhattan distance.
            vector<pair<int,int>> cand;
            for (auto p : neighbors(g.r, g.c)) {
                int rr = p.first, cc = p.second;
                if (rr >= 0 && rr < rows && cc >= 0 && cc < cols && walkable(level[rr][cc])) cand.push_back(p);
            }
            if (!cand.empty()) {
                pair<int,int> best = cand[rand() % cand.size()];
                if (powerTicks > 0) {
                    int bestDist = -1;
                    for (auto &p : cand) {
                        int d = abs(p.first - player.r) + abs(p.second - player.c);
                        if (d > bestDist) { bestDist = d; best = p; }
                        // add randomness
                        if (rand()%10==0) { best = cand[rand()%cand.size()]; break; }
                    }
                } else {
                    // try to move toward player with some randomness
                    int bestDist = 1e9;
                    for (auto &p : cand) {
                        int d = abs(p.first - player.r) + abs(p.second - player.c);
                        if (d < bestDist) { bestDist = d; best = p; }
                        if (rand()%6==0) { best = cand[rand()%cand.size()]; break; }
                    }
                }
                g.r = best.first; g.c = best.second;
            }
        }

        // check collisions
        for (auto &g : ghosts) {
            if (!g.alive) continue;
            if (g.r == player.r && g.c == player.c) {
                if (powerTicks > 0) {
                    // eat ghost
                    score += 200;
                    g.alive = false;
                } else {
                    lives--;
                    player.r = 5; player.c = 10; // respawn
                    // respawn ghosts to center
                    for (auto &gg : ghosts) { gg.r = 6; gg.c = 9; gg.alive = true; }
                    powerTicks = 0;
                    if (lives <= 0) {
                        running = false;
                    }
                    break;
                }
            }
        }

        // reduce power
        if (powerTicks > 0) {
            powerTicks--;
            if (powerTicks == 0) {
                // revive ghosts slowly
                for (auto &g : ghosts) g.alive = true;
            }
        }

        // simple win condition: no pellets left
        bool anyPellet = false;
        for (auto &line : level) for (char ch : line) if (ch == '.' || ch == 'o') anyPellet = true;
        draw(level, ghosts, player, score, lives, powerTicks);
        if (!anyPellet) {
            cout << "You win! Final score: " << score << "\n";
            break;
        }

        usleep(tickDelayUs);
    }

    cout << "Game over. Final score: " << score << "\n";
    return 0;
}