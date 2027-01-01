#ifndef THLTM_PROTOCOL_H
#define THLTM_PROTOCOL_H

/*
 * protocol.h - Nguồn chuẩn duy nhất (Single Source of Truth) của giao thức BKPvP Arena
 *
 * ┌─────────────────────────────────────────────────────────────────────────┐
 * │  Server C dùng trực tiếp file này.                                      │
 * │  Client Java CHÉP TAY sang net/Protocol.java và net/PacketCodec.java:   │
 * │  sửa file này thì phải sửa cả 2 file Java (không có kiểm tra tự động).  │
 * └─────────────────────────────────────────────────────────────────────────┘
 *
 *   ┌──────────────┐                                        ┌──────────────┐
 *   │              │══ TCP 5500 ═══ tin cậy, đúng thứ tự ═══│              │
 *   │    CLIENT    │   đăng nhập, sảnh, phòng, chat,        │    SERVER    │
 *   │  Java Swing  │   bắt đầu / kết thúc trận, Elo         │  C / Linux   │
 *   │              │                                        │ (trọng tài)  │
 *   │              │── UDP 5501 ─── nhanh, có thể mất ──────│              │
 *   │              │   phím bấm 60Hz  ──▶                   │              │
 *   │              │                  ◀──  snapshot 60Hz    │              │
 *   └──────────────┘                                        └──────────────┘
 *
 * Thứ tự byte: mọi số nhiều byte đi trên dây đều là BIG-ENDIAN (network byte order).
 *   Ví dụ uint32 0x01020304 đi trên dây là:  01 02 03 04
 *   Phía C    : htons/htonl khi gửi, ntohs/ntohl khi nhận.
 *   Phía Java : ByteBuffer.order(ByteOrder.BIG_ENDIAN).
 *
 * Mục lục:  [1] Hằng số mạng   [2] Hằng số gameplay   [3] Mã trạng thái
 *           [4] Opcode         [5] Cấu trúc gói tin   + kiểm tra kích thước
 *
 * Không có hàm: file chỉ gồm hằng số và cấu trúc gói tin (xem mục lục ở trên).
 */

#include <stdint.h>

/* ============================================================
 * 1. HẰNG SỐ MẠNG & GIAO THỨC
 * ============================================================ */

#define TCP_PORT_DEFAULT        5500
#define UDP_PORT_DEFAULT        5501

#define TCP_MAGIC               0xAAu
#define UDP_MAGIC               0x55u

#define TCP_HEADER_LEN          8u
#define UDP_HEADER_LEN          8u

#define MAX_TCP_PAYLOAD         65536u
#define MAX_UDP_PACKET          512u

#define MAX_USERNAME_LEN        32u    /* Username hợp lệ: 3..20 ký tự [A-Za-z0-9_] */
#define MIN_USERNAME_CHARS      3u
#define MAX_USERNAME_CHARS      20u
#define PASSWORD_HASH_LEN       64u    /* SHA-256 hex chữ thường (không kèm '\0') */
#define PASSWORD_HASH_BUF       65u    /* Thêm 1 byte '\0' để tiện thao tác chuỗi C */
#define MAX_ROOM_NAME_LEN       32u    /* Tên phòng hợp lệ: 3..31 byte UTF-8 */
#define MIN_ROOM_NAME_CHARS     3u
#define ROOM_READY_PAYLOAD_LEN  1u     /* OP_TCP_ROOM_READY_REQ: 1 byte (0=Huỷ, 1=Ready) */
#define MAX_CHAT_MSG_LEN        256u
#define LOBBY_CHAT_HISTORY_MAX  30u    /* Ring Buffer trong RAM lưu tối đa 30 tin chat sảnh */

/* Mã biểu cảm nhanh trong trận (OP_UDP_EMOTE / fighter_state_t.emote_id) */
#define EMOTE_NONE              0u
#define EMOTE_YAY               1u     /* "(YAY!)" */
#define EMOTE_AW                2u     /* "(AW...)" */
#define EMOTE_THANKS            3u     /* "(THANKS~)" */
#define EMOTE_HAHAHA            4u     /* "(HAHAHA)" */

#define MAX_ONLINE_USERS           64u
#define MAX_ROOMS                  20u
#define MAX_PLAYERS_PER_ROOM       2u
#define MAX_SPECTATORS_PER_BATTLE  4u
#define SLOT_SPECTATOR             0xFFu
#define SPECTATOR_TOKEN_BIT        0x80000000u
#define MAX_LEADERBOARD_ITEMS      10u

#define TICK_RATE_HZ            60u
#define TICK_INTERVAL_MS        16u    /* Giá trị làm tròn; server tính nhịp theo 1s / TICK_RATE_HZ */
#define UDP_TIMEOUT_MS          3000u  /* Im lặng UDP > 3s -> Disconnect */

