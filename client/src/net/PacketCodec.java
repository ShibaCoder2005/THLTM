package net;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.List;

import net.PacketModels.ChatMessage;
import net.PacketModels.EloUpdate;
import net.PacketModels.FighterState;
import net.PacketModels.GameOver;
import net.PacketModels.GameStart;
import net.PacketModels.LeaderboardEntry;
import net.PacketModels.LoginResp;
import net.PacketModels.ProjectileState;
import net.PacketModels.RoomInfo;
import net.PacketModels.RoomUpdate;
import net.PacketModels.WorldSnapshot;

/**
 * PacketCodec - đổi qua lại giữa byte trên dây và đối tượng Java (BIG_ENDIAN).
 * <pre>
 *    đối tượng Java ──encode...()──▶ byte[] ──▶ server
 *    đối tượng Java ◀──decode...()── byte[] ◀── server
 *
 *  Thứ tự đọc/ghi từng trường phải y hệt struct trong protocol/protocol.h.
 *  ByteBuffer đọc tuần tự: đổi chỗ 2 dòng get() là sai cả gói.
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *      - PacketCodec          chặn tạo đối tượng (lớp chỉ có hàm static)
 *
 *    [1] Băm mật khẩu và chuỗi cố định
 *      + sha256Hex            băm mật khẩu thành 64 ký tự hex
 *      + padString            chuỗi sang mảng byte cố định
 *      + readCString          mảng byte cố định sang chuỗi
 *      - wrapBe               bọc mảng byte để đọc theo big-endian
 *
 *    [2] TCP: encode = gửi, decode = nhận
 *      + encodeTcpHeader      header 8 byte
 *      + encodeAuthReq        đăng ký, đăng nhập
 *      + decodeLoginResp      hồ sơ người chơi
 *      + encodeRoomCreateReq  yêu cầu tạo phòng
 *      + encodeRoomId         mã phòng
 *      + decodeRoomId         mã phòng (hiện chưa nơi nào gọi)
 *      + encodeReadyReq       cờ Ready
 *      + decodeRoomList       danh sách phòng
 *      + decodeRoomUpdate     trạng thái phòng
 *      + decodeGameStart      token, cổng UDP, vị trí P1/P2
 *      + decodeGameOver       kết quả trận
 *      + decodeEloUpdate      Elo cũ, mới, chênh lệch
 *      + decodeLeaderboard    bảng xếp hạng
 *      + encodeChatMsg        tin chat 290 byte
 *      + decodeChatMsg        tin chat
 *
 *    [3] UDP
 *      + encodeUdpHandshake   gói HANDSHAKE
 *      + encodeUdpInput       gói phím bấm
 *      + encodeUdpHeartbeat   gói HEARTBEAT (hiện chưa nơi nào gọi)
 *      + encodeUdpEmote       gói biểu cảm
 *      + encodeUdpPing        gói đo độ trễ
 *      - decodeFighter        12 byte của một đấu sĩ
 *      + decodeWorldSnapshot  snapshot 64 byte
 * </pre>
 */
