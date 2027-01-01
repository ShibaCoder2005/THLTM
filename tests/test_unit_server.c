/*
 * test_unit_server.c - Bộ unit test độc lập cho các module của Ma Ngoc Thang
 *
 * Kiểm thử:
 *   1. utils    : đồng hồ đơn điệu, seq quay vòng, sticky input 3 khung
 *   2. net_tcp  : đọc frame bị cắt mảnh, frame dính liền, sai magic/length, bộ đệm đầy
 *   3. room     : kiểm tra tên phòng, giới hạn 20 phòng, trùng tên, vào/rời/đổi chủ
 *                 phòng, ready -> GAME_START
 *   4. map_mode : map tích hợp khớp arena.txt và volcano.txt, spawn an toàn,
 *                 dung nham -2HP/30 tick, Sudden Death 99s, x2 sát thương
 *   5. elo      : công thức Elo (K=32, sàn 0, cửa dưới thắng), đóng gói big-endian,
 *                 SQLite (đăng ký/đăng nhập, ghi trận, bảng xếp hạng)
 *
 * Chạy từ thư mục server/:
 *   make test
 *   make test-asan
 *
 * Sơ đồ: mỗi suite gọi thẳng hàm của module, không khởi động server
 *
 * ┌───────┬──────────────┬───────────────────────────────┐
 * │ Suite │ Module       │ Cách thử                      │
 * ├───────┼──────────────┼───────────────────────────────┤
 * │ 1     │ utils        │ gọi hàm thuần                 │
 * │ 2     │ net_tcp      │ socketpair thay cho mạng thật │
 * │ 3     │ room         │ room_manager_t trong RAM      │
 * │ 4     │ map_mode     │ đọc file map của client để so │
 * │ 5     │ elo, db      │ file SQLite tạm               │
 * │ 6     │ game_session │ gói UDP giả, gọi battle_tick  │
 * └───────┴──────────────┴───────────────────────────────┘
 *
 * CHECK(điều_kiện): sai là in file:dòng rồi dừng ngay.
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   Các suite
 *     - test_utils         suite 1: đồng hồ, seq, chuỗi, sticky input
 *     - test_net_tcp       suite 2: cắt, dính frame, bộ đệm đầy
 *     - test_room          suite 3: vòng đời phòng
 *     - test_map_mode      suite 4: bản đồ, dung nham, chế độ chơi
 *     - test_elo           suite 5: công thức Elo và SQLite
 *     - test_game_session  suite 6: token theo người chơi, mất kết nối
 *       main               chạy lần lượt 6 suite
 *
 *   Hàm phụ
 *     - make_player        tạo người chơi mẫu
 *     - make_room_req      tạo gói yêu cầu tạo phòng mẫu
 *     - read_map_file      đọc file bản đồ của client để đối chiếu
 *     - check_one          callback SQLite: kết quả phải bằng 1
 *     - send_udp           bơm một gói UDP giả vào battle_handle_udp
 */

#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "db.h"
#include "elo.h"
#include "game_session.h"
#include "map_mode.h"
#include "matchmaking.h"
#include "net_tcp.h"
#include "protocol.h"
#include "rate_limit.h"
#include "replay.h"
#include "room.h"
#include "utils.h"

static int g_checks = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        g_checks++;                                                          \
        if (!(cond)) {                                                       \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            exit(1);                                                         \
        }                                                                    \
    } while (0)

/* ============================================================
 * Suite 1: utils
 * ============================================================ */
static void test_utils(void) {
    uint64_t t1, t2;
    char fixed[16];
    sticky_input_t st;

    t1 = util_now_ms();
    t2 = util_now_ms();
    CHECK(t1 > 0);
    CHECK(t2 >= t1);

    /* Số thứ tự 16-bit quay vòng */
    CHECK(util_seq_is_newer(10, 9) == 1);
    CHECK(util_seq_is_newer(9, 10) == 0);
    CHECK(util_seq_is_newer(10, 10) == 0);
    CHECK(util_seq_is_newer(0, 65535) == 1);
    CHECK(util_seq_is_newer(5, 65530) == 1);
    CHECK(util_seq_is_newer(65535, 0) == 0);
    CHECK(util_seq_is_newer(65530, 5) == 0);

    /* Chép chuỗi an toàn, đệm NUL */
    memset(fixed, 'X', sizeof(fixed));
    util_copy_str(fixed, sizeof(fixed), "hello");
    CHECK(strcmp(fixed, "hello") == 0);
    CHECK(fixed[5] == '\0' && fixed[15] == '\0');
    util_copy_str(fixed, sizeof(fixed), "0123456789abcdef_overflow");
    CHECK(strlen(fixed) == 15);
    CHECK(fixed[15] == '\0');

    /* Sticky input giữ 3 khung */
    memset(&st, 0, sizeof(st));
    util_sticky_push(&st, BTN_ATTACK | BTN_SKILL_F);
    CHECK(util_sticky_sample(&st, BTN_UP) == (BTN_UP | BTN_ATTACK | BTN_SKILL_F));
    CHECK(util_sticky_sample(&st, 0) == (BTN_ATTACK | BTN_SKILL_F));
    CHECK(util_sticky_sample(&st, BTN_LEFT) == (BTN_LEFT | BTN_ATTACK | BTN_SKILL_F));
    CHECK(util_sticky_sample(&st, BTN_LEFT) == BTN_LEFT);
    CHECK(util_sticky_sample(&st, 0) == 0);

    printf("[PASS] utils\n");
}

/* ============================================================
 * Suite 2: net_tcp (bộ đệm non-blocking)
 * ============================================================ */
