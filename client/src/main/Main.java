package main;

import java.awt.CardLayout;
import java.io.IOException;
import java.util.List;

import javax.swing.JFrame;
import javax.swing.JOptionPane;
import javax.swing.JPanel;
import javax.swing.SwingUtilities;
import javax.swing.WindowConstants;

import net.OnlineClientManager;
import net.Protocol;
import net.PacketModels.ChatMessage;
import net.PacketModels.EloUpdate;
import net.PacketModels.GameOver;
import net.PacketModels.GameStart;
import net.PacketModels.LeaderboardEntry;
import net.PacketModels.LoginResp;
import net.PacketModels.ReplayInfo;
import net.PacketModels.RoomInfo;
import net.PacketModels.RoomUpdate;
import net.PacketModels.WorldSnapshot;
import ui.LeaderboardDialog;
import ui.LobbyPanel;
import ui.LoginPanel;
import ui.WaitingRoomPanel;

/**
 * Điểm khởi động: tạo cửa sổ, 4 màn hình (CardLayout) và nối chúng với mạng.
 * <pre>
 *    ┌───────┐ đăng nhập  ┌───────┐ tạo / vào  ┌───────┐ GAME_START ┌───────┐
 *    │ LOGIN │───────────▶│ LOBBY │───────────▶│ ROOM  │───────────▶│ ARENA │
 *    │       │◀───────────│       │◀───────────│       │◀───────────│       │
 *    └───┬───┘ đăng xuất  └───────┘ rời phòng  └───────┘  "Ready"   └───┬───┘
 *        │                    ▲                                         │
 *        │                    └───────────────── "Back" ────────────────┘
 *        └──── Chơi Offline 1v1 ──▶ ARENA (không dùng mạng)
 *
 *  Mất kết nối ở bất kỳ màn nào ─▶ về LOGIN.
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    Khởi động
 *      + main             chạy createAndShow trên luồng giao diện
 *      - createAndShow    tạo cửa sổ, 4 màn hình, nối với mạng
 *
 *    [1] Sự kiện từ server (OnlineClientManager.Listener)
 *      + onAuthStatus     hiện thông báo đăng ký, đăng nhập
 *      + onLoginSuccess   sang màn sảnh
 *      + onRoomList       hiện danh sách phòng
 *      + onRoomEntered    sang màn phòng chờ
 *      + onRoomUpdate     cập nhật phòng chờ
 *      + onGameStart      sang màn đấu
 *      + onGameOver       hiện kết quả trận
 *      + onEloUpdate      cập nhật Elo ở màn kết quả và sảnh
 *      + onLeaderboard    mở hộp thoại Top 10
 *      + onChatMessage    đưa tin vào khung chat đang mở
 *      + onSnapshot       chuyển snapshot cho GamePanel
 *      + onError          hiện hộp thoại báo lỗi
 *      + onDisconnected   về màn đăng nhập kèm lý do
 *
 *    [2] Nút trên màn kết quả (GamePanel.OnlineArenaCallbacks)
 *      + onBackToLobby    rời phòng, về sảnh
 *      + onRematchReady   gửi Ready, về phòng chờ
 *
 *    [3] Màn đăng nhập (LoginPanel.Actions)
 *      + onLogin          kết nối nếu cần rồi đăng nhập
 *      + onRegister       kết nối nếu cần rồi đăng ký
 *      + onPlayOffline    vào menu chơi offline
 *
 *    [3] Màn sảnh (LobbyPanel.Actions)
 *      + onRefreshRooms   xin lại danh sách phòng
 *      + onCreateRoom     gửi yêu cầu tạo phòng
 *      + onJoinRoom       gửi yêu cầu vào phòng
 *      + onLeaderboard    xin bảng xếp hạng
 *      + onSendLobbyChat  gửi chat sảnh
 *      + onLogout         đăng xuất, về màn đăng nhập
 *
 *    [3] Màn phòng chờ (WaitingRoomPanel.Actions)
 *      + onToggleReady    gửi Ready hoặc huỷ Ready
 *      + onLeaveRoom      rời phòng, về sảnh
 *      + onSendRoomChat   gửi chat phòng
 * </pre>
 */