/* Server chấp nhận OP_UDP_HEARTBEAT; client hiện chưa gửi (INPUT 60Hz đã giữ kết nối). */
#define HEARTBEAT_INTERVAL_MS      500u

/* LAN UDP Broadcast Discovery (B2) */
#define DISCOVERY_PORT_DEFAULT     5502u
#define DISCOVERY_VERSION          1u
#define DISCOVERY_SERVER_NAME_LEN  36u
#define DISCOVERY_FLAG_TLS         (1u << 0)

/* ============================================================
 * 2. HẰNG SỐ GAMEPLAY (khớp với BKPvP Arena)
 * ============================================================ */

/*
 * Toạ độ: gốc (0,0) ở góc trên trái, x sang phải, y xuống dưới.
 *
 *   (0,0)                    1280 px = 20 cột
 *     ┌─────────────────────────────────────────┐
 *     │ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ │
 *     │ ■                                     ■ │ 768 px
 *     │ ■  P1 ▶                       ◀ P2    ■ │ = 12 hàng
 *     │ ■  cột 2, hàng 6     cột 17, hàng 6   ■ │
 *     │ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ ■ │
 *     └─────────────────────────────────────────┘
 *
 * (pos_x, pos_y) của đấu sĩ là góc trên trái ô 64x64; vùng va chạm thật
 * chỉ là hình 16x16 nằm lệch (24,24) bên trong:
 *
 *     pos ┌────────────────┐
 *         │                │   SOLID_AREA_X/Y = 24
 *         │     ┌────┐     │   SOLID_AREA_W/H = 16
 *         │     │ ▓▓ │     │
 *         │     └────┘     │
 *         └────────────────┘ 64x64
 */
#define ARENA_COLS              20
#define ARENA_ROWS              12
#define TILE_SIZE               64
#define ARENA_WIDTH_PX          (ARENA_COLS * TILE_SIZE)  /* 1280 */
#define ARENA_HEIGHT_PX         (ARENA_ROWS * TILE_SIZE)  /* 768  */

#define SOLID_AREA_X            24
#define SOLID_AREA_Y            24
#define SOLID_AREA_W            16
#define SOLID_AREA_H            16

#define FIGHTER_MAX_HP          80
#define FIGHTER_SPEED           5      /* px / tick ở 60Hz */
#define P1_SPAWN_COL            2
#define P1_SPAWN_ROW            6
#define P2_SPAWN_COL            17
#define P2_SPAWN_ROW            6

/*
 * Vũ khí và kỹ năng (server tính; MODE_DOUBLE_DAMAGE nhân đôi sát thương)
 *
 *   ┌───────────┬────────┬──────────┬────────────┬──────────────────────────┐
 *   │ Đòn       │ Damage │ Tốc độ   │ Thời gian  │ Ghi chú                  │
 *   ├───────────┼────────┼──────────┼────────────┼──────────────────────────┤
 *   │ Kiếm  (J) │    4   │    -     │ 25 tick    │ 5 tick đầu chỉ vung      │
 *   │ Fireball F│    6   │ 5 px/tick│ 50 tick    │ tầm bay ~250 px          │
 *   │ Plasma  I │   12   │ 7 px/tick│ 75 tick    │ tầm bay ~525 px          │
 *   └───────────┴────────┴──────────┴────────────┴──────────────────────────┘
 *   F và I dùng chung hồi chiêu 40 tick. 60 tick = 1 giây.
 */
#define SWORD_DAMAGE            4
#define SWORD_ATTACK_AREA_W     30
#define SWORD_ATTACK_AREA_H     30
#define ATTACK_WINDUP_TICKS     5
#define ATTACK_HIT_END_TICKS    25

#define FIREBALL_DAMAGE         6
#define FIREBALL_SPEED          5
#define FIREBALL_LIFE_TICKS     50
#define FIREBALL_RANGE          1

#define PLASMA_DAMAGE           12
#define PLASMA_SPEED            7
#define PLASMA_LIFE_TICKS       75
#define PLASMA_RANGE            1

#define SKILL_COOLDOWN_TICKS    40
#define MAX_PROJECTILES         4      /* 2 slot cho P1 + 2 slot cho P2 */

/* Bản đồ và chế độ chơi (STT 9) */
#define MAP_ARENA_CLASSIC       0      /* arena.txt: sân phẳng, tường + cột */
#define MAP_VOLCANO_LAVA        1      /* volcano.txt: có ô dung nham (tile id = 4) */
#define TILE_LAVA_ID            4
#define LAVA_BURN_DAMAGE        2      /* Trừ 2 HP mỗi 30 tick = 4 HP / giây */
#define LAVA_BURN_INTERVAL      30