static void test_net_tcp(void) {
    int fds[2];
    tcp_header_t hdr;
    uint8_t payload_in[8192];
    uint8_t payload_out[8192];
    tcp_conn_t conn;
    int rc;
    size_t i;

    /* 2b. Luồng bị cắt mảnh (đến từng byte một) */
    CHECK(socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, fds) == 0);
    tcp_conn_init(&conn, fds[1]);
    CHECK(tcp_conn_read(&conn) == TCP_IO_AGAIN);

    {
        uint8_t wire[TCP_HEADER_LEN + 5];
        tcp_header_t raw_h;
        raw_h.magic = TCP_MAGIC;
        raw_h.opcode = OP_TCP_LOGIN_REQ;
        raw_h.status = STATUS_OK;
        raw_h.seq = 42;
        raw_h.length = htonl(5);
        memcpy(wire, &raw_h, TCP_HEADER_LEN);
        memcpy(wire + TCP_HEADER_LEN, "ABCDE", 5);

        for (i = 0; i < sizeof(wire); i++) {
            CHECK(send(fds[0], &wire[i], 1, 0) == 1);
            CHECK(tcp_conn_read(&conn) == TCP_IO_OK);
            rc = tcp_conn_pop_frame(&conn, &hdr, payload_out, sizeof(payload_out));
            if (i + 1 < sizeof(wire)) {
                CHECK(rc == 0);
            } else {
                CHECK(rc == 1);
                CHECK(hdr.opcode == OP_TCP_LOGIN_REQ);
                CHECK(hdr.seq == 42);
                CHECK(hdr.length == 5);
                CHECK(memcmp(payload_out, "ABCDE", 5) == 0);
            }
        }
    }

    /* 2c. Nhiều frame dính liền (3 frame 1 lần ghi) + queue/flush + frame 8192B */
    {
        tcp_conn_t sender;
        tcp_conn_init(&sender, fds[0]);
        for (i = 0; i < sizeof(payload_in); i++) {
            payload_in[i] = (uint8_t)(i & 0xFFu);
        }
        CHECK(tcp_conn_queue_frame(&sender, OP_TCP_PING, STATUS_OK, 1, NULL, 0) == 0);
        CHECK(tcp_conn_queue_frame(&sender, OP_TCP_PONG, STATUS_OK, 2, "OK", 2) == 0);
        CHECK(tcp_conn_queue_frame(&sender, OP_TCP_ROOM_LIST_RESP, STATUS_OK, 3, payload_in, sizeof(payload_in)) == 0);
        CHECK(sender.wlen > 0);
        CHECK(tcp_conn_flush(&sender) == TCP_IO_OK);
        CHECK(sender.wlen == 0);

        CHECK(tcp_conn_read(&conn) == TCP_IO_OK);

        CHECK(tcp_conn_pop_frame(&conn, &hdr, payload_out, sizeof(payload_out)) == 1);
        CHECK(hdr.opcode == OP_TCP_PING && hdr.seq == 1 && hdr.length == 0);

        CHECK(tcp_conn_pop_frame(&conn, &hdr, payload_out, sizeof(payload_out)) == 1);
        CHECK(hdr.opcode == OP_TCP_PONG && hdr.seq == 2 && hdr.length == 2);
        CHECK(memcmp(payload_out, "OK", 2) == 0);

        CHECK(tcp_conn_pop_frame(&conn, &hdr, payload_out, sizeof(payload_out)) == 1);
        CHECK(hdr.opcode == OP_TCP_ROOM_LIST_RESP && hdr.seq == 3 && hdr.length == sizeof(payload_in));
        CHECK(memcmp(payload_out, payload_in, sizeof(payload_in)) == 0);

        CHECK(tcp_conn_pop_frame(&conn, &hdr, payload_out, sizeof(payload_out)) == 0);
    }

    /* 2d. Từ chối sai magic */
    {
        uint8_t bad[TCP_HEADER_LEN];
        memset(bad, 0, sizeof(bad));
        bad[0] = 0x99u;
        CHECK(send(fds[0], bad, sizeof(bad), 0) == (ssize_t)sizeof(bad));
        CHECK(tcp_conn_read(&conn) == TCP_IO_OK);
        CHECK(tcp_conn_pop_frame(&conn, &hdr, payload_out, sizeof(payload_out)) == -1);
    }
    close(fds[0]);
    close(fds[1]);

    /* 2e. Từ chối length > MAX_TCP_PAYLOAD */
    CHECK(socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, fds) == 0);
    tcp_conn_init(&conn, fds[1]);
    {
        tcp_header_t raw_h;
        raw_h.magic = TCP_MAGIC;
        raw_h.opcode = OP_TCP_CHAT_MSG;
        raw_h.status = STATUS_OK;
        raw_h.seq = 1;
        raw_h.length = htonl(MAX_TCP_PAYLOAD + 1u);
        CHECK(send(fds[0], &raw_h, sizeof(raw_h), 0) == (ssize_t)sizeof(raw_h));
        CHECK(tcp_conn_read(&conn) == TCP_IO_OK);
        CHECK(tcp_conn_pop_frame(&conn, &hdr, payload_out, sizeof(payload_out)) == -1);
    }

    /* 2f. Bộ đệm ghi đầy: từ chối frame, không ghi tràn */
    tcp_conn_init(&conn, fds[1]);
    while (tcp_conn_queue_frame(&conn, OP_TCP_CHAT_MSG, STATUS_OK, 0, payload_in, sizeof(payload_in)) == 0) {
    }
    CHECK(conn.wlen <= sizeof(conn.wbuf) && conn.wlen + TCP_HEADER_LEN + sizeof(payload_in) > sizeof(conn.wbuf));

    /* 2g. Đối phương đóng kết nối */
    close(fds[0]);
    CHECK(tcp_conn_read(&conn) == TCP_IO_EOF);
    close(fds[1]);

    printf("[PASS] net_tcp\n");
}

/* ============================================================
 * Suite 3: room
 * ============================================================ */
static room_player_t make_player(uint32_t id, int32_t elo, const char *name) {
    room_player_t p;
    memset(&p, 0, sizeof(p));
    p.user_id = id;
    p.elo = elo;
    util_copy_str(p.username, sizeof(p.username), name);
    return p;
}

static tcp_room_create_req_t make_room_req(const char *name, uint8_t map_id, uint8_t mode) {
    tcp_room_create_req_t req;
    memset(&req, 0, sizeof(req));
    util_copy_str(req.room_name, sizeof(req.room_name), name);
    req.map_id = map_id;
    req.mode_flags = mode;
    return req;
}

