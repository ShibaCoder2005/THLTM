#ifndef THLTM_PROTOCOL_H
#define THLTM_PROTOCOL_H

/*
 * protocol.h - Single Source of Truth cho giao thuc mang BKPvP Arena (THLTM - Nhom 2)
 *
 * Kien truc: Dual-Channel Hybrid Authoritative Server
 *   - Kenh TCP (mac dinh cong 5500): Auth, Lobby, Room, Game Start/Over, Elo, Chat
 *   - Kenh UDP (mac dinh cong 5501): Handshake, Input 60Hz, Snapshot 60Hz, Emote, RTT Ping
 *
 * Quy uoc endianness:
 *   - Moi so nguyen nhieu byte tren day truyen (wire) deu theo BIG-ENDIAN (network byte order).
 *   - Phia C: dung htons/htonl khi gui, ntohs/ntohl khi nhan (va helper put64/get64 cho uint64_t).
 *   - Phia Java: dung ByteBuffer.order(ByteOrder.BIG_ENDIAN).
 *
 * Moi hang so gameplay duoc dong bo 100% voi ma nguon goc BKPvP Arena (client/src).
 */

#include <stdint.h>

/* ============================================================
 * 1. HANG SO MANG & GIAO THUC
 * ============================================================ */

#define TCP_PORT_DEFAULT        5500
#define UDP_PORT_DEFAULT        5501

#define TCP_MAGIC               0xAAu
#define UDP_MAGIC               0x55u

#define TCP_HEADER_LEN          8u
#define UDP_HEADER_LEN          8u

#define MAX_TCP_PAYLOAD         65536u
#define MAX_UDP_PACKET          512u

#define MAX_USERNAME_LEN        32u    /* Username hop le: 3..20 ky tu [A-Za-z0-9_] */
#define MIN_USERNAME_CHARS      3u
#define MAX_USERNAME_CHARS      20u
#define PASSWORD_HASH_LEN       64u    /* SHA-256 hex lowercase (khong kem '\0') */
#define PASSWORD_HASH_BUF       65u    /* Them 1 byte '\0' de tien thao tac C string */
#define MAX_ROOM_NAME_LEN       32u    /* Ten phong hop le: 3..31 byte UTF-8 */
#define MIN_ROOM_NAME_CHARS     3u
#define ROOM_READY_PAYLOAD_LEN  1u     /* OP_TCP_ROOM_READY_REQ: 1 byte (0=Huy, 1=Ready) */
#define MAX_CHAT_MSG_LEN        256u
#define LOBBY_CHAT_HISTORY_MAX  30u    /* Ring Buffer RAM luu toi da 30 tin chat Lobby */

/* Ma bieu cam nhanh trong tran (OP_UDP_EMOTE / fighter_state_t.emote_id) */
#define EMOTE_NONE              0u
#define EMOTE_YAY               1u     /* "(YAY!)" */
#define EMOTE_AW                2u     /* "(AW...)" */
#define EMOTE_THANKS            3u     /* "(THANKS~)" */
#define EMOTE_HAHAHA            4u     /* "(HAHAHA)" */

#define MAX_ONLINE_USERS        64u
#define MAX_ROOMS               20u
#define MAX_PLAYERS_PER_ROOM    2u
#define MAX_LEADERBOARD_ITEMS   10u

#define TICK_RATE_HZ            60u
#define TICK_INTERVAL_MS        16u    /* Gia tri lam tron; server tinh nhip theo 1s / TICK_RATE_HZ */
#define UDP_TIMEOUT_MS          3000u  /* Mat goi UDP > 3s -> Disconnect */
#define HEARTBEAT_INTERVAL_MS   500u   /* Client gui heartbeat neu dung yen */

/* ============================================================
 * 2. HANG SO GAMEPLAY (Khop 100% voi BKPvP Arena)
 * ============================================================ */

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
#define FIGHTER_SPEED           5      /* px / tick o 60Hz */
#define P1_SPAWN_COL            2
#define P1_SPAWN_ROW            6
#define P2_SPAWN_COL            17
#define P2_SPAWN_ROW            6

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