public final class PacketCodec {
    private PacketCodec() {
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [1] BĂM MẬT KHẨU VÀ CHUỖI CỐ ĐỊNH
     * ══════════════════════════════════════════════════════════════════════════ */

    /* Mật khẩu được băm ngay tại client; server chỉ thấy 64 ký tự hex */
    public static String sha256Hex(String plain) {
        try {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            byte[] digest = md.digest(plain.getBytes(StandardCharsets.UTF_8));
            StringBuilder sb = new StringBuilder(digest.length * 2);
            for (byte b : digest) {
                sb.append(String.format("%02x", b & 0xFF));
            }
            return sb.toString();
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException("SHA-256 unavailable", e);
        }
    }

    /* Chuỗi -> mảng cố định, đệm 0; luôn chừa 1 byte 0 kết thúc */
    public static byte[] padString(String text, int size) {
        byte[] out = new byte[size];
        if (text == null || size <= 0) {
            return out;
        }
        byte[] raw = text.getBytes(StandardCharsets.UTF_8);
        int copyLen = Math.min(raw.length, size - 1);
        System.arraycopy(raw, 0, out, 0, copyLen);
        return out;
    }

    public static String readCString(ByteBuffer buf, int size) {
        byte[] raw = new byte[size];
        buf.get(raw);
        int len = 0;
        while (len < size && raw[len] != 0) {
            len++;
        }
        return new String(raw, 0, len, StandardCharsets.UTF_8);
    }

    private static ByteBuffer wrapBe(byte[] data) {
        return ByteBuffer.wrap(data).order(ByteOrder.BIG_ENDIAN);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [2] TCP: header và payload
     * ══════════════════════════════════════════════════════════════════════════ */

    /* [magic 1][opcode 1][status 1][seq 1][length 4] */
    public static byte[] encodeTcpHeader(int opcode, int status, int seq, int payloadLen) {
        ByteBuffer buf = ByteBuffer.allocate(Protocol.TCP_HEADER_LEN).order(ByteOrder.BIG_ENDIAN);
        buf.put((byte) Protocol.TCP_MAGIC);
        buf.put((byte) opcode);
        buf.put((byte) status);
        buf.put((byte) (seq & 0xFF));
        buf.putInt(payloadLen);
        return buf.array();
    }

    public static byte[] encodeAuthReq(String username, String plainPassword) {
        String hashHex = sha256Hex(plainPassword);
        ByteBuffer buf = ByteBuffer.allocate(Protocol.MAX_USERNAME_LEN + Protocol.PASSWORD_HASH_LEN)
                .order(ByteOrder.BIG_ENDIAN);
        buf.put(padString(username, Protocol.MAX_USERNAME_LEN));
        buf.put(hashHex.getBytes(StandardCharsets.US_ASCII));
        return buf.array();
    }

    public static LoginResp decodeLoginResp(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        int userId = buf.getInt();
        int elo = buf.getInt();
        int wins = buf.getInt();
        int losses = buf.getInt();
        String username = readCString(buf, Protocol.MAX_USERNAME_LEN);
        return new LoginResp(userId, elo, wins, losses, username);
    }

    public static byte[] encodeRoomCreateReq(String roomName, int mapId, int modeFlags) {
        ByteBuffer buf = ByteBuffer.allocate(36).order(ByteOrder.BIG_ENDIAN);
        buf.put(padString(roomName, Protocol.MAX_ROOM_NAME_LEN));
        buf.put((byte) mapId);
        buf.put((byte) modeFlags);
        buf.put((byte) 0);
        buf.put((byte) 0);
        return buf.array();
    }

    public static byte[] encodeRoomId(int roomId) {
        return ByteBuffer.allocate(4).order(ByteOrder.BIG_ENDIAN).putInt(roomId).array();
    }

    public static byte[] encodeReconnectReq(int sessionToken) {
        return ByteBuffer.allocate(4).order(ByteOrder.BIG_ENDIAN).putInt(sessionToken).array();
    }

    public static byte[] encodeReplayDownloadReq(int matchId) {
        return ByteBuffer.allocate(4).order(ByteOrder.BIG_ENDIAN).putInt(matchId).array();
    }

    public static List<PacketModels.ReplayInfo> decodeReplayList(byte[] payload) {
        List<PacketModels.ReplayInfo> list = new ArrayList<>();
        if (payload.length < 2) {
            return list;
        }
        ByteBuffer buf = wrapBe(payload);
        int count = buf.getShort() & 0xFFFF;
        for (int i = 0; i < count && buf.remaining() >= 16; i++) {
            int matchId = buf.getInt();
            int mapId = buf.get() & 0xFF;
            int modeFlags = buf.get() & 0xFF;
            buf.getShort(); // reserved
            int frameCount = buf.getInt();
            int totalBytes = buf.getInt();
            list.add(new PacketModels.ReplayInfo(matchId, mapId, modeFlags, frameCount, totalBytes));
        }
        return list;
    }

    public static PacketModels.ReplayMeta decodeReplayMeta(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        return new PacketModels.ReplayMeta(buf.getInt(), buf.getInt(), buf.getInt());
    }

    public static PacketModels.ReplayChunk decodeReplayChunk(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        int chunkIdx = buf.getInt();
        int dataLen = buf.getInt();
        byte[] data = new byte[Math.max(0, Math.min(dataLen, buf.remaining()))];
        buf.get(data);
        return new PacketModels.ReplayChunk(chunkIdx, data);
    }

    public static int decodeRoomId(byte[] payload) {
        return wrapBe(payload).getInt();
    }

    public static byte[] encodeReadyReq(boolean ready) {
        return new byte[] { (byte) (ready ? 1 : 0) };
    }

    public static byte[] encodeQueueJoinReq(int mapPref, int modeFlags) {
        return new byte[] { (byte) (mapPref & 0xFF), (byte) (modeFlags & 0xFF), 0, 0 };
    }

    public static PacketModels.MatchFound decodeMatchFound(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        int roomId = buf.getInt();
        String opp = readCString(buf, Protocol.MAX_USERNAME_LEN);
        return new PacketModels.MatchFound(roomId, opp);
    }

    public static List<RoomInfo> decodeRoomList(byte[] payload) {
        List<RoomInfo> list = new ArrayList<>();
        if (payload.length < 2) {
            return list;
        }
        ByteBuffer buf = wrapBe(payload);
        int count = buf.getShort() & 0xFFFF;
        for (int i = 0; i < count && buf.remaining() >= 40; i++) {
            int roomId = buf.getInt();
            String roomName = readCString(buf, Protocol.MAX_ROOM_NAME_LEN);
            int playerCount = buf.get() & 0xFF;
            int status = buf.get() & 0xFF;
            int mapId = buf.get() & 0xFF;
            int modeFlags = buf.get() & 0xFF;
            list.add(new RoomInfo(roomId, roomName, playerCount, status, mapId, modeFlags));
        }
        return list;
    }

    public static RoomUpdate decodeRoomUpdate(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        int roomId = buf.getInt();
        String roomName = readCString(buf, Protocol.MAX_ROOM_NAME_LEN);
        int mapId = buf.get() & 0xFF;
        int modeFlags = buf.get() & 0xFF;
        boolean p1Ready = (buf.get() & 0xFF) != 0;
        boolean p2Ready = (buf.get() & 0xFF) != 0;
        int p1UserId = buf.getInt();
        int p2UserId = buf.getInt();
        int p1Elo = buf.getInt();
        int p2Elo = buf.getInt();
        String p1Name = readCString(buf, Protocol.MAX_USERNAME_LEN);
        String p2Name = readCString(buf, Protocol.MAX_USERNAME_LEN);
        return new RoomUpdate(roomId, roomName, mapId, modeFlags,
                p1Ready, p2Ready, p1UserId, p2UserId, p1Elo, p2Elo, p1Name, p2Name);
    }

    public static GameStart decodeGameStart(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        int token = buf.getInt();
        int roomId = buf.getInt();
        int udpPort = buf.getShort() & 0xFFFF;
        int yourSlot = buf.get() & 0xFF;
        int mapId = buf.get() & 0xFF;
        int modeFlags = buf.get() & 0xFF;
        int countdownSec = buf.get() & 0xFF;
        return new GameStart(token, roomId, udpPort, yourSlot, mapId, modeFlags, countdownSec);
    }

    public static GameOver decodeGameOver(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        int winnerUserId = buf.getInt();
        int reason = buf.get() & 0xFF;
        int p1Hp = buf.get() & 0xFF;
        int p2Hp = buf.get() & 0xFF;
        return new GameOver(winnerUserId, reason, p1Hp, p2Hp);
    }

    public static EloUpdate decodeEloUpdate(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        return new EloUpdate(buf.getInt(), buf.getInt(), buf.getInt());
    }

    public static List<LeaderboardEntry> decodeLeaderboard(byte[] payload) {
        List<LeaderboardEntry> list = new ArrayList<>();
        if (payload.length < 2) {
            return list;
        }
        ByteBuffer buf = wrapBe(payload);
        int count = buf.getShort() & 0xFFFF;
        for (int i = 0; i < count && buf.remaining() >= 48; i++) {
            int userId = buf.getInt();
            int elo = buf.getInt();
            int wins = buf.getInt();
            int losses = buf.getInt();
            String username = readCString(buf, Protocol.MAX_USERNAME_LEN);
            list.add(new LeaderboardEntry(userId, elo, wins, losses, username));
        }
        return list;
    }

    public static byte[] encodeChatMsg(String sender, String text) {
        byte[] textBytes = (text == null ? "" : text).getBytes(StandardCharsets.UTF_8);
        int msgLen = Math.min(textBytes.length, Protocol.MAX_CHAT_MSG_LEN);
        ByteBuffer buf = ByteBuffer.allocate(Protocol.CHAT_MSG_WIRE_LEN).order(ByteOrder.BIG_ENDIAN);
        buf.put(padString(sender, Protocol.MAX_USERNAME_LEN));
        buf.putShort((short) msgLen);
        byte[] paddedText = new byte[Protocol.MAX_CHAT_MSG_LEN];
        System.arraycopy(textBytes, 0, paddedText, 0, msgLen);
        buf.put(paddedText);
        return buf.array();
    }

    public static ChatMessage decodeChatMsg(byte[] payload) {
        ByteBuffer buf = wrapBe(payload);
        String sender = readCString(buf, Protocol.MAX_USERNAME_LEN);
        int msgLen = buf.getShort() & 0xFFFF;
        if (msgLen > Protocol.MAX_CHAT_MSG_LEN) {
            msgLen = Protocol.MAX_CHAT_MSG_LEN;
        }
        byte[] textBytes = new byte[Protocol.MAX_CHAT_MSG_LEN];
        buf.get(textBytes);
        String text = new String(textBytes, 0, msgLen, StandardCharsets.UTF_8);
        return new ChatMessage(sender, text);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [3] UDP: mỗi gói = [0x55][opcode][seq 2][token 4] + payload
     * ══════════════════════════════════════════════════════════════════════════ */

    /* payload 1 byte slot (server bỏ qua, slot do token quyết định) */
    public static byte[] encodeUdpHandshake(int seq, int sessionToken, int slot) {
        ByteBuffer buf = ByteBuffer.allocate(Protocol.UDP_HEADER_LEN + 1).order(ByteOrder.BIG_ENDIAN);
        buf.put((byte) Protocol.UDP_MAGIC);
        buf.put((byte) Protocol.OP_UDP_HANDSHAKE);
        buf.putShort((short) (seq & 0xFFFF));
        buf.putInt(sessionToken);
        buf.put((byte) (slot & 0xFF));
        return buf.array();
    }

    public static byte[] encodeUdpInput(int seq, int sessionToken, int clientFrame, int buttons, int emoteId) {
        ByteBuffer buf = ByteBuffer.allocate(Protocol.UDP_HEADER_LEN + 8).order(ByteOrder.BIG_ENDIAN);
        buf.put((byte) Protocol.UDP_MAGIC);
        buf.put((byte) Protocol.OP_UDP_INPUT);
        buf.putShort((short) (seq & 0xFFFF));
        buf.putInt(sessionToken);
        buf.putInt(clientFrame);
        buf.put((byte) (buttons & 0xFF));
        buf.put((byte) (emoteId & 0xFF));
        buf.putShort((short) 0);
        return buf.array();
    }

    public static byte[] encodeUdpHeartbeat(int seq, int sessionToken) {
        ByteBuffer buf = ByteBuffer.allocate(Protocol.UDP_HEADER_LEN).order(ByteOrder.BIG_ENDIAN);
        buf.put((byte) Protocol.UDP_MAGIC);
        buf.put((byte) Protocol.OP_UDP_HEARTBEAT);
        buf.putShort((short) (seq & 0xFFFF));
        buf.putInt(sessionToken);
        return buf.array();
    }

    public static byte[] encodeUdpEmote(int seq, int sessionToken, int emoteId) {
        ByteBuffer buf = ByteBuffer.allocate(Protocol.UDP_HEADER_LEN + 1).order(ByteOrder.BIG_ENDIAN);
        buf.put((byte) Protocol.UDP_MAGIC);
        buf.put((byte) Protocol.OP_UDP_EMOTE);
        buf.putShort((short) (seq & 0xFFFF));
        buf.putInt(sessionToken);
        buf.put((byte) (emoteId & 0xFF));
        return buf.array();
    }

    public static byte[] encodeUdpPing(int seq, int sessionToken, long sendMs) {
        ByteBuffer buf = ByteBuffer.allocate(Protocol.UDP_HEADER_LEN + 8).order(ByteOrder.BIG_ENDIAN);
        buf.put((byte) Protocol.UDP_MAGIC);
        buf.put((byte) Protocol.OP_UDP_PING);
        buf.putShort((short) (seq & 0xFFFF));
        buf.putInt(sessionToken);
        buf.putLong(sendMs);
        return buf.array();
    }

    private static FighterState decodeFighter(ByteBuffer buf) {
        int posX = buf.getShort();
        int posY = buf.getShort();
        int hp = buf.get() & 0xFF;
        int direction = buf.get() & 0xFF;
        int stateFlags = buf.get() & 0xFF;
        int spriteNum = buf.get() & 0xFF;
        int attackCounter = buf.get() & 0xFF;
        int skillCooldown = buf.get() & 0xFF;
        int emoteId = buf.get() & 0xFF;
        buf.get(); // dự trữ
        return new FighterState(posX, posY, hp, direction, stateFlags,
                spriteNum, attackCounter, skillCooldown, emoteId);
    }

    /* 64 byte: tick 4 | remaining 2 | map 1 | mode 1 | P1 12 | P2 12 | 4 đạn x 8 */
    public static WorldSnapshot decodeWorldSnapshot(int seq, byte[] data, int offset, int length) {
        if (length != 64) {
            return null;
        }
        ByteBuffer buf = ByteBuffer.wrap(data, offset, length).order(ByteOrder.BIG_ENDIAN);
        long serverTick = buf.getInt() & 0xFFFFFFFFL;
        int remainingSec = buf.getShort() & 0xFFFF;
        int mapId = buf.get() & 0xFF;
        int modeFlags = buf.get() & 0xFF;
        FighterState p1 = decodeFighter(buf);
        FighterState p2 = decodeFighter(buf);
        ProjectileState[] projs = new ProjectileState[Protocol.MAX_PROJECTILES];
        for (int i = 0; i < Protocol.MAX_PROJECTILES; i++) {
            boolean active = (buf.get() & 0xFF) != 0;
            int owner = buf.get() & 0xFF;
            int projType = buf.get() & 0xFF;
            int dir = buf.get() & 0xFF;
            int px = buf.getShort();
            int py = buf.getShort();
            projs[i] = new ProjectileState(active, owner, projType, dir, px, py);
        }
        return new WorldSnapshot(seq, serverTick, remainingSec, mapId, modeFlags, p1, p2, projs);
    }
}