static void test_room(void) {
    room_manager_t mgr;
    room_player_t p1 = make_player(1, 1000, "alice");
    room_player_t p2 = make_player(2, 1050, "bob");
    room_player_t p3 = make_player(3, 1100, "carol");
    tcp_room_create_req_t req;
    uint32_t room_id = 0, out_rid = 0, rem_uid = 0;
    int destroyed = 0, started = 0;
    tcp_game_start_t gs1, gs2;
    tcp_room_update_t upd;
    uint8_t list_buf[2 + MAX_ROOMS * sizeof(tcp_room_info_t)];
    size_t list_len, i;
    uint16_t count_net;

    room_mgr_init(&mgr);

    /* Kiểm tra tên phòng */
    CHECK(room_validate_name("", MAX_ROOM_NAME_LEN) == STATUS_ERR_INVALID);
    CHECK(room_validate_name("ab", MAX_ROOM_NAME_LEN) == STATUS_ERR_INVALID);
    CHECK(room_validate_name("   ", MAX_ROOM_NAME_LEN) == STATUS_ERR_INVALID);
    CHECK(room_validate_name("bad\nname", MAX_ROOM_NAME_LEN) == STATUS_ERR_INVALID);
    CHECK(room_validate_name("Room 1", MAX_ROOM_NAME_LEN) == STATUS_OK);

    /* Map / chế độ không hợp lệ */
    req = make_room_req("InvalidMap", 9, MODE_STANDARD);
    CHECK(room_create(&mgr, &p1, &req, &room_id) == STATUS_ERR_INVALID);
    req = make_room_req("InvalidMode", MAP_ARENA_CLASSIC, 0x80u);
    CHECK(room_create(&mgr, &p1, &req, &room_id) == STATUS_ERR_INVALID);

    /* Tạo đầy MAX_ROOMS (20) */
    for (i = 0; i < MAX_ROOMS; i++) {
        char rname[MAX_ROOM_NAME_LEN];
        room_player_t host = make_player((uint32_t)(100 + i), 1000, "host");
        snprintf(rname, sizeof(rname), "Arena_%02u", (unsigned)i);
        req = make_room_req(rname, (i % 2 == 0) ? MAP_ARENA_CLASSIC : MAP_VOLCANO_LAVA,
                            (i % 2 == 0) ? MODE_STANDARD : (MODE_SUDDEN_DEATH | MODE_DOUBLE_DAMAGE));
        CHECK(room_create(&mgr, &host, &req, &room_id) == STATUS_OK);
    }

    /* Tên trùng bị từ chối */
    req = make_room_req("Arena_00", MAP_ARENA_CLASSIC, MODE_STANDARD);
    CHECK(room_create(&mgr, &p1, &req, &room_id) == STATUS_ERR_EXISTS);

    /* Phòng thứ 21 bị từ chối */
    req = make_room_req("Arena_Overflow", MAP_ARENA_CLASSIC, MODE_STANDARD);
    CHECK(room_create(&mgr, &p1, &req, &room_id) == STATUS_ERR_ROOM_FULL);

    /* Đóng gói danh sách phòng */
    list_len = room_serialize_list(&mgr, list_buf, sizeof(list_buf));
    CHECK(list_len == 2 + MAX_ROOMS * sizeof(tcp_room_info_t));
    memcpy(&count_net, list_buf, sizeof(count_net));
    CHECK(ntohs(count_net) == MAX_ROOMS);

    /* Giải phóng 1 ô rồi thử trọn vòng đời phòng */
    CHECK(room_leave(&mgr, 100, &out_rid, &destroyed, &rem_uid) == STATUS_OK);
    CHECK(destroyed == 1 && rem_uid == 0);
    CHECK(room_serialize_list(&mgr, list_buf, sizeof(list_buf)) == 2 + (MAX_ROOMS - 1) * sizeof(tcp_room_info_t));

    req = make_room_req("Final_Duel", MAP_VOLCANO_LAVA, MODE_SUDDEN_DEATH);
    CHECK(room_create(&mgr, &p1, &req, &room_id) == STATUS_OK);
    CHECK(room_create(&mgr, &p1, &req, &room_id) == STATUS_ERR_BAD_STATE);

    /* Vào phòng, từ chối người thứ 3, gói ROOM_UPDATE */
    CHECK(room_join(&mgr, room_id, &p2) == STATUS_OK);
    CHECK(room_join(&mgr, room_id, &p3) == STATUS_ERR_ROOM_FULL);
    CHECK(room_join(&mgr, room_id, &p2) == STATUS_ERR_BAD_STATE);
    CHECK(room_build_update(&mgr, room_id, &upd) == STATUS_OK);
    CHECK(ntohl(upd.room_id) == room_id);
    CHECK(ntohl(upd.p1_user_id) == 1 && ntohl(upd.p2_user_id) == 2);
    CHECK(upd.map_id == MAP_VOLCANO_LAVA && upd.mode_flags == MODE_SUDDEN_DEATH);

    /* Chủ phòng rời -> P2 lên làm chủ phòng */
    CHECK(room_leave(&mgr, p1.user_id, &out_rid, &destroyed, &rem_uid) == STATUS_OK);
    CHECK(out_rid == room_id && destroyed == 0 && rem_uid == p2.user_id);
    CHECK(room_find_by_id(&mgr, room_id)->p1.user_id == p2.user_id);
    CHECK(room_find_by_id(&mgr, room_id)->status == ROOM_WAITING);

    /* Vào lại và Ready -> GAME_START */
    CHECK(room_join(&mgr, room_id, &p3) == STATUS_OK);
    CHECK(room_set_ready(&mgr, p2.user_id, 1, 5501, &started, &gs1, &gs2) == STATUS_OK);
    CHECK(started == 0);
    CHECK(room_set_ready(&mgr, p3.user_id, 1, 5501, &started, &gs1, &gs2) == STATUS_OK);
    CHECK(started == 1);
    CHECK(room_find_by_id(&mgr, room_id)->status == ROOM_IN_BATTLE);
    CHECK(gs1.session_token != 0 && gs2.session_token != 0 && gs1.session_token != gs2.session_token);
    CHECK(ntohl(gs1.room_id) == room_id && ntohl(gs2.room_id) == room_id);
    CHECK(ntohs(gs1.udp_port) == 5501 && ntohs(gs2.udp_port) == 5501);
    CHECK(gs1.your_slot == 0 && gs2.your_slot == 1);
    CHECK(gs1.countdown_sec == 3 && gs2.countdown_sec == 3);
    CHECK(room_find_by_id(&mgr, room_id)->player_tokens[0] == ntohl(gs1.session_token));
    CHECK(room_find_by_id(&mgr, room_id)->player_tokens[1] == ntohl(gs2.session_token));

    /* Elo mới phải xuất hiện trong ROOM_UPDATE */
    room_set_player_elo(&mgr, p2.user_id, 1234);
    room_set_player_elo(&mgr, p3.user_id, 987);
    CHECK(room_build_update(&mgr, room_id, &upd) == STATUS_OK);
    CHECK(ntohl((uint32_t)upd.p1_elo) == 1234 && ntohl((uint32_t)upd.p2_elo) == 987);

    /* Hết trận, phòng về ROOM_FULL */
    CHECK(room_end_battle(&mgr, room_id) == STATUS_OK);
    CHECK(room_find_by_id(&mgr, room_id)->status == ROOM_FULL);
    CHECK(room_find_by_id(&mgr, room_id)->player_tokens[0] == 0 && room_find_by_id(&mgr, room_id)->player_tokens[1] == 0);

    printf("[PASS] room\n");
}

