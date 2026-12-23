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
import entity.role.RenderableEntity;
import tile.TileManager;

public class GamePanel extends JPanel implements Runnable {
    final int originalTileSize = 32;
    final int scale = 2;
    public final int tileSize = originalTileSize * scale;
    public final int maxScreenCol = 20;
    public final int maxScreenRow = 12;
    public final int screenWidth = tileSize * maxScreenCol;
    public final int screenHeight = tileSize * maxScreenRow;

    public int maxWorldCol = 20;
    public int maxWorldRow = 12;
    public final int maxMap = 1;
    public int currentMap = 0;
    public int cameraX = 0;
    public int cameraY = 0;

    public int gameState;
    public final int titleState = 0;
    public final int playState = 1;
    public final int pauseState = 2;
    public final int gameOverState = 6;
    public String winnerName = "";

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
        if (gameState != playState) {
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
        for (int i = 0; i < projectile[0].length; i++) {
            if (projectile[currentMap][i] != null) {
                projectile[currentMap][i].flags.alive = false;
                projectile[currentMap][i] = null;
            }
        }
    }

    public void setFullScreen() {
        GraphicsEnvironment ge = GraphicsEnvironment.getLocalGraphicsEnvironment();
        GraphicsDevice gd = ge.getDefaultScreenDevice();
        gd.setFullScreenWindow(Main.window);

        screenWidth2 = Main.window.getWidth();
        screenHeight2 = Main.window.getHeight();
    }

    public void startGameThread() {
        gameThread = new Thread(this);
        gameThread.start();
    }

    @Override
    public void run() {
        double drawInterval = 1_000_000_000 / FPS;
        double delta = 0;
        long lastTime = System.nanoTime();
        long currentTime;
        long timer = 0;

        while (gameThread != null) {
            currentTime = System.nanoTime();
            delta += (currentTime - lastTime) / drawInterval;
            timer += (currentTime - lastTime);
            lastTime = currentTime;

            if (delta >= 1) {
                update();
                drawToTempScreen();
                drawToScreen();
                delta--;
            }

            if (timer >= 1_000_000_000) {
                timer = 0;
            }
        }
    }

    public void update() {
        if (gameState == playState) {
            player1.update();
            player2.update();
            entitySlotUpdater.updateSlots(projectile, currentMap);
        }
    }

    public void drawToTempScreen() {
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

    public void drawToScreen() {
        Graphics g = getGraphics();
        if (g == null) {
            return;
        }
        g.drawImage(tempScreen, 0, 0, screenWidth2, screenHeight2, null);
        g.dispose();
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
