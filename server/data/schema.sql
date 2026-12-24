-- Schema co so du lieu SQLite cho BKPvP Arena Server (THLTM - Nhom 2)
-- Phuc vu: STT 3 (Dang ky), STT 4 (Dang nhap), STT 11 (Luu diem Elo & lich su), STT 12 (Leaderboard)

CREATE TABLE IF NOT EXISTS users (
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    username      TEXT    NOT NULL UNIQUE,
    password_hash TEXT    NOT NULL,            -- SHA-256 hex lowercase (64 ky tu)
    elo_rating    INTEGER NOT NULL DEFAULT 1000,
    wins          INTEGER NOT NULL DEFAULT 0,
    losses        INTEGER NOT NULL DEFAULT 0,
    created_at    INTEGER NOT NULL DEFAULT (strftime('%s', 'now'))
);

CREATE TABLE IF NOT EXISTS matches (
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    p1_id         INTEGER NOT NULL,
    p2_id         INTEGER NOT NULL,
    winner_id     INTEGER,                     -- NULL neu hoa
    p1_hp         INTEGER NOT NULL,
    p2_hp         INTEGER NOT NULL,
    map_id        INTEGER NOT NULL,            -- 0: Classic Arena, 1: Volcano Lava
    mode_flags    INTEGER NOT NULL,            -- Bitmask MODE_*
    end_reason    INTEGER NOT NULL,            -- 0: KO, 1: TIMEOUT, 2: SURRENDER, 3: DISCONNECT
    p1_elo_delta  INTEGER NOT NULL,
    p2_elo_delta  INTEGER NOT NULL,
    played_at     INTEGER NOT NULL DEFAULT (strftime('%s', 'now')),
    FOREIGN KEY (p1_id)     REFERENCES users(id),
    FOREIGN KEY (p2_id)     REFERENCES users(id),
    FOREIGN KEY (winner_id) REFERENCES users(id)
);

CREATE INDEX IF NOT EXISTS idx_users_elo ON users(elo_rating DESC, wins DESC);
CREATE INDEX IF NOT EXISTS idx_matches_played_at ON matches(played_at DESC);