/* ============================================================
 * Suite 4: map_mode
 * ============================================================ */
/* Đọc file map của client để đối chiếu với map tích hợp của server */
static void read_map_file(arena_map_t *map, uint8_t map_id, const char *path) {
    FILE *fp = fopen(path, "r");
    int r, c;

    CHECK(fp != NULL);
    map->map_id = map_id;
    for (r = 0; r < ARENA_ROWS; r++) {
        for (c = 0; c < ARENA_COLS; c++) {
            unsigned val;
            CHECK(fscanf(fp, "%u", &val) == 1);
            map->tiles[r][c] = (uint8_t)val;
        }
    }
    fclose(fp);
}

static void test_map_mode(void) {
    arena_map_t m_file, m_builtin;
    int r, c, found_lava = 0, lava_col = -1, lava_row = -1;
    lava_burn_state_t burn;
    uint8_t hp = FIGHTER_MAX_HP;
    uint8_t flags = FSTATE_ALIVE;
    int tick, dmg;

    read_map_file(&m_file, MAP_ARENA_CLASSIC, "../client/res/maps/arena.txt");
    map_load_builtin(&m_builtin, MAP_ARENA_CLASSIC);
    CHECK(memcmp(m_file.tiles, m_builtin.tiles, sizeof(m_file.tiles)) == 0);

    read_map_file(&m_file, MAP_VOLCANO_LAVA, "../client/res/maps/volcano.txt");
    map_load_builtin(&m_builtin, MAP_VOLCANO_LAVA);
    CHECK(memcmp(m_file.tiles, m_builtin.tiles, sizeof(m_file.tiles)) == 0);

    /* Vị trí xuất phát phải an toàn */
    CHECK(map_is_solid_tile(&m_file, P1_SPAWN_COL, P1_SPAWN_ROW) == 0);
    CHECK(map_is_lava_tile(&m_file, P1_SPAWN_COL, P1_SPAWN_ROW) == 0);
    CHECK(map_is_solid_tile(&m_file, P2_SPAWN_COL, P2_SPAWN_ROW) == 0);
    CHECK(map_is_lava_tile(&m_file, P2_SPAWN_COL, P2_SPAWN_ROW) == 0);

    /* Viền ngoài phải là tường */
    CHECK(map_is_solid_tile(&m_file, 0, 0) == 1);
    CHECK(map_is_solid_tile(&m_file, ARENA_COLS - 1, ARENA_ROWS - 1) == 1);
    CHECK(map_is_solid_tile(&m_file, -1, 5) == 1);

    /* Tìm một ô dung nham, phải đi lên được */
    for (r = 0; r < ARENA_ROWS; r++) {
        for (c = 0; c < ARENA_COLS; c++) {
            if (map_is_lava_tile(&m_file, c, r)) {
                CHECK(map_is_solid_tile(&m_file, c, r) == 0);
                found_lava++;
                if (lava_col < 0) {
                    lava_col = c;
                    lava_row = r;
                }
            }
        }
    }
    CHECK(found_lava > 0);

    /* Nhân đôi sát thương */
    CHECK(mode_scale_damage(SWORD_DAMAGE, MODE_STANDARD) == 4);
    CHECK(mode_scale_damage(SWORD_DAMAGE, MODE_DOUBLE_DAMAGE) == 8);
    CHECK(mode_scale_damage(FIREBALL_DAMAGE, MODE_DOUBLE_DAMAGE) == 12);
    CHECK(mode_scale_damage(PLASMA_DAMAGE, MODE_DOUBLE_DAMAGE) == 24);

    /* Bỏng dung nham theo thời gian: -2 HP mỗi 30 tick */
    burn.ticks_on_lava = 0;
    for (tick = 1; tick <= 29; tick++) {
        dmg = mode_tick_lava(&m_file, lava_col * TILE_SIZE, lava_row * TILE_SIZE, &hp, &flags, &burn);
        CHECK(dmg == 0);
        CHECK((flags & FSTATE_BURNING) != 0);
        CHECK(hp == FIGHTER_MAX_HP);
    }
    dmg = mode_tick_lava(&m_file, lava_col * TILE_SIZE, lava_row * TILE_SIZE, &hp, &flags, &burn);
    CHECK(dmg == LAVA_BURN_DAMAGE);
    CHECK(hp == FIGHTER_MAX_HP - LAVA_BURN_DAMAGE);

    for (tick = 1; tick <= 30; tick++) {
        dmg = mode_tick_lava(&m_file, lava_col * TILE_SIZE, lava_row * TILE_SIZE, &hp, &flags, &burn);
    }
    CHECK(dmg == LAVA_BURN_DAMAGE);
    CHECK(hp == FIGHTER_MAX_HP - 2 * LAVA_BURN_DAMAGE);

    /* Rời dung nham thì xoá FSTATE_BURNING và đặt lại bộ đếm */
    dmg = mode_tick_lava(&m_file, P1_SPAWN_COL * TILE_SIZE, P1_SPAWN_ROW * TILE_SIZE, &hp, &flags, &burn);
    CHECK(dmg == 0);
    CHECK((flags & FSTATE_BURNING) == 0);
    CHECK(burn.ticks_on_lava == 0);

    /* HP không xuống dưới 0 */
    hp = 1;
    burn.ticks_on_lava = LAVA_BURN_INTERVAL - 1;
    dmg = mode_tick_lava(&m_file, lava_col * TILE_SIZE, lava_row * TILE_SIZE, &hp, &flags, &burn);
    CHECK(dmg == 1 && hp == 0);

    /* Sudden Death 99 giây */
    CHECK(mode_remaining_sec(0, MODE_STANDARD) == 0);
    CHECK(mode_remaining_sec(0, MODE_SUDDEN_DEATH) == SUDDEN_DEATH_SEC);
    CHECK(mode_remaining_sec(TICK_RATE_HZ * 10u, MODE_SUDDEN_DEATH) == SUDDEN_DEATH_SEC - 10u);
    CHECK(mode_remaining_sec(TICK_RATE_HZ * 120u, MODE_SUDDEN_DEATH) == 0);

    CHECK(mode_check_sudden_death(TICK_RATE_HZ * 100u, MODE_STANDARD, 80, 10) == SD_ONGOING);
    CHECK(mode_check_sudden_death(TICK_RATE_HZ * 99u - 1u, MODE_SUDDEN_DEATH, 80, 10) == SD_ONGOING);
    CHECK(mode_check_sudden_death(TICK_RATE_HZ * 99u, MODE_SUDDEN_DEATH, 50, 30) == SD_P1_WIN);
    CHECK(mode_check_sudden_death(TICK_RATE_HZ * 99u, MODE_SUDDEN_DEATH, 20, 45) == SD_P2_WIN);
    CHECK(mode_check_sudden_death(TICK_RATE_HZ * 99u, MODE_SUDDEN_DEATH, 40, 40) == SD_DRAW);

    printf("[PASS] map_mode\n");
}

