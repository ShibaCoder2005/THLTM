package net;

/**
 * Protocol - hằng số giao thức phía client, CHÉP TAY từ protocol/protocol.h.
 * <pre>
 *    protocol.h  ═══ sửa ở đây ═══▶  phải sửa theo: Protocol.java, PacketCodec.java
 *                 (không có kiểm tra tự động; lệch nhau sẽ chỉ lộ ra khi chạy)
 * </pre>
 * Mọi số nhiều byte trên dây là BIG-ENDIAN.
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    - Protocol           chặn tạo đối tượng (lớp chỉ có hằng số và hàm static)
 *    + directionToString  mã hướng sang chữ
 *    + rankTier           Elo sang tên hạng
 *    + emoteText          mã biểu cảm sang chữ
 *    + statusMessage      mã STATUS_* sang câu thông báo
 *    + endReasonText      lý do kết thúc trận sang chữ
 *    + modeSummary        cờ chế độ sang chữ
 *    + mapName            mã bản đồ sang tên
 * </pre>
 */
public final class Protocol {
    private Protocol() {
    }

    public static final int TCP_PORT_DEFAULT = 5500;
    public static final int UDP_PORT_DEFAULT = 5501;
    public static final int DISCOVERY_PORT_DEFAULT = 5502;
    public static final int DISCOVERY_VERSION = 1;
    public static final int DISCOVERY_FLAG_TLS = 1 << 0;

    public static final int TCP_MAGIC = 0xAA;
    public static final int UDP_MAGIC = 0x55;

    public static final int TCP_HEADER_LEN = 8;
    public static final int UDP_HEADER_LEN = 8;

    public static final int MAX_TCP_PAYLOAD = 65536;
    public static final int MAX_UDP_PACKET = 512;

    public static final int MAX_USERNAME_LEN = 32;
    public static final int MIN_USERNAME_CHARS = 3;
    public static final int MAX_USERNAME_CHARS = 20;
    public static final int PASSWORD_HASH_LEN = 64;
    public static final int MAX_ROOM_NAME_LEN = 32;
    public static final int MIN_ROOM_NAME_CHARS = 3;
    public static final int ROOM_READY_PAYLOAD_LEN = 1;
    public static final int MAX_CHAT_MSG_LEN = 256;
    public static final int CHAT_MSG_WIRE_LEN = 290;
    public static final int LOBBY_CHAT_HISTORY_MAX = 30;

    public static final int MAX_ROOMS = 20;
    public static final int MAX_SPECTATORS_PER_BATTLE = 4;
    public static final int SLOT_SPECTATOR = 0xFF;
    public static final int REPLAY_CHUNK_MAX = 16384;
    public static final int MAX_PROJECTILES = 4;
    public static final int STICKY_LATCH_FRAMES = 3;
    public static final int HEARTBEAT_INTERVAL_MS = 500;
    public static final int PING_INTERVAL_MS = 1000;

    /* Hằng số gameplay */
    public static final int ARENA_COLS = 20;
    public static final int ARENA_ROWS = 12;
    public static final int TILE_SIZE = 64;
    public static final int FIGHTER_MAX_HP = 80;
    public static final int MAP_ARENA_CLASSIC = 0;
    public static final int MAP_VOLCANO_LAVA = 1;
    public static final int MAP_ANY = 0xFF;
    public static final int TILE_LAVA_ID = 4;

    public static final int MODE_STANDARD = 0x00;
    public static final int MODE_SUDDEN_DEATH = 0x01;
    public static final int MODE_DOUBLE_DAMAGE = 0x02;
    public static final int SUDDEN_DEATH_SEC = 99;

    /* Hướng quay mặt */
    public static final int DIR_UP = 0;
    public static final int DIR_DOWN = 1;
    public static final int DIR_LEFT = 2;
    public static final int DIR_RIGHT = 3;

    /* Bitmask phím bấm */
    public static final int BTN_UP = 1 << 0;
    public static final int BTN_DOWN = 1 << 1;
    public static final int BTN_LEFT = 1 << 2;
    public static final int BTN_RIGHT = 1 << 3;
    public static final int BTN_ATTACK = 1 << 4;
    public static final int BTN_SKILL_F = 1 << 5;
    public static final int BTN_SKILL_I = 1 << 6;
    public static final int BTN_BLOCK = 1 << 7;

