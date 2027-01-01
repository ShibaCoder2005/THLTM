package net;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;

import javax.swing.SwingUtilities;

import net.PacketModels.ChatMessage;
import net.PacketModels.EloUpdate;
import net.PacketModels.GameOver;
import net.PacketModels.GameStart;
import net.PacketModels.LeaderboardEntry;
import net.PacketModels.LoginResp;
import net.PacketModels.RoomInfo;
import net.PacketModels.RoomUpdate;
import net.PacketModels.TcpFrame;
import net.PacketModels.WorldSnapshot;

/**
 * OnlineClientManager - cầu nối giữa giao diện và hai kênh mạng.
 * <pre>
 *    Main / GamePanel ──gọi──▶ OnlineClientManager ──▶ TcpClient (đăng nhập, phòng, chat)
 *           ▲                          │          └──▶ UdpClient (chỉ sống trong trận)
 *           └──── Listener.on...() ────┘
 *
 *  Mô hình luồng
 *    "bkpvp-tcp-reader"  ─▶ handleTcpFrame ─▶ SwingUtilities.invokeLater ─▶ Swing EDT
 *    "bkpvp-udp-reader"  ─▶ onSnapshot      (KHÔNG qua EDT: chỉ gán một biến volatile)
 *    game thread         ─▶ sendInputTick 60 lần/giây
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    Kết nối và thông tin hiện tại
 *      + OnlineClientManager  ghi nhớ nơi nhận sự kiện
 *      + connect              mở kết nối TCP
 *      + isConnected          TCP còn kết nối không
 *      + getCurrentUser       người chơi đang đăng nhập
 *      + getCurrentRoom       phòng đang ở
 *      + getCurrentMatch      trận đang đấu (hiện chưa nơi nào gọi)
 *      + getPingMs            độ trễ gần nhất
 *
 *    [1] Lệnh gửi lên server (TCP)
 *      + register             đăng ký
 *      + login                đăng nhập
 *      + logout               đăng xuất
 *      + requestRoomList      xin danh sách phòng
 *      + createRoom           tạo phòng
 *      + joinRoom             vào phòng
 *      + leaveRoom            rời phòng
 *      + setReady             bật hoặc tắt Ready
 *      + surrender            đầu hàng
 *      + requestLeaderboard   xin bảng xếp hạng
 *      + sendChat             gửi tin chat
 *
 *    [2] Trong trận (UDP)
 *      + sendInputTick        gửi phím mỗi tick
 *      + latchAction          ghi nhớ cú bấm chém, kỹ năng
 *      + sendEmote            gửi biểu cảm
 *      + stopUdp              đóng kênh UDP khi hết trận
 *      + disconnectQuietly    đóng cả TCP và UDP, không báo giao diện
 *
 *    [3] Nhận từ server
 *      - sendSafe             gửi frame, có lỗi thì báo giao diện
 *      - handleTcpFrame       nhận frame, gọi đúng sự kiện Listener
 *      - startUdp             mở kênh UDP khi vào trận
 *
 *    interface Listener (Main cài đặt)
 *      + onAuthStatus         kết quả đăng ký, đăng nhập
 *      + onLoginSuccess       đăng nhập thành công
 *      + onRoomList           có danh sách phòng
 *      + onRoomEntered        đã vào phòng
 *      + onRoomUpdate         trạng thái phòng thay đổi
 *      + onGameStart          trận bắt đầu
 *      + onGameOver           trận kết thúc
 *      + onEloUpdate          có điểm Elo mới
 *      + onLeaderboard        có bảng xếp hạng
 *      + onChatMessage        có tin chat
 *      + onSnapshot           có trạng thái trận mới
 *      + onError              server từ chối hoặc lỗi gửi
 *      + onDisconnected       mất kết nối TCP
 * </pre>
 */
public class OnlineClientManager {
    /* Sự kiện báo ngược lên giao diện */
    public interface Listener {
        void onAuthStatus(boolean ok, String message);
        void onLoginSuccess(LoginResp user);
        void onRoomList(List<RoomInfo> rooms);
        void onRoomEntered(RoomUpdate update);
        void onRoomUpdate(RoomUpdate update);
        void onGameStart(GameStart start);
        void onGameOver(GameOver over);
        void onEloUpdate(EloUpdate update);
        void onLeaderboard(List<LeaderboardEntry> entries);
        void onChatMessage(ChatMessage msg);
        void onSnapshot(WorldSnapshot snap);
        void onQueueStatus(boolean inQueue);
        void onMatchFound(int roomId, String opponentName);
        void onMatchPaused(int slot, int graceSec);
        void onMatchResumed(int countdownSec);
        void onReconnectResp(int status, GameStart start);
        void onReplayList(List<PacketModels.ReplayInfo> replays);
        void onReplayReady(int matchId, int mapId, int modeFlags, List<WorldSnapshot> frames);
        void onError(String message);
        void onDisconnected(String reason);
    }