/* ============================================================
 * Suite 5: elo + SQLite3
 * ============================================================ */
static int check_one(void *arg, int ncol, char **vals, char **names) {
    (void)arg;
    (void)names;
    CHECK(ncol == 1 && vals[0] != NULL && strcmp(vals[0], "1") == 0);
    return 0;
}

static void test_elo(void) {
    int n1, n2, d1, d2;
    tcp_elo_update_t net_upd;

    /* Ngang điểm 1000 với 1000 */
    elo_calculate(1000, 1000, 1.0, &n1, &n2, &d1, &d2);
    CHECK(n1 == 1016 && n2 == 984 && d1 == 16 && d2 == -16);

    elo_calculate(1000, 1000, 0.5, &n1, &n2, &d1, &d2);
    CHECK(n1 == 1000 && n2 == 1000 && d1 == 0 && d2 == 0);

    elo_calculate(1000, 1000, 0.0, &n1, &n2, &d1, &d2);
    CHECK(n1 == 984 && n2 == 1016 && d1 == -16 && d2 == 16);

    /* Cửa dưới thắng: 1000 hạ 1400 -> +29 / -29 */
    elo_calculate(1000, 1400, 1.0, &n1, &n2, &d1, &d2);
    CHECK(d1 == 29 && d2 == -29 && n1 == 1029 && n2 == 1371);

    /* Sàn điểm là 0 */
    elo_calculate(5, 1000, 0.0, &n1, &n2, &d1, &d2);
    CHECK(n1 >= 0 && n1 <= 5);
    elo_calculate(5, 5, 0.0, &n1, &n2, &d1, &d2);
    CHECK(n1 == 0 && d1 == -5);

    CHECK(sizeof(tcp_chat_msg_t) == 290u);

    /* Đóng gói big-endian */
    elo_pack_update(1000, 984, -16, &net_upd);
    CHECK((int32_t)ntohl((uint32_t)net_upd.old_elo) == 1000);
    CHECK((int32_t)ntohl((uint32_t)net_upd.new_elo) == 984);
    CHECK((int32_t)ntohl((uint32_t)net_upd.delta) == -16);

    {
        const char *db_path = "/tmp/test_thltm_elo.db";
        sqlite3 *db = NULL;
        char hash[PASSWORD_HASH_BUF];
        db_user_t user;
        elo_match_record_t rec;
        tcp_elo_update_t u1, u2;
        tcp_leaderboard_entry_t lb[10];
        size_t lb_count = 0;

        remove(db_path);
        CHECK(db_open(&db, db_path) == 0);
        memset(hash, 'a', 64);
        hash[64] = '\0';
        CHECK(db_register_user(db, "alice", hash) == STATUS_OK);
        CHECK(db_register_user(db, "bob", hash) == STATUS_OK);
        CHECK(db_register_user(db, "alice", hash) == STATUS_ERR_EXISTS);
        CHECK(db_register_user(db, "al", hash) == STATUS_ERR_INVALID);
        CHECK(db_register_user(db, "abcdefghijklmnopqrstu", hash) == STATUS_ERR_INVALID);
        CHECK(db_register_user(db, "bad name", hash) == STATUS_ERR_INVALID);
        CHECK(db_register_user(db, "carol", "short") == STATUS_ERR_INVALID);
        CHECK(db_login_user(db, "alice", hash, &user) == STATUS_OK);
        CHECK(user.id == 1 && user.elo == 1000 && strcmp(user.username, "alice") == 0);
        CHECK(db_login_user(db, "nobody", hash, &user) == STATUS_ERR_AUTH);
        hash[0] = 'b';
        CHECK(db_login_user(db, "alice", hash, &user) == STATUS_ERR_AUTH);
        hash[0] = 'Z';
        CHECK(db_login_user(db, "alice", hash, &user) == STATUS_ERR_INVALID);

        memset(&rec, 0, sizeof(rec));
        rec.p1_id = 1;
        rec.p2_id = 2;
        rec.winner_id = 1;
        rec.p1_hp = 52;
        rec.p2_hp = 0;
        rec.map_id = MAP_VOLCANO_LAVA;
        rec.mode_flags = MODE_SUDDEN_DEATH;
        rec.end_reason = END_REASON_KO;
        CHECK(elo_db_record_match(db, &rec, &u1, &u2) == 0);
        CHECK(u1.new_elo == 1016 && u2.new_elo == 984);

        CHECK(elo_db_get_leaderboard(db, lb, 10, &lb_count) == 0);
        CHECK(lb_count == 2);
        CHECK(strcmp(lb[0].username, "alice") == 0);
        CHECK((int32_t)ntohl((uint32_t)lb[0].elo) == 1016);
        CHECK(ntohl(lb[0].wins) == 1);
        CHECK(strcmp(lb[1].username, "bob") == 0);
        CHECK(ntohl(lb[1].losses) == 1);

        /* Hoà: winner_id = NULL; người chơi không tồn tại: lỗi, không ghi gì */
        rec.winner_id = 0;
        CHECK(elo_db_record_match(db, &rec, &u1, &u2) == 0);
        CHECK(u1.delta < 0 && u2.delta > 0);
        rec.p2_id = 99;
        CHECK(elo_db_record_match(db, &rec, &u1, &u2) == -1);
        CHECK(sqlite3_exec(db, "SELECT 1/(count(*)=2 AND sum(winner_id IS NULL)=1) FROM matches;",
                           check_one, NULL, NULL) == SQLITE_OK);

        sqlite3_close(db);
        remove(db_path);
        printf("[PASS] elo (with SQLite3)\n");
    }
}