#define MODE_STANDARD           0x00u  /* Đấu đến khi 1 bên HP = 0 */
#define MODE_SUDDEN_DEATH       0x01u  /* Giới hạn 99 giây, hết giờ ai nhiều HP hơn thắng */
#define MODE_DOUBLE_DAMAGE      0x02u  /* Nhân đôi sát thương mọi đòn đánh */
#define SUDDEN_DEATH_SEC        99u

/* Hướng quay nhân vật (nhìn từ trên, 4 hướng) */
#define DIR_UP                  0u
#define DIR_DOWN                1u
#define DIR_LEFT                2u
#define DIR_RIGHT               3u

/*
 * Bitmask phím trong 1 byte (khớp 1-1 với FighterControls.java)
 *
 *     bit:    7       6         5        4        3       2      1      0
 *          ┌───────┬─────────┬─────────┬────────┬───────┬──────┬──────┬──────┐
 *          │ BLOCK │ SKILL_I │ SKILL_F │ ATTACK │ RIGHT │ LEFT │ DOWN │  UP  │
 *          └───────┴─────────┴─────────┴────────┴───────┴──────┴──────┴──────┘
 *     ví dụ 0x18 = 0001 1000 = vừa chém (ATTACK) vừa đi phải (RIGHT)
 */
#define BTN_UP                  (1u << 0)  /* W / Up */
#define BTN_DOWN                (1u << 1)  /* S / Down */
#define BTN_LEFT                (1u << 2)  /* A / Left */
#define BTN_RIGHT               (1u << 3)  /* D / Right */
#define BTN_ATTACK              (1u << 4)  /* J / L (chém kiếm) */
#define BTN_SKILL_F             (1u << 5)  /* F / . (Fireball) */
#define BTN_SKILL_I             (1u << 6)  /* I / , (Plasma) */
#define BTN_BLOCK               (1u << 7)  /* K / / (đỡ đòn) */

/*
 * Cờ trạng thái đấu sĩ (fighter_state_t.state_flags)
 *
 *     bit:      4          3         2            1          0
 *          ┌─────────┬─────────┬──────────┬───────────┬─────────┐
 *          │ BURNING │  DYING  │ BLOCKING │ ATTACKING │  ALIVE  │
 *          └─────────┴─────────┴──────────┴───────────┴─────────┘
 */
#define FSTATE_ALIVE            (1u << 0)
#define FSTATE_ATTACKING        (1u << 1)
#define FSTATE_BLOCKING         (1u << 2)
#define FSTATE_DYING            (1u << 3)
#define FSTATE_BURNING          (1u << 4)  /* Đang đứng trên ô dung nham (map Volcano) */

/* Loại đạn (projectile_state_t.proj_type) */
#define PROJ_NONE               0u
#define PROJ_FIREBALL           1u
#define PROJ_PLASMA             2u

/*
 * Trạng thái phòng
 *
 *               người thứ 2 vào                 cả 2 Ready
 *    ┌─────────┐ ─────────────▶ ┌──────┐ ─────────────────▶ ┌───────────┐
 *    │ WAITING │                │ FULL │                    │ IN_BATTLE │
 *    └─────────┘ ◀───────────── └──────┘ ◀───────────────── └───────────┘
 *               1 người rời                 trận kết thúc (giữ phòng để rematch)
 */
#define ROOM_WAITING            0u
#define ROOM_FULL               1u
#define ROOM_IN_BATTLE          2u

/* Lý do kết thúc trận đấu */
#define END_REASON_KO           0u
#define END_REASON_TIMEOUT      1u
#define END_REASON_SURRENDER    2u
#define END_REASON_DISCONNECT   3u

/* Điểm Elo mặc định */
#define ELO_DEFAULT             1000
#define ELO_K_FACTOR            32
#define ELO_WIN_FALLBACK        25
#define ELO_LOSS_FALLBACK       20

/* ============================================================
 * 3. MÃ TRẠNG THÁI (tcp_header_t.status)
 * ============================================================ */