    private final Listener listener;
    private TcpClient tcp;
    private UdpClient udp;
    private String host = "127.0.0.1";
    private LoginResp currentUser;
    private RoomUpdate currentRoom;
    private GameStart currentMatch;
    private boolean inRoom = false;
    private boolean spectating = false;
    private boolean inQueue = false;
    private int lastSessionToken = 0;
    private PacketModels.ReplayMeta pendingReplayMeta;
    private ByteArrayOutputStream pendingReplayBuf;
    private int pendingReplayChunks = 0;

    public OnlineClientManager(Listener listener) {
        this.listener = listener;
    }

    public void connect(String host, int tcpPort) throws IOException {
        connect(host, tcpPort, false);
    }

    public void connect(String host, int tcpPort, boolean useTls) throws IOException {
        disconnectQuietly();
        this.host = host;
        this.tcp = new TcpClient(host, tcpPort, useTls, this::handleTcpFrame,
                reason -> SwingUtilities.invokeLater(() -> listener.onDisconnected(reason)));
    }

    public boolean isConnected() {
        return tcp != null && tcp.isConnected();
    }

    public boolean isSpectating() {
        return spectating;
    }

    public boolean isInQueue() {
        return inQueue;
    }

    public LoginResp getCurrentUser() {
        return currentUser;
    }

    public RoomUpdate getCurrentRoom() {
        return currentRoom;
    }

    public GameStart getCurrentMatch() {
        return currentMatch;
    }