/* ============================================================
 * Suite 6: game_session (token theo slot + UDP timeout)
 * ============================================================ */
static void send_udp(battle_manager_t *bm, uint16_t port, uint8_t op, uint32_t token,
                     const uint8_t *payload, size_t len, uint64_t now_ms) {
    struct sockaddr_in src;
    udp_header_t hdr;

    memset(&src, 0, sizeof(src));
    src.sin_family = AF_INET;
    src.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    src.sin_port = htons(port);
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = (uint8_t)UDP_MAGIC;
    hdr.opcode = op;
    hdr.seq = 1;
    hdr.session_token = token;
    battle_handle_udp(bm, -1, &src, &hdr, payload, len, now_ms);
}

/* Bơm gói UDP giả vào battle_handle_udp rồi tua từng tick bằng tay */
static void test_game_session(void) {
    static battle_manager_t bm;
    battle_session_t *b;
    battle_slot_t *slot = NULL;
    room_t room;
    uint8_t claim_p1 = 0;

    memset(&room, 0, sizeof(room));
    room.active = 1;
    room.room_id = 7;
    room.has_p2 = 1;
    room.p1 = make_player(1, 1000, "alice");
    room.p2 = make_player(2, 1000, "bob");
    room.player_tokens[0] = 111;
    room.player_tokens[1] = 222;

    battle_mgr_init(&bm);
    b = battle_start(&bm, &room, 0, 1000);
    CHECK(b != NULL);
    CHECK(battle_find_by_token(&bm, 222, &slot) == b && slot == &b->players[1]);
    CHECK(battle_find_by_token(&bm, 333, &slot) == NULL && slot == NULL);

    /* P2 tự khai slot 0 vẫn chỉ được gắn vào slot của chính mình */
    send_udp(&bm, 4000, OP_UDP_HANDSHAKE, 111, NULL, 0, 1000);
    send_udp(&bm, 5000, OP_UDP_HANDSHAKE, 222, &claim_p1, 1, 1000);
    CHECK(ntohs(b->players[0].udp_addr.sin_port) == 4000);
    CHECK(ntohs(b->players[1].udp_addr.sin_port) == 5000);

    /* Chỉ P1 còn gửi gói -> P2 thua do mất kết nối */
    send_udp(&bm, 4000, OP_UDP_HEARTBEAT, 111, NULL, 0, 3500);
    battle_tick(b, 1000 + UDP_TIMEOUT_MS);
    CHECK(!b->finished);
    battle_tick(b, 1001 + UDP_TIMEOUT_MS);
    CHECK(b->finished && b->end_reason == END_REASON_DISCONNECT && b->winner_user_id == 1);
    battle_remove(b);

    /* P2 chưa từng handshake cũng bị timeout */
    b = battle_start(&bm, &room, 0, 1000);
    send_udp(&bm, 4000, OP_UDP_HANDSHAKE, 111, NULL, 0, 2000);
    battle_tick(b, 1001 + UDP_TIMEOUT_MS);
    CHECK(b->finished && b->end_reason == END_REASON_DISCONNECT && b->winner_user_id == 1);
    battle_remove(b);

    /* Cả 2 không handshake -> hoà, trận không treo */
    b = battle_start(&bm, &room, 0, 1000);
    battle_tick(b, 1001 + UDP_TIMEOUT_MS);
    CHECK(b->finished && b->winner_user_id == 0);
    battle_remove(b);

    printf("[PASS] game_session\n");
}

static void test_rate_limit(void) {
    token_bucket_t tb;
    rate_config_t cfg = rate_config_default();
    rate_limiter_t rl;
    uint32_t ip_lan = htonl(0xC0A8010Au);   /* 192.168.1.10 */
    uint32_t ip_lo  = htonl(0x7F000001u);   /* 127.0.0.1 */
    uint32_t i;

    /* 1. Token bucket: burst=3, refill=2/s */
    tb_init(&tb, 2u, 3u, 1000u);
    CHECK(tb_take(&tb, 1000u) == 1);
    CHECK(tb_take(&tb, 1000u) == 1);
    CHECK(tb_take(&tb, 1000u) == 1);
    CHECK(tb_take(&tb, 1000u) == 0);
    CHECK(tb_take(&tb, 1400u) == 0);        /* +800 milli-token < 1000 */
    CHECK(tb_take(&tb, 1500u) == 1);        /* +200 -> đủ 1000 */
    CHECK(tb_take(&tb, 1500u) == 0);
    CHECK(tb_take(&tb, 10000u) == 1);       /* Không tràn trên capacity */

    /* 2. Loopback exemption */
    rate_limiter_init(&rl, &cfg);
    CHECK(rate_is_loopback_net(ip_lo) == 1);
    CHECK(rate_is_loopback_net(ip_lan) == 0);
    for (i = 0; i < 30u; i++) {
        CHECK(rate_on_tcp_connect(&rl, ip_lo, 1000u) == 1);
    }

    /* 3. max_per_ip=2 & disconnect release */
    cfg.max_per_ip = 2u;
    cfg.max_udp_pps = 5u;
    cfg.max_udp_burst = 5u;
    cfg.trust_loopback = 0u;
    rate_limiter_init(&rl, &cfg);
    CHECK(rate_on_tcp_connect(&rl, ip_lan, 1000u) == 1);
    CHECK(rate_on_tcp_connect(&rl, ip_lan, 1000u) == 1);
    CHECK(rate_on_tcp_connect(&rl, ip_lan, 1000u) == 0);
    CHECK(rl.total_conn_rejected == 1u);
    rate_on_tcp_disconnect(&rl, ip_lan);
    CHECK(rate_on_tcp_connect(&rl, ip_lan, 1000u) == 1);

    /* 4. UDP drop counter + refill */
    for (i = 0; i < 5u; i++) {
        CHECK(rate_allow_udp(&rl, ip_lan, 2000u) == 1);
    }
    CHECK(rate_allow_udp(&rl, ip_lan, 2000u) == 0);
    CHECK(rl.total_udp_dropped == 1u);
    CHECK(rate_allow_udp(&rl, ip_lan, 2250u) == 1);

    /* 5. LRU eviction when exceeding RATE_MAX_TRACKED_IPS */
    rate_limiter_init(&rl, &cfg);
    for (i = 0; i < RATE_MAX_TRACKED_IPS + 10u; i++) {
        uint32_t ip = htonl(0x0A000001u + i);
        CHECK(rate_allow_udp(&rl, ip, 3000u + i) == 1);
    }

    printf("[PASS] rate_limit\n");
}