#define STATUS_OK               0u
#define STATUS_ERR_INVALID      1u   /* Sai cú pháp / tham số không hợp lệ */
#define STATUS_ERR_EXISTS       2u   /* Username hoặc tên phòng đã tồn tại */
#define STATUS_ERR_AUTH         3u   /* Sai username hoặc mật khẩu */
#define STATUS_ERR_ALREADY_ON   4u   /* Tài khoản đang đăng nhập ở máy khác */
#define STATUS_ERR_UNAUTHORIZED 5u   /* Chưa đăng nhập */
#define STATUS_ERR_ROOM_FULL    6u   /* Phòng đã đủ 2 người hoặc server đủ 20 phòng */
#define STATUS_ERR_NOT_FOUND    7u   /* Không tìm thấy phòng / tài khoản */
#define STATUS_ERR_BAD_STATE    8u   /* Thao tác sai trạng thái (vd Ready ngoài phòng) */
#define STATUS_ERR_INTERNAL     9u   /* Lỗi nội bộ server / DB */
#define STATUS_ERR_RATE_LIMIT   10u  /* Vượt giới hạn tần suất gửi (Rate Limiting - B3) */
#define STATUS_ERR_SPEC_FULL    11u  /* Trận đã đủ 4 khán giả (Spectator - B1) */
#define STATUS_ERR_NO_RECON     12u  /* Không tìm thấy trận tạm dừng hoặc token không khớp (B6) */

#define DEFAULT_RECONNECT_GRACE_SEC 0u /* Mặc định 0 (tương thích ngược E2E); bật qua --reconnect-grace-sec */

/* Hệ thống Replay trận đấu qua TCP chunked transfer (B7) */
#define REPLAY_CHUNK_MAX        16384u
#define MAX_REPLAY_LIST_ITEMS   10u
#define MAX_REPLAY_FRAMES       18000u /* 5 phút x 60Hz */

/* ============================================================
 * 4. DANH MUC OPCODE
 * ============================================================ */

/*
 * Luồng bản tin của một trận (C = client, S = server)
 *
 *    C ── TCP REGISTER_REQ / LOGIN_REQ ─────────▶ S
 *    C ◀───────────── REGISTER_RESP / LOGIN_RESP ── S   (+ 30 tin chat sảnh)
 *    C ── ROOM_LIST / ROOM_CREATE / ROOM_JOIN ──▶ S
 *    C ◀──────────────────────────── ROOM_UPDATE ── S
 *    C ── ROOM_READY_REQ (cả 2 người) ──────────▶ S
 *    C ◀───────────────── GAME_START (kèm token) ── S
 *    C ══ UDP HANDSHAKE ════════════════════════▶ S
 *    C ◀══════════════════════════ HANDSHAKE_ACK ══ S
 *    C ══ INPUT / EMOTE / PING (60Hz) ══════════▶ S
 *    C ◀════════════════════ SNAPSHOT / PONG ══════ S
 *    C ◀───────────── GAME_OVER + ELO_UPDATE ──── S   (TCP)
 */
typedef enum {
    /* TCP: Đăng nhập và phiên (0x01..0x0F) */
    OP_TCP_REGISTER_REQ     = 0x01,
    OP_TCP_REGISTER_RESP    = 0x02,
    OP_TCP_LOGIN_REQ        = 0x03,
    OP_TCP_LOGIN_RESP       = 0x04,
    OP_TCP_LOGOUT_REQ       = 0x05,
    OP_TCP_LOGOUT_RESP      = 0x06,
    OP_TCP_PING             = 0x0E,
    OP_TCP_PONG             = 0x0F,

    /* TCP: Sảnh và phòng (0x10..0x1F) */
    OP_TCP_ROOM_LIST_REQ    = 0x10,
    OP_TCP_ROOM_LIST_RESP   = 0x11,
    OP_TCP_ROOM_CREATE_REQ  = 0x12,
    OP_TCP_ROOM_CREATE_RESP = 0x13,
    OP_TCP_ROOM_JOIN_REQ    = 0x14,
    OP_TCP_ROOM_JOIN_RESP   = 0x15,
    OP_TCP_ROOM_LEAVE_REQ   = 0x16,
    OP_TCP_ROOM_UPDATE      = 0x17,
    OP_TCP_ROOM_READY_REQ       = 0x18,
    OP_TCP_GAME_START           = 0x19,
    OP_TCP_SPECTATE_REQ         = 0x1A,
    OP_TCP_SPECTATE_RESP        = 0x1B,
    OP_TCP_SPECTATE_LEAVE_REQ   = 0x1C,

    /* TCP: Hàng đợi ghép trận theo Elo (B5: 0x20..0x24) */
    OP_TCP_QUEUE_JOIN_REQ       = 0x20,
    OP_TCP_QUEUE_JOIN_RESP      = 0x21,
    OP_TCP_QUEUE_LEAVE_REQ      = 0x22,
    OP_TCP_QUEUE_LEAVE_RESP     = 0x23,
    OP_TCP_MATCH_FOUND          = 0x24,

    /* TCP: Nối lại trận đấu khi mất kết nối (B6: 0x26..0x29) */
    OP_TCP_RECONNECT_REQ        = 0x26,
    OP_TCP_RECONNECT_RESP       = 0x27,
    OP_TCP_MATCH_PAUSED         = 0x28,
    OP_TCP_MATCH_RESUMED        = 0x29,

    /* TCP: Hệ thống Replay trận đấu (B7: 0x2A..0x2E) */
    OP_TCP_REPLAY_LIST_REQ      = 0x2A,
    OP_TCP_REPLAY_LIST_RESP     = 0x2B,
    OP_TCP_REPLAY_DOWNLOAD_REQ  = 0x2C,
    OP_TCP_REPLAY_META          = 0x2D,
    OP_TCP_REPLAY_CHUNK         = 0x2E,

    /* TCP: Kết thúc trận, Elo, xếp hạng, chat (0x30..0x3F) */
    OP_TCP_SURRENDER_REQ    = 0x30,
    OP_TCP_GAME_OVER        = 0x31,
    OP_TCP_ELO_UPDATE       = 0x32,
    OP_TCP_LEADERBOARD_REQ  = 0x33,
    OP_TCP_LEADERBOARD_RESP = 0x34,
    OP_TCP_CHAT_MSG         = 0x35,

    /* UDP: Chiến đấu thời gian thực và đo đạc (0x40..0x5F) */
    OP_UDP_HANDSHAKE        = 0x40,
    OP_UDP_HANDSHAKE_ACK    = 0x41,
    OP_UDP_INPUT            = 0x42,
    OP_UDP_SNAPSHOT         = 0x43,
    OP_UDP_HEARTBEAT        = 0x44,
    OP_UDP_EMOTE            = 0x45,
    OP_UDP_PING             = 0x46,
    OP_UDP_PONG             = 0x47
} proto_opcode_t;