/* Map & che do choi (STT 9) */
#define MAP_ARENA_CLASSIC       0      /* arena.txt: san phang, tuong + cot */
#define MAP_VOLCANO_LAVA        1      /* volcano.txt: co tile dung nham (tile id = 4) */
#define TILE_LAVA_ID            4
#define LAVA_BURN_DAMAGE        2      /* Tru 2 HP moi 30 tick = 4 HP / giay */
#define LAVA_BURN_INTERVAL      30

#define MODE_STANDARD           0x00u  /* Dau den khi 1 ben HP = 0 */
#define MODE_SUDDEN_DEATH       0x01u  /* Gioi han 99 giay, het gio ai nhieu HP hon thang */
#define MODE_DOUBLE_DAMAGE      0x02u  /* Nhan doi sat thuong moi don danh */
#define SUDDEN_DEATH_SEC        99u

/* Huong quay nhan vat (top-down 4 huong) */
#define DIR_UP                  0u
#define DIR_DOWN                1u
#define DIR_LEFT                2u
#define DIR_RIGHT               3u

/* Bitmask phim dieu khien (khop 1-1 voi FighterControls.java) */
#define BTN_UP                  (1u << 0)  /* W / Up */
#define BTN_DOWN                (1u << 1)  /* S / Down */
#define BTN_LEFT                (1u << 2)  /* A / Left */
#define BTN_RIGHT               (1u << 3)  /* D / Right */
#define BTN_ATTACK              (1u << 4)  /* J / L (chem kiem) */
#define BTN_SKILL_F             (1u << 5)  /* F / . (Fireball) */
#define BTN_SKILL_I             (1u << 6)  /* I / , (Plasma) */
#define BTN_BLOCK               (1u << 7)  /* K / / (do don) */

/* Co trang thai dau si trong fighter_state_t.state_flags */
#define FSTATE_ALIVE            (1u << 0)
#define FSTATE_ATTACKING        (1u << 1)
#define FSTATE_BLOCKING         (1u << 2)
#define FSTATE_DYING            (1u << 3)
#define FSTATE_BURNING          (1u << 4)  /* Dang dung tren tile dung nham (Map 2) */

/* Loai dan (projectile_state_t.proj_type) */
#define PROJ_NONE               0u
#define PROJ_FIREBALL           1u
#define PROJ_PLASMA             2u

/* Trang thai phong choi */
#define ROOM_WAITING            0u
#define ROOM_FULL               1u
#define ROOM_IN_BATTLE          2u

/* Ly do ket thuc tran dau */
#define END_REASON_KO           0u
#define END_REASON_TIMEOUT      1u
#define END_REASON_SURRENDER    2u
#define END_REASON_DISCONNECT   3u

/* Diem Elo mac dinh */
#define ELO_DEFAULT             1000
#define ELO_K_FACTOR            32
#define ELO_WIN_FALLBACK        25
#define ELO_LOSS_FALLBACK       20

/* ============================================================
 * 3. MA TRANG THAI (tcp_header_t.status)
 * ============================================================ */

#define STATUS_OK               0u
#define STATUS_ERR_INVALID      1u   /* Sai cu phap / tham so khong hop le */
#define STATUS_ERR_EXISTS       2u   /* Username hoac ten phong da ton tai */
#define STATUS_ERR_AUTH         3u   /* Sai username hoac mat khau */
#define STATUS_ERR_ALREADY_ON   4u   /* Tai khoan dang dang nhap o may khac */
#define STATUS_ERR_UNAUTHORIZED 5u   /* Chua dang nhap */
#define STATUS_ERR_ROOM_FULL    6u   /* Phong da du 2 nguoi hoac server du 20 phong */
#define STATUS_ERR_NOT_FOUND    7u   /* Khong tim thay phong / tai khoan */
#define STATUS_ERR_BAD_STATE    8u   /* Thao tac sai trang thai (vd Ready ngoai phong) */
#define STATUS_ERR_INTERNAL     9u   /* Loi noi bo server / DB */

/* ============================================================
 * 4. DANH MUC OPCODE
 * ============================================================ */