static void test_spectator(void) {
    battle_manager_t bm;
    room_t room;
    battle_session_t *b;
    uint32_t tok[5] = {0};
    spectator_slot_t *sp = NULL;
    player_input_pkt_t inp;
    int16_t orig_x;
    size_t i;

    battle_mgr_init(&bm);
    memset(&room, 0, sizeof(room));
    room.active = 1u;
    room.room_id = 42u;
    room.p1.user_id = 1u;
    room.p2.user_id = 2u;
    room.has_p2 = 1u;
    room.player_tokens[0] = 100u;
    room.player_tokens[1] = 101u;

    b = battle_start(&bm, &room, 0u, 1000u);
    CHECK(b != NULL);
    CHECK(battle_find_by_room(&bm, 42u) == b);

    /* Đấu sĩ không thể tự làm khán giả */
    CHECK(battle_add_spectator(b, 1u, 1000u, &tok[0]) == STATUS_ERR_BAD_STATE);

    /* Tối đa 4 khán giả */
    for (i = 0; i < MAX_SPECTATORS_PER_BATTLE; i++) {
        CHECK(battle_add_spectator(b, (uint32_t)(10u + i), 1000u, &tok[i]) == STATUS_OK);
        CHECK((tok[i] & SPECTATOR_TOKEN_BIT) != 0u);
    }
    /* Trùng user_id */
    CHECK(battle_add_spectator(b, 10u, 1000u, &tok[4]) == STATUS_ERR_BAD_STATE);
    /* Khán giả thứ 5 bị từ chối */
    CHECK(battle_add_spectator(b, 99u, 1000u, &tok[4]) == STATUS_ERR_SPEC_FULL);

    /* Handshake khán giả gắn udp_bound, không ảnh hưởng players[] */
    send_udp(&bm, 7000, OP_UDP_HANDSHAKE, tok[0], NULL, 0, 1100u);
    CHECK(battle_find_spectator_by_token(&bm, tok[0], &sp) == b && sp != NULL && sp->udp_bound == 1u);

    /* Khán giả gửi INPUT phải bị bỏ qua hoàn toàn */
    orig_x = b->players[0].pos_x;
    memset(&inp, 0, sizeof(inp));
    inp.buttons = BTN_RIGHT;
    send_udp(&bm, 7000, OP_UDP_INPUT, tok[0], (const uint8_t *)&inp, sizeof(inp), 1150u);
    battle_tick(b, 1200u);
    CHECK(b->players[0].pos_x == orig_x && b->players[0].buttons_held == 0u);

    /* Khán giả timeout UDP không làm trận kết thúc */
    send_udp(&bm, 4000, OP_UDP_HANDSHAKE, 100u, NULL, 0, 3500u);
    send_udp(&bm, 4001, OP_UDP_HANDSHAKE, 101u, NULL, 0, 3500u);
    battle_tick(b, 1100u + UDP_TIMEOUT_MS + 10u);
    CHECK(!b->finished);
    CHECK(sp->udp_bound == 0u);

    /* Rời xem trả lại khe trống */
    battle_remove_spectator(&bm, 10u);
    CHECK(battle_add_spectator(b, 99u, 4200u, &tok[4]) == STATUS_OK);
    battle_remove(b);
    printf("[PASS] spectator\n");
}

static void test_matchmaking(void) {
    mm_queue_t q;
    mm_pair_t pair;

    mm_init(&q);
    CHECK(mm_allowed_diff(0u) == 100);
    CHECK(mm_allowed_diff(4000u) == 200);
    CHECK(mm_allowed_diff(30000u) == 500);

    /* Chống tham gia trùng & tham số sai */
    CHECK(mm_enqueue(&q, 1u, 1000, "p1", (uint8_t)MM_MAP_ANY, 0u, 1000u) == STATUS_OK);
    CHECK(mm_enqueue(&q, 1u, 1000, "p1", (uint8_t)MM_MAP_ANY, 0u, 1000u) == STATUS_ERR_BAD_STATE);
    CHECK(mm_enqueue(&q, 2u, 1400, "p2", (uint8_t)MM_MAP_ANY, 0u, 1000u) == STATUS_OK);
    /* Chênh 400 > 100 -> chưa ghép */
    CHECK(mm_try_match(&q, 1000u, &pair) == 0);

    /* Thêm p3 (1050) -> ghép p1 (1000) với p3 (1050) */
    CHECK(mm_enqueue(&q, 3u, 1050, "p3", (uint8_t)MAP_VOLCANO_LAVA, 0u, 1000u) == STATUS_OK);
    CHECK(mm_try_match(&q, 1000u, &pair) == 1);
    CHECK((pair.a.user_id == 1u && pair.b.user_id == 3u) ||
          (pair.a.user_id == 3u && pair.b.user_id == 1u));
    CHECK(pair.resolved_map_id == MAP_VOLCANO_LAVA);

    /* Chờ 16 giây -> biên độ nới lên 500 -> ghép p2 (1400) với p4 (1000) */
    CHECK(mm_enqueue(&q, 4u, 1000, "p4", (uint8_t)MM_MAP_ANY, 0u, 1000u) == STATUS_OK);
    CHECK(mm_try_match(&q, 1000u, &pair) == 0);
    CHECK(mm_try_match(&q, 17000u, &pair) == 1);
    CHECK((pair.a.user_id == 2u && pair.b.user_id == 4u) ||
          (pair.a.user_id == 4u && pair.b.user_id == 2u));

    /* Hủy hàng đợi */
    CHECK(mm_enqueue(&q, 5u, 1200, "p5", (uint8_t)MM_MAP_ANY, 0u, 20000u) == STATUS_OK);
    CHECK(mm_remove(&q, 5u) == 1);
    CHECK(mm_remove(&q, 5u) == 0);

    printf("[PASS] matchmaking\n");
}