    /* Cờ trạng thái đấu sĩ */
    public static final int FSTATE_ALIVE = 1 << 0;
    public static final int FSTATE_ATTACKING = 1 << 1;
    public static final int FSTATE_BLOCKING = 1 << 2;
    public static final int FSTATE_DYING = 1 << 3;
    public static final int FSTATE_BURNING = 1 << 4;

    /* Loại đạn */
    public static final int PROJ_NONE = 0;
    public static final int PROJ_FIREBALL = 1;
    public static final int PROJ_PLASMA = 2;

    /* Trạng thái phòng */
    public static final int ROOM_WAITING = 0;
    public static final int ROOM_FULL = 1;
    public static final int ROOM_IN_BATTLE = 2;

    /* Lý do kết thúc trận */
    public static final int END_REASON_KO = 0;
    public static final int END_REASON_TIMEOUT = 1;
    public static final int END_REASON_SURRENDER = 2;
    public static final int END_REASON_DISCONNECT = 3;

    /* Biểu cảm */
    public static final int EMOTE_NONE = 0;
    public static final int EMOTE_YAY = 1;
    public static final int EMOTE_AW = 2;
    public static final int EMOTE_THANKS = 3;
    public static final int EMOTE_HAHAHA = 4;

    /* Mã trạng thái */
    public static final int STATUS_OK = 0;
    public static final int STATUS_ERR_INVALID = 1;
    public static final int STATUS_ERR_EXISTS = 2;
    public static final int STATUS_ERR_AUTH = 3;
    public static final int STATUS_ERR_ALREADY_ON = 4;
    public static final int STATUS_ERR_UNAUTHORIZED = 5;
    public static final int STATUS_ERR_ROOM_FULL = 6;
    public static final int STATUS_ERR_NOT_FOUND = 7;
    public static final int STATUS_ERR_BAD_STATE = 8;
    public static final int STATUS_ERR_INTERNAL = 9;
    public static final int STATUS_ERR_RATE_LIMIT = 10;
    public static final int STATUS_ERR_SPEC_FULL = 11;
    public static final int STATUS_ERR_NO_RECON = 12;

    /* Opcode TCP */
    public static final int OP_TCP_REGISTER_REQ = 0x01;
    public static final int OP_TCP_REGISTER_RESP = 0x02;
    public static final int OP_TCP_LOGIN_REQ = 0x03;
    public static final int OP_TCP_LOGIN_RESP = 0x04;
    public static final int OP_TCP_LOGOUT_REQ = 0x05;
    public static final int OP_TCP_LOGOUT_RESP = 0x06;
    public static final int OP_TCP_PING = 0x0E;
    public static final int OP_TCP_PONG = 0x0F;

    public static final int OP_TCP_ROOM_LIST_REQ = 0x10;
    public static final int OP_TCP_ROOM_LIST_RESP = 0x11;
    public static final int OP_TCP_ROOM_CREATE_REQ = 0x12;
    public static final int OP_TCP_ROOM_CREATE_RESP = 0x13;
    public static final int OP_TCP_ROOM_JOIN_REQ = 0x14;
    public static final int OP_TCP_ROOM_JOIN_RESP = 0x15;
    public static final int OP_TCP_ROOM_LEAVE_REQ = 0x16;
    public static final int OP_TCP_ROOM_UPDATE = 0x17;
    public static final int OP_TCP_ROOM_READY_REQ = 0x18;
    public static final int OP_TCP_GAME_START = 0x19;
    public static final int OP_TCP_SPECTATE_REQ = 0x1A;
    public static final int OP_TCP_SPECTATE_RESP = 0x1B;
    public static final int OP_TCP_SPECTATE_LEAVE_REQ = 0x1C;
    public static final int OP_TCP_QUEUE_JOIN_REQ = 0x20;
    public static final int OP_TCP_QUEUE_JOIN_RESP = 0x21;
    public static final int OP_TCP_QUEUE_LEAVE_REQ = 0x22;
    public static final int OP_TCP_QUEUE_LEAVE_RESP = 0x23;
    public static final int OP_TCP_MATCH_FOUND = 0x24;
    public static final int OP_TCP_RECONNECT_REQ = 0x26;
    public static final int OP_TCP_RECONNECT_RESP = 0x27;
    public static final int OP_TCP_MATCH_PAUSED = 0x28;
    public static final int OP_TCP_MATCH_RESUMED = 0x29;
    public static final int OP_TCP_REPLAY_LIST_REQ = 0x2A;
    public static final int OP_TCP_REPLAY_LIST_RESP = 0x2B;
    public static final int OP_TCP_REPLAY_DOWNLOAD_REQ = 0x2C;
    public static final int OP_TCP_REPLAY_META = 0x2D;
    public static final int OP_TCP_REPLAY_CHUNK = 0x2E;

