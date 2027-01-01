package main;

import java.awt.Color;
import java.awt.Dimension;
import java.awt.Graphics;
import java.awt.Graphics2D;
import java.awt.GraphicsDevice;
import java.awt.GraphicsEnvironment;
import java.awt.image.BufferedImage;
import java.util.List;

import javax.swing.JPanel;

import entity.Entity;
import entity.Fighter;
import entity.Projectile;
import entity.role.RenderableEntity;
import net.OnlineClientManager;
import net.PacketModels.EloUpdate;
import net.PacketModels.GameOver;
import net.PacketModels.GameStart;
import net.PacketModels.ProjectileState;
import net.PacketModels.WorldSnapshot;
import net.Protocol;
import object.OBJ_Fireball;
import object.OBJ_Plasma;
import tile.TileManager;

/**
 * Màn đấu: giữ trạng thái trận, chạy vòng lặp 60 FPS và vẽ.
 * <pre>
 *  run():  update() ─▶ drawToTempScreen() ─▶ repaint()      (mỗi 1/60 giây)
 *
 *  update()  (chỉ khi đang playState)
 *    ONLINE : gửi phím ─▶ áp snapshot mới nhất ─▶ nội suy vị trí
 *             (client KHÔNG tự tính va chạm hay máu, server quyết định)
 *    OFFLINE: player1.update ─▶ player2.update ─▶ cập nhật đạn
 *
 *  gameState
 *    title(0) ──▶ play(1) ◀──P──▶ pause(2)      (pause chỉ có ở offline)
 *                   │
 *                   ▼
 *               gameOver(6) ──▶ đấu lại / về menu / (online) về Lobby
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    Khởi tạo
 *      + GamePanel             dựng màn đấu và hai đấu sĩ
 *      + getOpponent           đối thủ của một đấu sĩ
 *      + setupGame             tạo ảnh đệm, vào menu chính
 *
 *    [1] Trận online
 *      + startOnlineMatch      vào trận khi nhận GAME_START
 *      + onNetworkSnapshot     giữ snapshot mới nhất
 *      + onOnlineGameOver      hiện người thắng và lý do
 *      + onOnlineEloUpdate     tạo dòng chữ Elo cũ và mới
 *      + onlineLatch           báo phím chém, kỹ năng vừa bấm
 *      + onlineSendEmote       gửi biểu cảm
 *      + onlineSurrender       gửi đầu hàng (ESC)
 *      + onlineRequestRematch  chọn Ready để đấu lại
 *      + onlineBackToLobby     chọn Back để về sảnh
 *
 *    [2] Trận offline
 *      + retry                 đặt lại trận
 *      + restart               giống retry, gọi từ menu
 *      + onFighterDown         có người hết máu, kết thúc trận
 *      - clearProjectiles      xoá hết đạn
 *      + setFullScreen         chuyển sang toàn màn hình
 *
 *    [3] Vòng lặp game
 *      + startGameThread       tạo luồng game (chỉ một lần)
 *      + run                   vòng lặp 60 khung/giây
 *      + update                một khung: gửi phím và áp snapshot, hoặc tự mô phỏng
 *      - syncNetProjectiles    dựng đạn để vẽ theo snapshot
 *      + drawToTempScreen      vẽ cả khung hình vào ảnh đệm
 *      + paintComponent        chép ảnh đệm ra màn hình
 *
 *    Âm thanh
 *      + playMusic             phát nhạc nền lặp lại
 *      + stopMusic             dừng nhạc
 *      + playSE                phát một hiệu ứng
 *
 *    interface OnlineArenaCallbacks (Main cài đặt)
 *      + onBackToLobby         người chơi chọn Back
 *      + onRematchReady        người chơi chọn Ready
 * </pre>
 */
public class GamePanel extends JPanel implements Runnable {
    public interface OnlineArenaCallbacks {
        void onBackToLobby();
        void onRematchReady();
    }

    final int originalTileSize = 32;
    final int scale = 2;
    public final int tileSize = originalTileSize * scale;
    public final int maxScreenCol = 20;
    public final int maxScreenRow = 12;
    public final int screenWidth = tileSize * maxScreenCol;
    public final int screenHeight = tileSize * maxScreenRow;

    public int maxWorldCol = 20;
    public int maxWorldRow = 12;
    public final int maxMap = 2;
    public int currentMap = 0;
    public int cameraX = 0;
    public int cameraY = 0;