public class Main {
    private static final String CARD_LOGIN = "LOGIN";
    private static final String CARD_LOBBY = "LOBBY";
    private static final String CARD_ROOM = "ROOM";
    private static final String CARD_ARENA = "ARENA";

    public static JFrame window;

    public static void main(String[] args) {
        SwingUtilities.invokeLater(Main::createAndShow);
    }

    /* Mọi thao tác với Swing phải chạy trên luồng EDT */
    private static void createAndShow() {
        window = new JFrame();
        window.setDefaultCloseOperation(WindowConstants.EXIT_ON_CLOSE);
        window.setResizable(false);
        window.setTitle("BKPvP Arena Online");

        CardLayout cards = new CardLayout();
        JPanel root = new JPanel(cards);

        GamePanel gamePanel = new GamePanel();
        gamePanel.config.loadConfig();

        final OnlineClientManager[] netRef = new OnlineClientManager[1];
        final LoginPanel[] loginRef = new LoginPanel[1];
        final LobbyPanel[] lobbyRef = new LobbyPanel[1];
        final WaitingRoomPanel[] roomRef = new WaitingRoomPanel[1];
        final String[] currentCard = { CARD_LOGIN };

        /* [1] sự kiện từ server ─▶ cập nhật màn hình */
        OnlineClientManager net = new OnlineClientManager(new OnlineClientManager.Listener() {
            @Override
            public void onAuthStatus(boolean ok, String message) {
                loginRef[0].setStatus(ok, message);
            }

            @Override
            public void onLoginSuccess(LoginResp user) {
                lobbyRef[0].clearChat();
                lobbyRef[0].setUser(user);
                currentCard[0] = CARD_LOBBY;
                cards.show(root, CARD_LOBBY);
                netRef[0].requestRoomList();
            }

            @Override
            public void onRoomList(List<RoomInfo> rooms) {
                lobbyRef[0].setRooms(rooms);
            }

            @Override
            public void onRoomEntered(RoomUpdate update) {
                roomRef[0].clearChat();
                LoginResp me = netRef[0].getCurrentUser();
                roomRef[0].updateRoom(update, me != null ? me.userId() : 0);
                currentCard[0] = CARD_ROOM;
                cards.show(root, CARD_ROOM);
            }

            @Override
            public void onRoomUpdate(RoomUpdate update) {
                LoginResp me = netRef[0].getCurrentUser();
                roomRef[0].updateRoom(update, me != null ? me.userId() : 0);
                if (CARD_LOBBY.equals(currentCard[0])) {
                    currentCard[0] = CARD_ROOM;
                    cards.show(root, CARD_ROOM);
                }
            }

            @Override
            public void onGameStart(GameStart start) {
                RoomUpdate r = netRef[0].getCurrentRoom();
                String p1Name = (start.yourSlot() == Protocol.SLOT_SPECTATOR || r == null) ? "P1" : r.p1Name();
                String p2Name = (start.yourSlot() == Protocol.SLOT_SPECTATOR || r == null || r.p2UserId() == 0) ? "P2" : r.p2Name();
                gamePanel.startOnlineMatch(start, p1Name, p2Name);
                currentCard[0] = CARD_ARENA;
                cards.show(root, CARD_ARENA);
                gamePanel.requestFocusInWindow();
            }

            @Override
            public void onGameOver(GameOver over) {
                if (netRef[0].isSpectating()) {
                    gamePanel.onOnlineGameOver(over, -1, -2);
                    return;
                }
                RoomUpdate r = netRef[0].getCurrentRoom();
                int p1Id = r != null ? r.p1UserId() : 0;
                int p2Id = r != null ? r.p2UserId() : 0;
                gamePanel.onOnlineGameOver(over, p1Id, p2Id);
            }

            @Override
            public void onEloUpdate(EloUpdate update) {
                gamePanel.onOnlineEloUpdate(update);
                lobbyRef[0].setUser(netRef[0].getCurrentUser());
            }

            @Override
            public void onLeaderboard(List<LeaderboardEntry> entries) {
                new LeaderboardDialog(window, entries).setVisible(true);
            }

            @Override
            public void onChatMessage(ChatMessage msg) {
                if (CARD_ROOM.equals(currentCard[0])) {
                    roomRef[0].appendChat(msg);
                } else {
                    lobbyRef[0].appendChat(msg);
                }
            }

            @Override
            public void onSnapshot(WorldSnapshot snap) {
                gamePanel.onNetworkSnapshot(snap);
            }

            @Override
            public void onQueueStatus(boolean inQueue) {
                lobbyRef[0].setQueueState(inQueue);
            }

            @Override
            public void onMatchFound(int roomId, String opponentName) {
                lobbyRef[0].setQueueState(false);
                lobbyRef[0].appendChat(new ChatMessage("SYSTEM",
                        "Da ghep tran Ranked voi " + opponentName + " (Phong #" + roomId + ")"));
            }

            @Override
            public void onMatchPaused(int slot, int graceSec) {
                gamePanel.onlineMatchPaused = true;
                gamePanel.onlinePauseGraceSec = graceSec;
            }

            @Override
            public void onMatchResumed(int countdownSec) {
                gamePanel.onlineMatchPaused = false;
                gamePanel.onlineCountdownSec = countdownSec;
                gamePanel.onlineMatchStartMs = System.currentTimeMillis();
            }

            @Override
            public void onReconnectResp(int status, GameStart start) {
                if (status == Protocol.STATUS_OK && start != null) {
                    gamePanel.startOnlineMatch(start, gamePanel.player1.displayName, gamePanel.player2.displayName);
                    currentCard[0] = CARD_ARENA;
                    cards.show(root, CARD_ARENA);
                    gamePanel.requestFocusInWindow();
                } else {
                    JOptionPane.showMessageDialog(window, Protocol.statusMessage(status),
                            "Noi lai tran", JOptionPane.WARNING_MESSAGE);
                }
            }

            @Override
            public void onReplayList(List<ReplayInfo> replays) {
                if (replays.isEmpty()) {
                    JOptionPane.showMessageDialog(window, "Chua co tep replay nao.", "Replay",
                            JOptionPane.INFORMATION_MESSAGE);
                    return;
                }
                ReplayInfo picked = (ReplayInfo) JOptionPane.showInputDialog(
                        window, "Chon tran de xem lai:", "Danh sach Replay",
                        JOptionPane.PLAIN_MESSAGE, null, replays.toArray(), replays.get(0));
                if (picked != null) {
                    netRef[0].requestReplayDownload(picked.matchId());
                }
            }

            @Override
            public void onReplayReady(int matchId, int mapId, int modeFlags, List<WorldSnapshot> frames) {
                gamePanel.startReplayPlayback(matchId, mapId, modeFlags, frames);
                currentCard[0] = CARD_ARENA;
                cards.show(root, CARD_ARENA);
                gamePanel.requestFocusInWindow();
            }

            @Override
            public void onError(String message) {
                JOptionPane.showMessageDialog(window, message, "Thong bao", JOptionPane.WARNING_MESSAGE);
            }

            @Override
            public void onDisconnected(String reason) {
                if (CARD_LOGIN.equals(currentCard[0])) {
                    loginRef[0].setStatus(false, reason);
                    return;
                }
                currentCard[0] = CARD_LOGIN;
                cards.show(root, CARD_LOGIN);
                loginRef[0].setStatus(false, reason);
            }
        });
        netRef[0] = net;
        gamePanel.netManager = net;

        /* [2] nút trên màn kết quả trận */
        gamePanel.onlineCallbacks = new GamePanel.OnlineArenaCallbacks() {
            @Override
            public void onBackToLobby() {
                if (net.isSpectating()) {
                    net.leaveSpectate();
                } else {
                    net.leaveRoom();
                }
                lobbyRef[0].clearChat();
                lobbyRef[0].setUser(net.getCurrentUser());
                currentCard[0] = CARD_LOBBY;
                cards.show(root, CARD_LOBBY);
                net.requestRoomList();
            }

            @Override
            public void onRematchReady() {
                net.setReady(true);
                currentCard[0] = CARD_ROOM;
                cards.show(root, CARD_ROOM);
            }
        };

        /* [3] thao tác trên 3 màn hình Swing */
        loginRef[0] = new LoginPanel(new LoginPanel.Actions() {
            @Override
            public void onLogin(String host, int port, boolean useTls, String username, String password) {
                try {
                    if (!net.isConnected()) {
                        net.connect(host, port, useTls);
                    }
                    net.login(username, password);
                } catch (IOException e) {
                    loginRef[0].setStatus(false, "Khong ket noi duoc server: " + e.getMessage());
                }
            }

            @Override
            public void onRegister(String host, int port, boolean useTls, String username, String password) {
                try {
                    if (!net.isConnected()) {
                        net.connect(host, port, useTls);
                    }
                    net.register(username, password);
                } catch (IOException e) {
                    loginRef[0].setStatus(false, "Khong ket noi duoc server: " + e.getMessage());
                }
            }

            @Override
            public void onPlayOffline() {
                gamePanel.onlineMode = false;
                gamePanel.currentMap = 0;
                gamePanel.gameState = gamePanel.titleState;
                currentCard[0] = CARD_ARENA;
                cards.show(root, CARD_ARENA);
                gamePanel.requestFocusInWindow();
            }
        });

        lobbyRef[0] = new LobbyPanel(new LobbyPanel.Actions() {
            @Override
            public void onRefreshRooms() {
                net.requestRoomList();
            }

            @Override
            public void onCreateRoom(String name, int mapId, int modeFlags) {
                net.createRoom(name, mapId, modeFlags);
            }

            @Override
            public void onJoinRoom(int roomId) {
                net.joinRoom(roomId);
            }

            @Override
            public void onSpectateRoom(int roomId) {
                net.spectateRoom(roomId);
            }

            @Override
            public void onToggleQueue(boolean join) {
                if (join) {
                    net.joinQueue(Protocol.MAP_ANY, Protocol.MODE_STANDARD);
                } else {
                    net.leaveQueue();
                }
            }

            @Override
            public void onRequestReplays() {
                net.requestReplayList();
            }

            @Override
            public void onLeaderboard() {
                net.requestLeaderboard();
            }

            @Override
            public void onSendLobbyChat(String text) {
                net.sendChat(text);
            }

            @Override
            public void onLogout() {
                net.logout();
                currentCard[0] = CARD_LOGIN;
                cards.show(root, CARD_LOGIN);
                loginRef[0].setStatus(true, "Da dang xuat.");
            }
        });

        roomRef[0] = new WaitingRoomPanel(new WaitingRoomPanel.Actions() {
            @Override
            public void onToggleReady(boolean nextReady) {
                net.setReady(nextReady);
            }

            @Override
            public void onLeaveRoom() {
                net.leaveRoom();
                lobbyRef[0].clearChat();
                lobbyRef[0].setUser(net.getCurrentUser());
                currentCard[0] = CARD_LOBBY;
                cards.show(root, CARD_LOBBY);
                net.requestRoomList();
            }

            @Override
            public void onSendRoomChat(String text) {
                net.sendChat(text);
            }
        });

        /* [4] ghép 4 màn hình vào cửa sổ và chạy game thread */
        root.add(loginRef[0], CARD_LOGIN);
        root.add(lobbyRef[0], CARD_LOBBY);
        root.add(roomRef[0], CARD_ROOM);
        root.add(gamePanel, CARD_ARENA);

        window.add(root);
        if (gamePanel.fullScreenOn == true) {
            window.setUndecorated(true);
        }

        window.pack();
        window.setLocationRelativeTo(null);
        window.setVisible(true);

        gamePanel.setupGame();
        gamePanel.startGameThread();
    }
}