    public static final int OP_TCP_SURRENDER_REQ = 0x30;
    public static final int OP_TCP_GAME_OVER = 0x31;
    public static final int OP_TCP_ELO_UPDATE = 0x32;
    public static final int OP_TCP_LEADERBOARD_REQ = 0x33;
    public static final int OP_TCP_LEADERBOARD_RESP = 0x34;
    public static final int OP_TCP_CHAT_MSG = 0x35;

    /* Opcode UDP */
    public static final int OP_UDP_HANDSHAKE = 0x40;
    public static final int OP_UDP_HANDSHAKE_ACK = 0x41;
    public static final int OP_UDP_INPUT = 0x42;
    public static final int OP_UDP_SNAPSHOT = 0x43;
    public static final int OP_UDP_HEARTBEAT = 0x44;
    public static final int OP_UDP_EMOTE = 0x45;
    public static final int OP_UDP_PING = 0x46;
    public static final int OP_UDP_PONG = 0x47;

    /* Các hàm đổi mã số thành chữ để hiển thị */
    public static String directionToString(int dir) {
        return switch (dir) {
            case DIR_UP -> "up";
            case DIR_DOWN -> "down";
            case DIR_LEFT -> "left";
            case DIR_RIGHT -> "right";
            default -> "down";
        };
    }

    /* <900 Bronze | 900 Silver | 1100 Gold | 1300 Platinum | 1500 Diamond | 1700+ Master */
    public static String rankTier(int elo) {
        if (elo < 900) {
            return "Bronze";
        }
        if (elo < 1100) {
            return "Silver";
        }
        if (elo < 1300) {
            return "Gold";
        }
        if (elo < 1500) {
            return "Platinum";
        }
        if (elo < 1700) {
            return "Diamond";
        }
        return "Master";
    }

    public static String emoteText(int emoteId) {
        return switch (emoteId) {
            case EMOTE_YAY -> "(YAY!)";
            case EMOTE_AW -> "(AW...)";
            case EMOTE_THANKS -> "(THANKS~)";
            case EMOTE_HAHAHA -> "(HAHAHA)";
            default -> "";
        };
    }

    public static String statusMessage(int status) {
        return switch (status) {
            case STATUS_OK -> "Thanh cong";
            case STATUS_ERR_INVALID -> "Du lieu khong hop le";
            case STATUS_ERR_EXISTS -> "Ten da ton tai";
            case STATUS_ERR_AUTH -> "Sai ten dang nhap hoac mat khau";
            case STATUS_ERR_ALREADY_ON -> "Tai khoan dang dang nhap o noi khac";
            case STATUS_ERR_UNAUTHORIZED -> "Chua dang nhap";
            case STATUS_ERR_ROOM_FULL -> "Phong da day hoac server du 20 phong";
            case STATUS_ERR_NOT_FOUND -> "Khong tim thay phong / tai khoan";
            case STATUS_ERR_BAD_STATE -> "Thao tac khong hop le o trang thai hien tai";
            case STATUS_ERR_RATE_LIMIT -> "Gui qua nhanh, vui long thu lai sau";
            case STATUS_ERR_SPEC_FULL -> "Tran dau da du 4 khan gia";
            case STATUS_ERR_NO_RECON -> "Khong tim thay tran tam dung hoac token sai";
            default -> "Loi noi bo server";
        };
    }

    public static String endReasonText(int reason) {
        return switch (reason) {
            case END_REASON_KO -> "K.O.";
            case END_REASON_TIMEOUT -> "Het gio (Sudden Death)";
            case END_REASON_SURRENDER -> "Dau hang";
            case END_REASON_DISCONNECT -> "Doi thu mat ket noi";
            default -> "Ket thuc";
        };
    }

    public static String modeSummary(int modeFlags) {
        StringBuilder sb = new StringBuilder();
        if ((modeFlags & MODE_SUDDEN_DEATH) != 0) {
            sb.append("Sudden Death 99s");
        }
        if ((modeFlags & MODE_DOUBLE_DAMAGE) != 0) {
            if (!sb.isEmpty()) {
                sb.append(" + ");
            }
            sb.append("x2 Damage");
        }
        return sb.isEmpty() ? "Standard" : sb.toString();
    }

    public static String mapName(int mapId) {
        return mapId == MAP_VOLCANO_LAVA ? "Volcano Lava" : "Classic Arena";
    }
}