    public int gameState;
    public final int titleState = 0;
    public final int playState = 1;
    public final int pauseState = 2;
    public final int gameOverState = 6;
    public String winnerName = "";

    /* Trạng thái chế độ online */
    public boolean onlineMode = false;
    public boolean onlineSpectator = false;
    public boolean replayMode = false;
    private List<WorldSnapshot> replayFrames;
    private int replayCursor = 0;
    public boolean onlineMatchPaused = false;
    public int onlinePauseGraceSec = 0;
    public int onlineButtons = 0;
    public int onlineModeFlags = 0;
    public int onlineRemainingSec = 0;
    public int onlineCountdownSec = 0;
    public long onlineMatchStartMs = 0L;
    public String onlineEndReason = "";
    public String onlineEloText = "";
    public OnlineClientManager netManager;
    public OnlineArenaCallbacks onlineCallbacks;
    private volatile WorldSnapshot latestSnapshot;
    private final Projectile[] netProjs = new Projectile[Protocol.MAX_PROJECTILES];

    int screenWidth2 = screenWidth;
    int screenHeight2 = screenHeight;
    BufferedImage tempScreen;
    Graphics2D g2;
    public boolean fullScreenOn = false;

    int FPS = 60;
    public TileManager tileM = new TileManager(this);
    public KeyHandler keyH = new KeyHandler(this);
    Sound music = new Sound();
    Sound se = new Sound();
    public CollisionChecker cChecker = new CollisionChecker(this);
    public UI ui = new UI(this);
    Config config = new Config(this);
    private final EntitySlotUpdater entitySlotUpdater = new EntitySlotUpdater();
    private final EntityRenderCollector entityRenderCollector = new EntityRenderCollector();
    Thread gameThread;

    public Fighter player1;
    public Fighter player2;
    public Fighter player;
    public Entity projectile[][] = new Entity[maxMap][20];

    public GamePanel() {
        this.setPreferredSize(new Dimension(screenWidth, screenHeight));
        this.setBackground(Color.black);
        this.setDoubleBuffered(true);
        this.addKeyListener(keyH);
        this.setFocusable(true);

        player1 = new Fighter(this, "P1", "/player/Boy", 2, 6, "right");
        player2 = new Fighter(this, "P2", "/npc/Female1", 17, 6, "left");
        player = player1;
    }

    public Fighter getOpponent(Entity fighter) {
        if (fighter == player1) {
            return player2;
        }
        if (fighter == player2) {
            return player1;
        }
        return null;
    }