    public int getPingMs() {
        return udp != null ? udp.getPingMs() : 0;
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [1] LỆNH GỬI LÊN SERVER (TCP)
     * ══════════════════════════════════════════════════════════════════════════ */

    public void register(String username, String password) {
        sendSafe(Protocol.OP_TCP_REGISTER_REQ, PacketCodec.encodeAuthReq(username, password));
    }

    public void login(String username, String password) {
        sendSafe(Protocol.OP_TCP_LOGIN_REQ, PacketCodec.encodeAuthReq(username, password));
    }

    public void logout() {
        stopUdp();
        inRoom = false;
        spectating = false;
        inQueue = false;
        currentRoom = null;
        currentUser = null;
        sendSafe(Protocol.OP_TCP_LOGOUT_REQ, null);
    }

    public void requestRoomList() {
        sendSafe(Protocol.OP_TCP_ROOM_LIST_REQ, null);
    }

    public void createRoom(String roomName, int mapId, int modeFlags) {
        sendSafe(Protocol.OP_TCP_ROOM_CREATE_REQ, PacketCodec.encodeRoomCreateReq(roomName, mapId, modeFlags));
    }

    public void joinRoom(int roomId) {
        sendSafe(Protocol.OP_TCP_ROOM_JOIN_REQ, PacketCodec.encodeRoomId(roomId));
    }

    public void leaveRoom() {
        stopUdp();
        inRoom = false;
        currentRoom = null;
        currentMatch = null;
        sendSafe(Protocol.OP_TCP_ROOM_LEAVE_REQ, null);
    }

    public void setReady(boolean ready) {
        sendSafe(Protocol.OP_TCP_ROOM_READY_REQ, PacketCodec.encodeReadyReq(ready));
    }

    public void surrender() {
        sendSafe(Protocol.OP_TCP_SURRENDER_REQ, null);
    }

    public void spectateRoom(int roomId) {
        sendSafe(Protocol.OP_TCP_SPECTATE_REQ, PacketCodec.encodeRoomId(roomId));
    }

    public void leaveSpectate() {
        stopUdp();
        spectating = false;
        currentMatch = null;
        sendSafe(Protocol.OP_TCP_SPECTATE_LEAVE_REQ, null);
    }

    public int getLastSessionToken() {
        return lastSessionToken;
    }

    public void sendReconnect(int sessionToken) {
        sendSafe(Protocol.OP_TCP_RECONNECT_REQ, PacketCodec.encodeReconnectReq(sessionToken));
    }

    public void joinQueue(int mapPref, int modeFlags) {
        sendSafe(Protocol.OP_TCP_QUEUE_JOIN_REQ, PacketCodec.encodeQueueJoinReq(mapPref, modeFlags));
    }

    public void leaveQueue() {
        sendSafe(Protocol.OP_TCP_QUEUE_LEAVE_REQ, null);
    }

    public void requestLeaderboard() {
        sendSafe(Protocol.OP_TCP_LEADERBOARD_REQ, null);
    }

    public void requestReplayList() {
        sendSafe(Protocol.OP_TCP_REPLAY_LIST_REQ, null);
    }

    public void requestReplayDownload(int matchId) {
        pendingReplayMeta = null;
        pendingReplayBuf = null;
        pendingReplayChunks = 0;
        sendSafe(Protocol.OP_TCP_REPLAY_DOWNLOAD_REQ, PacketCodec.encodeReplayDownloadReq(matchId));
    }

    public void sendChat(String text) {
        String sender = currentUser != null ? currentUser.username() : "";
        sendSafe(Protocol.OP_TCP_CHAT_MSG, PacketCodec.encodeChatMsg(sender, text));
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [2] TRONG TRẬN (UDP)
     * ══════════════════════════════════════════════════════════════════════════ */

    public void sendInputTick(int heldButtons) {
        if (udp != null) {
            udp.tickSend(heldButtons);
        }
    }

    public void latchAction(int btnBit) {
        if (udp != null) {
            udp.latchActionButtons(btnBit);
        }
    }

    public void sendEmote(int emoteId) {
        if (udp != null) {
            udp.queueEmote(emoteId);
        }
    }

    public void stopUdp() {
        if (udp != null) {
            udp.close();
            udp = null;
        }
    }

    public void disconnectQuietly() {
        stopUdp();
        if (tcp != null) {
            tcp.close();
            tcp = null;
        }
        inRoom = false;
        spectating = false;
        inQueue = false;
        currentRoom = null;
        currentMatch = null;
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [3] NHẬN TỪ SERVER
     * ══════════════════════════════════════════════════════════════════════════ */

    private void sendSafe(int opcode, byte[] payload) {
        if (tcp == null || !tcp.isConnected()) {
            SwingUtilities.invokeLater(() -> listener.onError("Chua ket noi toi server."));
            return;
        }
        try {
            tcp.sendFrame(opcode, payload);
        } catch (IOException e) {
            SwingUtilities.invokeLater(() -> listener.onError("Loi gui du lieu: " + e.getMessage()));
        }
    }

    /*
     * Frame TCP đến ─▶ callback
     *
     * ┌────────────────────┬───────────────────────────────────────────┐
     * │ Opcode nhận        │ Việc làm                                  │
     * ├────────────────────┼───────────────────────────────────────────┤
     * │ REGISTER_RESP      │ onAuthStatus                              │
     * │ LOGIN_RESP         │ onLoginSuccess / onAuthStatus(false)      │
     * │ ROOM_LIST_RESP     │ onRoomList                                │
     * │ CREATE / JOIN_RESP │ chỉ báo lỗi; vào phòng đợi ROOM_UPDATE    │
     * │ ROOM_UPDATE        │ lần đầu: onRoomEntered, sau: onRoomUpdate │
     * │ GAME_START         │ mở UDP + handshake ─▶ onGameStart         │
     * │ GAME_OVER          │ đóng UDP ─▶ onGameOver                    │
     * │ ELO_UPDATE         │ cập nhật user (thắng/thua theo dấu delta) │
     * │ LEADERBOARD_RESP   │ onLeaderboard                             │
     * │ CHAT_MSG           │ onChatMessage                             │
     * └────────────────────┴───────────────────────────────────────────┘
     */
    private void handleTcpFrame(TcpFrame frame) {
        int op = frame.opcode();
        int st = frame.status();
        byte[] pl = frame.payload();

        switch (op) {
            case Protocol.OP_TCP_REGISTER_RESP -> SwingUtilities.invokeLater(() ->
                    listener.onAuthStatus(st == Protocol.STATUS_OK,
                            st == Protocol.STATUS_OK ? "Dang ky thanh cong! Hay dang nhap." : Protocol.statusMessage(st)));
            case Protocol.OP_TCP_LOGIN_RESP -> {
                if (st == Protocol.STATUS_OK && pl.length == 48) {
                    LoginResp user = PacketCodec.decodeLoginResp(pl);
                    currentUser = user;
                    inRoom = false;
                    SwingUtilities.invokeLater(() -> listener.onLoginSuccess(user));
                } else {
                    SwingUtilities.invokeLater(() -> listener.onAuthStatus(false, Protocol.statusMessage(st)));
                }
            }
            case Protocol.OP_TCP_ROOM_LIST_RESP -> {
                if (st == Protocol.STATUS_OK) {
                    List<RoomInfo> rooms = PacketCodec.decodeRoomList(pl);
                    SwingUtilities.invokeLater(() -> listener.onRoomList(rooms));
                }
            }
            case Protocol.OP_TCP_ROOM_CREATE_RESP, Protocol.OP_TCP_ROOM_JOIN_RESP -> {
                if (st != Protocol.STATUS_OK) {
                    SwingUtilities.invokeLater(() -> listener.onError(Protocol.statusMessage(st)));
                }
            }
            case Protocol.OP_TCP_ROOM_UPDATE -> {
                if (st == Protocol.STATUS_OK && pl.length == 120) {
                    RoomUpdate upd = PacketCodec.decodeRoomUpdate(pl);
                    currentRoom = upd;
                    boolean firstEnter = !inRoom;
                    inRoom = true;
                    SwingUtilities.invokeLater(() -> {
                        if (firstEnter) {
                            listener.onRoomEntered(upd);
                        } else {
                            listener.onRoomUpdate(upd);
                        }
                    });
                } else if (st != Protocol.STATUS_OK) {
                    SwingUtilities.invokeLater(() -> listener.onError(Protocol.statusMessage(st)));
                }
            }
            case Protocol.OP_TCP_GAME_START -> {
                if (st == Protocol.STATUS_OK && pl.length == 16) {
                    GameStart start = PacketCodec.decodeGameStart(pl);
                    currentMatch = start;
                    lastSessionToken = start.sessionToken();
                    spectating = false;
                    startUdp(start);
                    SwingUtilities.invokeLater(() -> listener.onGameStart(start));
                }
            }
            case Protocol.OP_TCP_RECONNECT_RESP -> {
                if (st == Protocol.STATUS_OK && pl.length == 16) {
                    GameStart start = PacketCodec.decodeGameStart(pl);
                    currentMatch = start;
                    lastSessionToken = start.sessionToken();
                    spectating = false;
                    inQueue = false;
                    startUdp(start);
                    SwingUtilities.invokeLater(() -> listener.onReconnectResp(st, start));
                } else {
                    SwingUtilities.invokeLater(() -> listener.onReconnectResp(st, null));
                }
            }
            case Protocol.OP_TCP_MATCH_PAUSED -> {
                if (st == Protocol.STATUS_OK && pl.length >= 2) {
                    int slot = pl[0] & 0xFF;
                    int graceSec = pl[1] & 0xFF;
                    SwingUtilities.invokeLater(() -> listener.onMatchPaused(slot, graceSec));
                }
            }
            case Protocol.OP_TCP_MATCH_RESUMED -> {
                if (st == Protocol.STATUS_OK && pl.length >= 1) {
                    int cdSec = pl[0] & 0xFF;
                    SwingUtilities.invokeLater(() -> listener.onMatchResumed(cdSec));
                }
            }
            case Protocol.OP_TCP_SPECTATE_RESP -> {
                if (st == Protocol.STATUS_OK && pl.length == 16) {
                    GameStart start = PacketCodec.decodeGameStart(pl);
                    currentMatch = start;
                    spectating = true;
                    inRoom = false;
                    inQueue = false;
                    startUdp(start);
                    SwingUtilities.invokeLater(() -> listener.onGameStart(start));
                } else if (st != Protocol.STATUS_OK) {
                    SwingUtilities.invokeLater(() -> listener.onError(Protocol.statusMessage(st)));
                }
            }
            case Protocol.OP_TCP_QUEUE_JOIN_RESP -> {
                if (st == Protocol.STATUS_OK) {
                    inQueue = true;
                    SwingUtilities.invokeLater(() -> listener.onQueueStatus(true));
                } else {
                    SwingUtilities.invokeLater(() -> listener.onError(Protocol.statusMessage(st)));
                }
            }
            case Protocol.OP_TCP_QUEUE_LEAVE_RESP -> {
                inQueue = false;
                SwingUtilities.invokeLater(() -> listener.onQueueStatus(false));
            }
            case Protocol.OP_TCP_MATCH_FOUND -> {
                if (st == Protocol.STATUS_OK && pl.length == 36) {
                    PacketModels.MatchFound mf = PacketCodec.decodeMatchFound(pl);
                    inQueue = false;
                    SwingUtilities.invokeLater(() -> {
                        listener.onQueueStatus(false);
                        listener.onMatchFound(mf.roomId(), mf.opponentName());
                    });
                }
            }
            case Protocol.OP_TCP_GAME_OVER -> {
                if (st == Protocol.STATUS_OK && pl.length == 8) {
                    GameOver over = PacketCodec.decodeGameOver(pl);
                    stopUdp();
                    SwingUtilities.invokeLater(() -> listener.onGameOver(over));
                }
            }
            case Protocol.OP_TCP_ELO_UPDATE -> {
                if (st == Protocol.STATUS_OK && pl.length == 12) {
                    EloUpdate upd = PacketCodec.decodeEloUpdate(pl);
                    if (currentUser != null) {
                        int wins = currentUser.wins() + (upd.delta() > 0 ? 1 : 0);
                        int losses = currentUser.losses() + (upd.delta() < 0 ? 1 : 0);
                        currentUser = new LoginResp(currentUser.userId(), upd.newElo(), wins, losses, currentUser.username());
                    }
                    SwingUtilities.invokeLater(() -> listener.onEloUpdate(upd));
                }
            }
            case Protocol.OP_TCP_LEADERBOARD_RESP -> {
                if (st == Protocol.STATUS_OK) {
                    List<LeaderboardEntry> entries = PacketCodec.decodeLeaderboard(pl);
                    SwingUtilities.invokeLater(() -> listener.onLeaderboard(entries));
                }
            }
            case Protocol.OP_TCP_REPLAY_LIST_RESP -> {
                if (st == Protocol.STATUS_OK) {
                    List<PacketModels.ReplayInfo> list = PacketCodec.decodeReplayList(pl);
                    SwingUtilities.invokeLater(() -> listener.onReplayList(list));
                }
            }
            case Protocol.OP_TCP_REPLAY_META -> {
                if (st == Protocol.STATUS_OK && pl.length == 12) {
                    pendingReplayMeta = PacketCodec.decodeReplayMeta(pl);
                    pendingReplayBuf = new ByteArrayOutputStream(pendingReplayMeta.totalBytes());
                    pendingReplayChunks = 0;
                } else {
                    pendingReplayMeta = null;
                    pendingReplayBuf = null;
                    SwingUtilities.invokeLater(() -> listener.onError(Protocol.statusMessage(st)));
                }
            }
            case Protocol.OP_TCP_REPLAY_CHUNK -> {
                if (st == Protocol.STATUS_OK && pendingReplayMeta != null && pendingReplayBuf != null && pl.length >= 8) {
                    PacketModels.ReplayChunk ch = PacketCodec.decodeReplayChunk(pl);
                    pendingReplayBuf.writeBytes(ch.data());
                    pendingReplayChunks++;
                    if (pendingReplayChunks >= pendingReplayMeta.totalChunks()) {
                        byte[] raw = pendingReplayBuf.toByteArray();
                        int mid = pendingReplayMeta.matchId();
                        pendingReplayMeta = null;
                        pendingReplayBuf = null;
                        if (raw.length >= 16 && raw[0] == 'B' && raw[1] == 'K' && raw[2] == 'R' && raw[3] == 'P') {
                            ByteBuffer hdr = ByteBuffer.wrap(raw, 0, 16).order(ByteOrder.BIG_ENDIAN);
                            hdr.position(8);
                            int mapId = hdr.get() & 0xFF;
                            int modeFlags = hdr.get() & 0xFF;
                            hdr.getShort(); // tick_hz
                            int frameCount = hdr.getInt();
                            List<WorldSnapshot> frames = new ArrayList<>(Math.max(0, frameCount));
                            int off = 16;
                            for (int i = 0; i < frameCount && off + 64 <= raw.length; i++, off += 64) {
                                WorldSnapshot ws = PacketCodec.decodeWorldSnapshot(i, raw, off, 64);
                                if (ws != null) {
                                    frames.add(ws);
                                }
                            }
                            SwingUtilities.invokeLater(() -> listener.onReplayReady(mid, mapId, modeFlags, frames));
                        } else {
                            SwingUtilities.invokeLater(() -> listener.onError("Tep replay khong hop le."));
                        }
                    }
                }
            }
            case Protocol.OP_TCP_CHAT_MSG -> {
                if (st == Protocol.STATUS_OK && pl.length == Protocol.CHAT_MSG_WIRE_LEN) {
                    ChatMessage msg = PacketCodec.decodeChatMsg(pl);
                    SwingUtilities.invokeLater(() -> listener.onChatMessage(msg));
                }
            }
            default -> {
            }
        }
    }

    private void startUdp(GameStart start) {
        stopUdp();
        try {
            udp = new UdpClient(host, start.udpPort(), start.sessionToken(), start.yourSlot(),
                    listener::onSnapshot);
            udp.sendHandshakeIfNeeded();
        } catch (IOException e) {
            SwingUtilities.invokeLater(() -> listener.onError("Khong mo duoc UDP: " + e.getMessage()));
        }
    }
}