static void test_reconnect(void) {
    battle_manager_t bm;
    room_t room;
    battle_session_t *b;
    uint8_t slot = 99u;
    uint32_t old_tok, new_tok = 0u;
    uint32_t saved_ticks;
    player_input_pkt_t inp;
    int16_t orig_x;

    battle_mgr_init(&bm);
    memset(&room, 0, sizeof(room));
    room.active = 1u;
    room.room_id = 77u;
    room.p1.user_id = 1u;
    room.p2.user_id = 2u;
    room.has_p2 = 1u;
    room.player_tokens[0] = 500u;
    room.player_tokens[1] = 501u;

    b = battle_start(&bm, &room, 0u, 1000u);
    CHECK(b != NULL);
    battle_set_grace_ms(b, 5000u);
    send_udp(&bm, 5000, OP_UDP_HANDSHAKE, 500u, NULL, 0, 1000u);
    send_udp(&bm, 5001, OP_UDP_HANDSHAKE, 501u, NULL, 0, 1000u);
    battle_tick(b, 1016u);
    saved_ticks = b->battle_elapsed_ticks;
    orig_x = b->players[0].pos_x;

    /* Tạm dừng P2 */
    CHECK(battle_pause_player(b, 2u, 2000u, &slot) == 1 && slot == 1u);
    CHECK(b->paused_mask == 2u && b->players[1].udp_bound == 0u);
    /* Tạm dừng lại lần 2 trả 0 */
    CHECK(battle_pause_player(b, 2u, 2100u, &slot) == 0);

    /* Khi tạm dừng: INPUT của P1 bị bỏ qua, elapsed_ticks đóng băng, P1 không bị timeout UDP */
    memset(&inp, 0, sizeof(inp));
    inp.buttons = BTN_RIGHT;
    send_udp(&bm, 5000, OP_UDP_INPUT, 500u, (const uint8_t *)&inp, sizeof(inp), 2500u);
    battle_tick(b, 6000u); /* đã qua 4s > UDP_TIMEOUT 3s nhưng < grace 5s */
    CHECK(!b->finished);
    CHECK(b->battle_elapsed_ticks == saved_ticks);
    CHECK(b->players[0].pos_x == orig_x);

    /* Sai token -> STATUS_ERR_NO_RECON */
    old_tok = b->players[1].session_token;
    CHECK(battle_resume_player(b, 2u, 999999u, 0u, 6100u, &slot, &new_tok) == STATUS_ERR_NO_RECON);
    /* Đúng token -> sinh token mới, gỡ paused_mask */
    CHECK(battle_resume_player(b, 2u, old_tok, 0u, 6100u, &slot, &new_tok) == STATUS_OK);
    CHECK(slot == 1u && new_tok != 0u && new_tok != old_tok && (new_tok & SPECTATOR_TOKEN_BIT) == 0u);
    CHECK(b->paused_mask == 0u);
    CHECK(b->players[1].session_token == new_tok);

    /* Token cũ hết hiệu lực */
    send_udp(&bm, 5001, OP_UDP_HANDSHAKE, old_tok, NULL, 0, 6200u);
    CHECK(b->players[1].udp_bound == 0u);
    /* Token mới handshake được */
    send_udp(&bm, 5002, OP_UDP_HANDSHAKE, new_tok, NULL, 0, 6200u);
    CHECK(b->players[1].udp_bound == 1u);

    /* Tạm dừng và quá hạn grace -> END_REASON_DISCONNECT, P1 thắng */
    CHECK(battle_pause_player(b, 2u, 7000u, &slot) == 1);
    battle_tick(b, 12000u);
    CHECK(b->finished && b->end_reason == END_REASON_DISCONNECT && b->winner_user_id == 1u);

    battle_remove(b);
    printf("[PASS] reconnect\n");
}

static void test_replay(void) {
    const char *dir = "/tmp/bkpvp_unit_replays";
    replay_recorder_t rec;
    world_snapshot_pkt_t snap;
    tcp_replay_info_t items[4];
    size_t n;
    uint32_t total_bytes = 0u, total_chunks = 0u;
    FILE *fp;
    uint32_t i;

    memset(&rec, 0, sizeof(rec));
    CHECK(replay_ensure_dir(dir) == 0);
    CHECK(replay_rec_start(&rec, dir, 7u, MAP_VOLCANO_LAVA, MODE_DOUBLE_DAMAGE) == 0);
    for (i = 1u; i <= 500u; i++) {
        memset(&snap, 0, sizeof(snap));
        snap.server_tick = htonl(i);
        snap.map_id = MAP_VOLCANO_LAVA;
        snap.mode_flags = MODE_DOUBLE_DAMAGE;
        replay_rec_append(&rec, &snap);
    }
    replay_rec_finish(&rec);
    CHECK(rec.fp == NULL);

    n = replay_list_dir(dir, items, 4u);
    CHECK(n >= 1u);
    CHECK(ntohl(items[0].match_id) == 7u);
    CHECK(ntohl(items[0].frame_count) == 500u);
    CHECK(ntohl(items[0].total_bytes) == 16u + 500u * 64u);

    fp = replay_open_download(dir, 7u, &total_bytes, &total_chunks);
    CHECK(fp != NULL);
    CHECK(total_bytes == 16u + 500u * 64u);
    CHECK(total_chunks == 2u);
    fclose(fp);

    CHECK(replay_open_download(dir, 99999u, &total_bytes, &total_chunks) == NULL);
    remove("/tmp/bkpvp_unit_replays/match_7.rep");
    printf("[PASS] replay\n");
}

int main(void) {
    test_utils();
    test_net_tcp();
    test_room();
    test_map_mode();
    test_elo();
    test_game_session();
    test_rate_limit();
    test_spectator();
    test_matchmaking();
    test_reconnect();
    test_replay();
    printf("ALL TESTS PASSED (%d checks)\n", g_checks);
    return 0;
}