    public void setupGame() {
        gameState = titleState;
        tempScreen = new BufferedImage(screenWidth, screenHeight, BufferedImage.TYPE_INT_ARGB);
        g2 = (Graphics2D) tempScreen.getGraphics();

        if (fullScreenOn == true) {
            setFullScreen();
        }
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [1] TRẬN ONLINE: bắt đầu, nhận snapshot, kết thúc
     * ══════════════════════════════════════════════════════════════════════════ */

    public void startOnlineMatch(GameStart start, String p1Name, String p2Name) {
        replayMode = false;
        replayFrames = null;
        replayCursor = 0;
        onlineMode = true;
        onlineSpectator = (start.yourSlot() == Protocol.SLOT_SPECTATOR);
        onlineMatchPaused = false;
        onlinePauseGraceSec = 0;
        onlineButtons = 0;
        onlineModeFlags = start.modeFlags();
        onlineRemainingSec = (start.modeFlags() & Protocol.MODE_SUDDEN_DEATH) != 0 ? Protocol.SUDDEN_DEATH_SEC : 0;
        onlineCountdownSec = start.countdownSec();
        onlineMatchStartMs = System.currentTimeMillis();
        onlineEndReason = "";
        onlineEloText = "";
        latestSnapshot = null;
        currentMap = start.mapId() == Protocol.MAP_VOLCANO_LAVA ? Protocol.MAP_VOLCANO_LAVA : Protocol.MAP_ARENA_CLASSIC;

        player1.displayName = p1Name;
        player2.displayName = p2Name;
        retry();
        gameState = playState;
        requestFocusInWindow();
    }

    public void startReplayPlayback(int matchId, int mapId, int modeFlags, List<WorldSnapshot> frames) {
        onlineMode = true;
        onlineSpectator = true;
        replayMode = true;
        replayFrames = frames;
        replayCursor = 0;
        onlineMatchPaused = false;
        onlineModeFlags = modeFlags;
        onlineRemainingSec = 0;
        onlineCountdownSec = 0;
        onlineEndReason = "";
        onlineEloText = "";
        latestSnapshot = null;
        currentMap = mapId == Protocol.MAP_VOLCANO_LAVA ? Protocol.MAP_VOLCANO_LAVA : Protocol.MAP_ARENA_CLASSIC;
        player1.displayName = "P1 (Replay #" + matchId + ")";
        player2.displayName = "P2 (Replay #" + matchId + ")";
        retry();
        gameState = playState;
        requestFocusInWindow();
    }

    /* Luồng UDP chỉ ghi biến volatile; game thread đọc ở update() */
    public void onNetworkSnapshot(WorldSnapshot snap) {
        latestSnapshot = snap;
    }

    public void onOnlineGameOver(GameOver over, int p1UserId, int p2UserId) {
        if (over.winnerUserId() == 0) {
            winnerName = "Hoa";
        } else if (over.winnerUserId() == p1UserId) {
            winnerName = player1.displayName;
        } else if (over.winnerUserId() == p2UserId) {
            winnerName = player2.displayName;
        } else {
            winnerName = "?";
        }
        onlineEndReason = Protocol.endReasonText(over.reason());
        gameState = gameOverState;
        ui.commandNum = 0;
    }

    public void onOnlineEloUpdate(EloUpdate upd) {
        String sign = upd.delta() >= 0 ? "+" : "";
        onlineEloText = String.format("Elo: %d -> %d (%s%d)  [%s]",
                upd.oldElo(), upd.newElo(), sign, upd.delta(), Protocol.rankTier(upd.newElo()));
    }

    public void onlineLatch(int btnBit) {
        if (onlineSpectator) {
            return;
        }
        if (netManager != null) {
            netManager.latchAction(btnBit);
        }
    }

    public void onlineSendEmote(int emoteId) {
        if (onlineSpectator) {
            return;
        }
        if (netManager != null) {
            netManager.sendEmote(emoteId);
        }
    }

    public void onlineSurrender() {
        if (onlineSpectator) {
            onlineBackToLobby();
            return;
        }
        if (netManager != null && gameState == playState) {
            netManager.surrender();
        }
    }

    public void onlineRequestRematch() {
        if (onlineSpectator) {
            onlineBackToLobby();
            return;
        }
        if (onlineCallbacks != null) {
            onlineCallbacks.onRematchReady();
        }
    }

    public void onlineBackToLobby() {
        onlineMode = false;
        onlineSpectator = false;
        replayMode = false;
        replayFrames = null;
        onlineButtons = 0;
        if (onlineCallbacks != null) {
            onlineCallbacks.onBackToLobby();
        }
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [2] TRẬN OFFLINE
     * ══════════════════════════════════════════════════════════════════════════ */

    public void retry() {
        clearProjectiles();
        player1.setDefaultValues();
        player2.setDefaultValues();
        winnerName = "";
    }

    public void restart() {
        retry();
    }

    public void onFighterDown(Fighter downed) {
        if (onlineMode || gameState != playState) {
            return;
        }
        Fighter winner = getOpponent(downed);
        winnerName = winner != null ? winner.displayName : "?";
        gameState = gameOverState;
        ui.commandNum = 0;
        stopMusic();
        playSE(12);
    }

    private void clearProjectiles() {
        for (int m = 0; m < maxMap; m++) {
            for (int i = 0; i < projectile[m].length; i++) {
                if (projectile[m][i] != null) {
                    projectile[m][i].flags.alive = false;
                    projectile[m][i] = null;
                }
            }
        }
        for (int i = 0; i < netProjs.length; i++) {
            netProjs[i] = null;
        }
    }

    public void setFullScreen() {
        GraphicsEnvironment ge = GraphicsEnvironment.getLocalGraphicsEnvironment();
        GraphicsDevice gd = ge.getDefaultScreenDevice();
        gd.setFullScreenWindow(Main.window);

        screenWidth2 = Main.window.getWidth();
        screenHeight2 = Main.window.getHeight();
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [3] VÒNG LẶP GAME
     * ══════════════════════════════════════════════════════════════════════════ */

    public void startGameThread() {
        if (gameThread != null) {
            return;
        }
        gameThread = new Thread(this);
        gameThread.start();
    }

    /* delta tích lũy số khung còn "nợ": đủ 1 thì update và vẽ một lần */
    @Override
    public void run() {
        double drawInterval = 1_000_000_000 / FPS;
        double delta = 0;
        long lastTime = System.nanoTime();

        while (gameThread != null) {
            long currentTime = System.nanoTime();
            delta += (currentTime - lastTime) / drawInterval;
            lastTime = currentTime;

            if (delta >= 1) {
                update();
                if (isShowing()) {
                    drawToTempScreen();
                    repaint();
                }
                delta--;
            } else {
                try {
                    Thread.sleep(1);
                } catch (InterruptedException e) {
                    return;
                }
            }
        }
    }

    public void update() {
        if (gameState != playState) {
            return;
        }
        if (onlineMode) {
            if (replayMode) {
                if (replayFrames != null && replayCursor < replayFrames.size()) {
                    WorldSnapshot snap = replayFrames.get(replayCursor++);
                    onlineRemainingSec = snap.remainingSec();
                    onlineModeFlags = snap.modeFlags();
                    player1.applyNetState(snap.p1());
                    player2.applyNetState(snap.p2());
                    syncNetProjectiles(snap.projs());
                } else {
                    onlineBackToLobby();
                }
                player1.interpolateStep();
                player2.interpolateStep();
                return;
            }
            if (netManager != null) {
                netManager.sendInputTick(onlineButtons);
            }
            WorldSnapshot snap = latestSnapshot;
            if (snap != null) {
                onlineRemainingSec = snap.remainingSec();
                onlineModeFlags = snap.modeFlags();
                player1.applyNetState(snap.p1());
                player2.applyNetState(snap.p2());
                syncNetProjectiles(snap.projs());
            }
            player1.interpolateStep();
            player2.interpolateStep();
            return;
        }
        player1.update();
        player2.update();
        entitySlotUpdater.updateSlots(projectile, currentMap);
    }

    /* Dựng 4 đối tượng đạn để vẽ theo 4 slot trong snapshot */
    private void syncNetProjectiles(ProjectileState[] states) {
        for (int i = 0; i < Protocol.MAX_PROJECTILES; i++) {
            ProjectileState ps = states[i];
            if (ps == null || !ps.active()) {
                netProjs[i] = null;
                projectile[currentMap][i] = null;
                continue;
            }
            boolean needPlasma = ps.projType() == Protocol.PROJ_PLASMA;
            if (netProjs[i] == null || (needPlasma && !(netProjs[i] instanceof OBJ_Plasma))
                    || (!needPlasma && !(netProjs[i] instanceof OBJ_Fireball))) {
                netProjs[i] = needPlasma ? new OBJ_Plasma(this) : new OBJ_Fireball(this);
            }
            netProjs[i].flags.alive = true;
            netProjs[i].position.worldX = ps.posX();
            netProjs[i].position.worldY = ps.posY();
            netProjs[i].position.direction = Protocol.directionToString(ps.direction());
            projectile[currentMap][i] = netProjs[i];
        }
    }

    public void drawToTempScreen() {
        if (g2 == null) {
            return;
        }
        synchronized (tempScreen) {
            if (gameState == titleState) {
                ui.draw(g2);
            } else {
                tileM.draw(g2);
                List<RenderableEntity> entityList = entityRenderCollector.collect(
                        player1, player2, projectile, currentMap);
                for (RenderableEntity entity : entityList) {
                    entity.draw(g2);
                }
                ui.draw(g2);
            }
        }
    }

    /*
     * Swing gọi hàm này (sau repaint) chỉ khi màn đấu đang hiện. Không vẽ bằng
     * getGraphics(): cách đó bỏ qua CardLayout và đè lên màn đăng nhập.
     *
     *   game thread ─▶ tempScreen ─▶ repaint() ─▶ EDT: paintComponent ─▶ màn hình
     *                  └── synchronized: không hiện khung đang vẽ dở ──┘
     */
    @Override
    protected void paintComponent(Graphics g) {
        super.paintComponent(g);
        if (tempScreen == null) {
            return;
        }
        synchronized (tempScreen) {
            g.drawImage(tempScreen, 0, 0, screenWidth2, screenHeight2, null);
        }
    }

    public void playMusic(int i) {
        music.setFile(i);
        music.play();
        music.loop();
    }

    public void stopMusic() {
        music.stop();
    }

    public void playSE(int i) {
        se.setFile(i);
        se.play();
    }
}