/* ============================================================
 * 5. CAU TRUC HEADER & PAYLOAD (PACKED, BIG-ENDIAN)
 * ============================================================ */

#define PROTO_STATIC_ASSERT(cond, name) \
    typedef char proto_assert_##name[(cond) ? 1 : -1]

/*
 * pack(1): các struct dưới đây không chèn byte đệm, nên nằm trong RAM y hệt trên dây.
 * Gửi/nhận bằng memcpy; chỉ cần đổi thứ tự byte cho các trường nhiều byte.
 */
#pragma pack(push, 1)

/*
 * Khung TCP = header 8 byte + payload
 *
 *    byte:   0        1         2        3      4 .. 7           8 ...
 *         ┌───────┬────────┬────────┬──────┬───────────────┬────────────────┐
 *         │ magic │ opcode │ status │ seq  │ length (BE32) │ payload        │
 *         │ 0xAA  │        │        │      │ 0 .. 65536    │ (length byte)  │
 *         └───────┴────────┴────────┴──────┴───────────────┴────────────────┘
 */
typedef struct {
    uint8_t  magic;       /* TCP_MAGIC (0xAA) */
    uint8_t  opcode;      /* OP_TCP_* */
    uint8_t  status;      /* STATUS_* */
    uint8_t  seq;         /* Bộ đếm gói TCP */
    uint32_t length;      /* Độ dài payload (htonl/ntohl) */
} tcp_header_t;

/*
 * Gói UDP = header 8 byte + payload (cả gói tối đa 512 byte)
 *
 *    byte:   0        1        2 .. 3       4 .. 7            8 ...
 *         ┌───────┬────────┬────────────┬───────────────┬────────────────┐
 *         │ magic │ opcode │ seq (BE16) │ session_token │ payload        │
 *         │ 0x55  │        │ lọc gói cũ │ (BE32) = ai?  │                │
 *         └───────┴────────┴────────────┴───────────────┴────────────────┘
 *   UDP không có kết nối, nên session_token cho server biết gói thuộc trận nào,
 *   người chơi nào.
 */
typedef struct {
    uint8_t  magic;          /* UDP_MAGIC (0x55) */
    uint8_t  opcode;         /* OP_UDP_* */
    uint16_t seq;            /* Số thứ tự gói (htons/ntohs), lọc gói trễ */
    uint32_t session_token;  /* Token riêng của người chơi (htonl/ntohl), xác định trận + slot */
} udp_header_t;

/* ---------- Payload TCP ---------- */

/* C→S  REGISTER_REQ, LOGIN_REQ : 96 byte = username(32) | SHA-256 hex(64) */
typedef struct {
    char username[MAX_USERNAME_LEN];      /* đệm NUL */
    char password_hash[PASSWORD_HASH_LEN];/* 64 ký tự SHA-256 hex chữ thường */
} tcp_auth_req_t;

/* S→C  LOGIN_RESP : 48 byte = user_id(4) | elo(4) | wins(4) | losses(4) | username(32) */
typedef struct {
    uint32_t user_id;
    int32_t  elo;
    uint32_t wins;
    uint32_t losses;
    char     username[MAX_USERNAME_LEN];
} tcp_login_resp_t;