typedef enum {
    /* TCP: Auth & Session (0x01..0x0F) */
    OP_TCP_REGISTER_REQ     = 0x01,
    OP_TCP_REGISTER_RESP    = 0x02,
    OP_TCP_LOGIN_REQ        = 0x03,
    OP_TCP_LOGIN_RESP       = 0x04,
    OP_TCP_LOGOUT_REQ       = 0x05,
    OP_TCP_LOGOUT_RESP      = 0x06,
    OP_TCP_PING             = 0x0E,
    OP_TCP_PONG             = 0x0F,

    /* TCP: Lobby & Room (0x10..0x1F) */
    OP_TCP_ROOM_LIST_REQ    = 0x10,
    OP_TCP_ROOM_LIST_RESP   = 0x11,
    OP_TCP_ROOM_CREATE_REQ  = 0x12,
    OP_TCP_ROOM_CREATE_RESP = 0x13,
    OP_TCP_ROOM_JOIN_REQ    = 0x14,
    OP_TCP_ROOM_JOIN_RESP   = 0x15,
    OP_TCP_ROOM_LEAVE_REQ   = 0x16,
    OP_TCP_ROOM_UPDATE      = 0x17,
    OP_TCP_ROOM_READY_REQ   = 0x18,
    OP_TCP_GAME_START       = 0x19,

    /* TCP: Ket thuc tran, Elo, Leaderboard, Chat (0x30..0x3F) */
    OP_TCP_SURRENDER_REQ    = 0x30,
    OP_TCP_GAME_OVER        = 0x31,
    OP_TCP_ELO_UPDATE       = 0x32,
    OP_TCP_LEADERBOARD_REQ  = 0x33,
    OP_TCP_LEADERBOARD_RESP = 0x34,
    OP_TCP_CHAT_MSG         = 0x35,

    /* UDP: Real-time Combat & Telemetry (0x40..0x5F) */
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

#pragma pack(push, 1)

/* Header TCP co dinh 8 byte */
typedef struct {
    uint8_t  magic;       /* TCP_MAGIC (0xAA) */
    uint8_t  opcode;      /* OP_TCP_* */
    uint8_t  status;      /* STATUS_* */
    uint8_t  seq;         /* Bo dem goi TCP */
    uint32_t length;      /* Do dai payload (htonl/ntohl) */
} tcp_header_t;

/* Header UDP co dinh 8 byte */
typedef struct {
    uint8_t  magic;          /* UDP_MAGIC (0x55) */
    uint8_t  opcode;         /* OP_UDP_* */
    uint16_t seq;            /* So thu tu goi (htons/ntohs) loc goi tre */
    uint32_t session_token;  /* Token rieng cua nguoi choi (htonl/ntohl), xac dinh tran + slot */
} udp_header_t;

/* ---------- TCP Payloads ---------- */

typedef struct {
    char username[MAX_USERNAME_LEN];      /* NUL-padded */
    char password_hash[PASSWORD_HASH_LEN];/* 64 ky tu SHA-256 hex lowercase */
} tcp_auth_req_t;

typedef struct {
    uint32_t user_id;
    int32_t  elo;
    uint32_t wins;
    uint32_t losses;
    char     username[MAX_USERNAME_LEN];
} tcp_login_resp_t;

typedef struct {
    char    room_name[MAX_ROOM_NAME_LEN]; /* 3..31 ky tu, NUL-padded */
    uint8_t map_id;                       /* MAP_ARENA_CLASSIC / MAP_VOLCANO_LAVA */
    uint8_t mode_flags;                   /* MODE_STANDARD | MODE_SUDDEN_DEATH | MODE_DOUBLE_DAMAGE */
    uint8_t reserved[2];
} tcp_room_create_req_t;

typedef struct {
    uint32_t room_id;
} tcp_room_id_t;

typedef struct {
    uint32_t room_id;
    char     room_name[MAX_ROOM_NAME_LEN];
    uint8_t  player_count;                /* 1 hoac 2 */
    uint8_t  status;                      /* ROOM_WAITING / ROOM_FULL / ROOM_IN_BATTLE */
    uint8_t  map_id;
    uint8_t  mode_flags;
} tcp_room_info_t;

typedef struct {
    uint32_t room_id;
    char     room_name[MAX_ROOM_NAME_LEN];
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint8_t  p1_ready;
    uint8_t  p2_ready;
    uint32_t p1_user_id;
    uint32_t p2_user_id;                  /* 0 neu chua co P2 */
    int32_t  p1_elo;
    int32_t  p2_elo;
    char     p1_name[MAX_USERNAME_LEN];
    char     p2_name[MAX_USERNAME_LEN];
} tcp_room_update_t;

typedef struct {
    uint32_t session_token;               /* Rieng tung nguoi choi, bi mat; dung cho moi goi UDP */
    uint32_t room_id;
    uint16_t udp_port;                    /* 5501 (htons/ntohs) */
    uint8_t  your_slot;                   /* 0 = P1 (trai), 1 = P2 (phai) */
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint8_t  countdown_sec;               /* Mac dinh 3 giay */
    uint8_t  reserved[2];
} tcp_game_start_t;

typedef struct {
    uint32_t winner_user_id;              /* 0 neu hoa */
    uint8_t  reason;                      /* END_REASON_* */
    uint8_t  p1_hp;
    uint8_t  p2_hp;
    uint8_t  reserved;
} tcp_game_over_t;

typedef struct {
    int32_t old_elo;
    int32_t new_elo;
    int32_t delta;
} tcp_elo_update_t;

typedef struct {
    uint32_t user_id;
    int32_t  elo;
    uint32_t wins;
    uint32_t losses;
    char     username[MAX_USERNAME_LEN];
} tcp_leaderboard_entry_t;

typedef struct {
    char     sender[MAX_USERNAME_LEN];
    uint16_t msg_len;                     /* <= MAX_CHAT_MSG_LEN */
    char     text[MAX_CHAT_MSG_LEN];
} tcp_chat_msg_t;

/* ---------- UDP Payloads ---------- */

/* Client -> Server: OP_UDP_INPUT (8 bytes payload) */
typedef struct {
    uint32_t client_frame;   /* Khung hinh phia client */
    uint8_t  buttons;        /* Bitmask BTN_* */
    uint8_t  emote_id;       /* 0 = khong, >0 = ma emoji nhanh */
    uint16_t reserved;
} player_input_pkt_t;

/* Trang thai 1 dau si trong Snapshot (12 bytes) */
typedef struct {
    int16_t pos_x;           /* Toa do the gioi X (px: 0..1280) */
    int16_t pos_y;           /* Toa do the gioi Y (px: 0..768) */
    uint8_t hp;              /* 0..80 */
    uint8_t direction;       /* DIR_UP..DIR_RIGHT */
    uint8_t state_flags;     /* Bitmask FSTATE_* */
    uint8_t sprite_num;      /* Frame walk 1..3 */
    uint8_t attack_counter;  /* Bo dem frame chem 0..25 */
    uint8_t skill_cooldown;  /* 0..40 */
    uint8_t emote_id;        /* Emoji hien thi tren dau nhan vat (0 = tat) */
    uint8_t reserved;
} fighter_state_t;

/* Trang thai 1 vien dan Fireball / Plasma trong Snapshot (8 bytes) */
typedef struct {
    uint8_t active;          /* 0 = khong hoat dong, 1 = dang bay */
    uint8_t owner;           /* 0 = P1, 1 = P2 */
    uint8_t proj_type;       /* PROJ_NONE / PROJ_FIREBALL / PROJ_PLASMA */
    uint8_t direction;       /* DIR_UP..DIR_RIGHT */
    int16_t pos_x;
    int16_t pos_y;
} projectile_state_t;

/* Server -> Client: OP_UDP_SNAPSHOT (64 bytes payload, 72 bytes ca header) */
typedef struct {
    uint32_t           server_tick;
    uint16_t           remaining_sec;     /* 99..0 cho Sudden Death, 0 neu Standard */
    uint8_t            map_id;
    uint8_t            mode_flags;
    fighter_state_t    p1;
    fighter_state_t    p2;
    projectile_state_t projs[MAX_PROJECTILES];
} world_snapshot_pkt_t;

/* Client -> Server: OP_UDP_EMOTE (1 byte payload) */
typedef struct {
    uint8_t emote_id;
} udp_emote_pkt_t;

/* OP_UDP_PING / OP_UDP_PONG (8 bytes payload - STT 15 do RTT / P95 / P99) */
typedef struct {
    uint64_t client_send_ms; /* Timestamp monotonic phia client (big-endian) */
} udp_ping_pkt_t;

#pragma pack(pop)

/* Kiem tra kich thuoc struct tai thoi diem bien dich (chuan ISO C99) */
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

#endif /* THLTM_PROTOCOL_H */