/* C→S  ROOM_CREATE_REQ : 36 byte = room_name(32) | map_id(1) | mode_flags(1) | reserved(2) */
typedef struct {
    char    room_name[MAX_ROOM_NAME_LEN]; /* 3..31 byte, đệm NUL */
    uint8_t map_id;                       /* MAP_ARENA_CLASSIC / MAP_VOLCANO_LAVA */
    uint8_t mode_flags;                   /* MODE_STANDARD | MODE_SUDDEN_DEATH | MODE_DOUBLE_DAMAGE */
    uint8_t reserved[2];
} tcp_room_create_req_t;

/* C→S  ROOM_JOIN_REQ, S→C ROOM_CREATE_RESP : 4 byte */
typedef struct {
    uint32_t room_id;
} tcp_room_id_t;

/* S→C  ROOM_LIST_RESP : count(2 byte BE) rồi count x 40 byte mỗi phòng */
typedef struct {
    uint32_t room_id;
    char     room_name[MAX_ROOM_NAME_LEN];
    uint8_t  player_count;                /* 1 hoặc 2 */
    uint8_t  status;                      /* ROOM_WAITING / ROOM_FULL / ROOM_IN_BATTLE */
    uint8_t  map_id;
    uint8_t  mode_flags;
} tcp_room_info_t;

/*
 * S→C  ROOM_UPDATE : 120 byte, gửi cho cả phòng mỗi khi phòng đổi
 *
 *    room_id 4 | room_name 32 | map 1 | mode 1 | p1_ready 1 | p2_ready 1
 *    p1_user_id 4 | p2_user_id 4 | p1_elo 4 | p2_elo 4 | p1_name 32 | p2_name 32
 */
typedef struct {
    uint32_t room_id;
    char     room_name[MAX_ROOM_NAME_LEN];
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint8_t  p1_ready;
    uint8_t  p2_ready;
    uint32_t p1_user_id;
    uint32_t p2_user_id;                  /* 0 nếu chưa có P2 */
    int32_t  p1_elo;
    int32_t  p2_elo;
    char     p1_name[MAX_USERNAME_LEN];
    char     p2_name[MAX_USERNAME_LEN];
} tcp_room_update_t;

/* S→C  GAME_START : 16 byte, mỗi người nhận token và slot của riêng mình */
typedef struct {
    uint32_t session_token;               /* Riêng từng người chơi; dùng cho mọi gói UDP */
    uint32_t room_id;
    uint16_t udp_port;                    /* 5501 (htons/ntohs) */
    uint8_t  your_slot;                   /* 0 = P1 (trái), 1 = P2 (phải) */
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint8_t  countdown_sec;               /* Mặc định 3 giây */
    uint8_t  reserved[2];
} tcp_game_start_t;

/* S→C  GAME_OVER : 8 byte */
typedef struct {
    uint32_t winner_user_id;              /* 0 nếu hoà */
    uint8_t  reason;                      /* END_REASON_* */
    uint8_t  p1_hp;
    uint8_t  p2_hp;
    uint8_t  reserved;
} tcp_game_over_t;

/* S→C  ELO_UPDATE : 12 byte, gửi ngay sau GAME_OVER */
typedef struct {
    int32_t old_elo;
    int32_t new_elo;
    int32_t delta;
} tcp_elo_update_t;

/* S→C  LEADERBOARD_RESP : count(2 byte BE) rồi tối đa 10 x 48 byte */
typedef struct {
    uint32_t user_id;
    int32_t  elo;
    uint32_t wins;
    uint32_t losses;
    char     username[MAX_USERNAME_LEN];
} tcp_leaderboard_entry_t;

/* C↔S  CHAT_MSG : luôn đúng 290 byte = sender(32) | msg_len(2) | text(256) */
typedef struct {
    char     sender[MAX_USERNAME_LEN];
    uint16_t msg_len;                     /* <= MAX_CHAT_MSG_LEN */
    char     text[MAX_CHAT_MSG_LEN];
} tcp_chat_msg_t;

/* ---------- Payload UDP ---------- */

/*
 * C→S  INPUT : 8 byte payload (16 byte cả header), gửi mỗi tick
 *
 *    ┌──────────────────┬─────────┬──────────┬──────────┐
 *    │ client_frame (4) │ buttons │ emote_id │ reserved │
 *    │                  │  (1)    │   (1)    │   (2)    │
 *    └──────────────────┴─────────┴──────────┴──────────┘
 */
typedef struct {
    uint32_t client_frame;   /* Khung hình phía client */
    uint8_t  buttons;        /* Bitmask BTN_* */
    uint8_t  emote_id;       /* 0 = không, >0 = mã biểu cảm nhanh */
    uint16_t reserved;
} player_input_pkt_t;

/* 1 đấu sĩ trong snapshot : 12 byte */
typedef struct {
    int16_t pos_x;           /* Toạ độ thế giới X (px: 0..1280) */
    int16_t pos_y;           /* Toạ độ thế giới Y (px: 0..768) */
    uint8_t hp;              /* 0..80 */
    uint8_t direction;       /* DIR_UP..DIR_RIGHT */
    uint8_t state_flags;     /* Bitmask FSTATE_* */
    uint8_t sprite_num;      /* Khung đi bộ 1..3 */
    uint8_t attack_counter;  /* Bộ đếm khung chém 0..25 */
    uint8_t skill_cooldown;  /* 0..40 */
    uint8_t emote_id;        /* Biểu cảm hiển thị trên đầu nhân vật (0 = tắt) */
    uint8_t reserved;
} fighter_state_t;

/* 1 viên đạn trong snapshot : 8 byte */
typedef struct {
    uint8_t active;          /* 0 = không hoạt động, 1 = đang bay */
    uint8_t owner;           /* 0 = P1, 1 = P2 */
    uint8_t proj_type;       /* PROJ_NONE / PROJ_FIREBALL / PROJ_PLASMA */
    uint8_t direction;       /* DIR_UP..DIR_RIGHT */
    int16_t pos_x;
    int16_t pos_y;
} projectile_state_t;

/*
 * S→C  SNAPSHOT : 64 byte payload (72 byte cả header), 60 lần mỗi giây
 *
 *    0           4             6     7      8            20           32
 *    ┌───────────┬─────────────┬─────┬──────┬────────────┬────────────┬──────────────┐
 *    │server_tick│remaining_sec│ map │ mode │ P1 (12 B)  │ P2 (12 B)  │ 4 đạn x 8 B  │
 *    └───────────┴─────────────┴─────┴──────┴────────────┴────────────┴──────────────┘
 *    Slot đạn cố định:  [0] P1 Fireball  [1] P1 Plasma  [2] P2 Fireball  [3] P2 Plasma
 */
typedef struct {
    uint32_t           server_tick;
    uint16_t           remaining_sec;     /* 99..0 cho Sudden Death, 0 nếu Standard */
    uint8_t            map_id;
    uint8_t            mode_flags;
    fighter_state_t    p1;
    fighter_state_t    p2;
    projectile_state_t projs[MAX_PROJECTILES];
} world_snapshot_pkt_t;

/* C→S  EMOTE : 1 byte */
typedef struct {
    uint8_t emote_id;
} udp_emote_pkt_t;

/*
 * PING C→S, PONG S→C : 8 byte. Server trả nguyên timestamp, nên
 *    RTT = giờ hiện tại của client - client_send_ms
 */
typedef struct {
    uint64_t client_send_ms; /* Mốc thời gian đơn điệu phía client (big-endian) */
} udp_ping_pkt_t;

/* C -> Broadcast 255.255.255.255:5502 (8 byte) */
typedef struct {
    char     magic[4];       /* "BKPV" */
    uint16_t version;        /* DISCOVERY_VERSION (BE16) */
    uint16_t reserved;
} lan_discover_req_t;

/* S -> C Unicast (48 byte) */
typedef struct {
    char     magic[4];       /* "BKPR" */
    uint16_t tcp_port;       /* BE16 */
    uint16_t udp_port;       /* BE16 */
    uint8_t  online_count;
    uint8_t  room_count;
    uint8_t  flags;          /* DISCOVERY_FLAG_* */
    uint8_t  reserved;
    char     server_name[DISCOVERY_SERVER_NAME_LEN];
} lan_discover_resp_t;

/* C -> S  QUEUE_JOIN_REQ : 4 byte (map_pref=0/1 hoặc 0xFF=bất kỳ) */
typedef struct {
    uint8_t map_pref;
    uint8_t mode_flags;
    uint8_t reserved[2];
} tcp_queue_join_req_t;

/* S -> C  MATCH_FOUND : 36 byte */
typedef struct {
    uint32_t room_id;
    char     opponent_name[MAX_USERNAME_LEN];
} tcp_match_found_t;

/* C -> S  RECONNECT_REQ : 4 byte (gửi lại session_token cũ từ GAME_START) */
typedef struct {
    uint32_t session_token;
} tcp_reconnect_req_t;

/* S -> C  MATCH_PAUSED : 4 byte */
typedef struct {
    uint8_t slot;
    uint8_t grace_sec;
    uint8_t reserved[2];
} tcp_match_paused_t;

/* S -> C  MATCH_RESUMED : 4 byte */
typedef struct {
    uint8_t countdown_sec;
    uint8_t reserved[3];
} tcp_match_resumed_t;

/* C -> S  REPLAY_DOWNLOAD_REQ : 4 byte */
typedef struct {
    uint32_t match_id;
} tcp_replay_req_t;

/* S -> C  REPLAY_LIST_RESP : count(2B BE) + count x 16 byte */
typedef struct {
    uint32_t match_id;
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint8_t  reserved[2];
    uint32_t frame_count;
    uint32_t total_bytes;
} tcp_replay_info_t;

/* S -> C  REPLAY_META : 12 byte */
typedef struct {
    uint32_t match_id;
    uint32_t total_bytes;
    uint32_t total_chunks;
} tcp_replay_meta_t;

/* S -> C  REPLAY_CHUNK header : 8 byte + data_len byte (<= REPLAY_CHUNK_MAX) */
typedef struct {
    uint32_t chunk_idx;
    uint32_t data_len;
} tcp_replay_chunk_hdr_t;

#pragma pack(pop)

/*
 * Chốt chặn lúc biên dịch: lệch kích thước 1 byte là build lỗi ngay.
 * (mảng typedef kích thước -1 khi điều kiện sai)
 */
PROTO_STATIC_ASSERT(sizeof(tcp_header_t) == 8,         tcp_header_8);
PROTO_STATIC_ASSERT(sizeof(udp_header_t) == 8,         udp_header_8);
PROTO_STATIC_ASSERT(sizeof(tcp_auth_req_t) == 96,      tcp_auth_req_96);
PROTO_STATIC_ASSERT(sizeof(tcp_login_resp_t) == 48,    tcp_login_resp_48);
PROTO_STATIC_ASSERT(sizeof(tcp_room_create_req_t) == 36, tcp_room_create_36);
PROTO_STATIC_ASSERT(sizeof(tcp_room_info_t) == 40,     tcp_room_info_40);
PROTO_STATIC_ASSERT(sizeof(tcp_room_update_t) == 120,  tcp_room_update_120);
PROTO_STATIC_ASSERT(sizeof(tcp_game_start_t) == 16,    tcp_game_start_16);
PROTO_STATIC_ASSERT(sizeof(tcp_game_over_t) == 8,      tcp_game_over_8);
PROTO_STATIC_ASSERT(sizeof(tcp_elo_update_t) == 12,    tcp_elo_update_12);
PROTO_STATIC_ASSERT(sizeof(tcp_leaderboard_entry_t) == 48, tcp_lb_entry_48);
PROTO_STATIC_ASSERT(sizeof(tcp_chat_msg_t) == 290,     tcp_chat_msg_290);
PROTO_STATIC_ASSERT(sizeof(player_input_pkt_t) == 8,   input_pkt_8);
PROTO_STATIC_ASSERT(sizeof(fighter_state_t) == 12,     fighter_state_12);
PROTO_STATIC_ASSERT(sizeof(projectile_state_t) == 8,   proj_state_8);
PROTO_STATIC_ASSERT(sizeof(world_snapshot_pkt_t) == 64, snapshot_pkt_64);
PROTO_STATIC_ASSERT(sizeof(udp_emote_pkt_t) == 1,      udp_emote_1);
PROTO_STATIC_ASSERT(sizeof(udp_ping_pkt_t) == 8,       udp_ping_8);
PROTO_STATIC_ASSERT(sizeof(lan_discover_req_t) == 8,   lan_disc_req_8);
PROTO_STATIC_ASSERT(sizeof(lan_discover_resp_t) == 48, lan_disc_resp_48);
PROTO_STATIC_ASSERT(sizeof(tcp_queue_join_req_t) == 4, tcp_queue_join_4);
PROTO_STATIC_ASSERT(sizeof(tcp_match_found_t) == 36,   tcp_match_found_36);
PROTO_STATIC_ASSERT(sizeof(tcp_reconnect_req_t) == 4,  tcp_recon_req_4);
PROTO_STATIC_ASSERT(sizeof(tcp_match_paused_t) == 4,   tcp_match_paused_4);
PROTO_STATIC_ASSERT(sizeof(tcp_match_resumed_t) == 4,  tcp_match_resumed_4);
PROTO_STATIC_ASSERT(sizeof(tcp_replay_req_t) == 4,      tcp_replay_req_4);
PROTO_STATIC_ASSERT(sizeof(tcp_replay_info_t) == 16,    tcp_replay_info_16);
PROTO_STATIC_ASSERT(sizeof(tcp_replay_meta_t) == 12,    tcp_replay_meta_12);
PROTO_STATIC_ASSERT(sizeof(tcp_replay_chunk_hdr_t) == 8, tcp_replay_chdr_8);

#endif /* THLTM_PROTOCOL_H */
