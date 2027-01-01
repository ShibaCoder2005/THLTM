package main;

import java.awt.BasicStroke;
import java.awt.Color;
import java.awt.Font;
import java.awt.FontFormatException;
import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import javax.imageio.ImageIO;

import entity.Fighter;
import net.Protocol;

/**
 * Vẽ mọi lớp chữ và thanh máu đè lên bản đồ.
 * <pre>
 *  draw() theo gameState:
 *    title ─▶ menu | play ─▶ HUD | pause ─▶ HUD + "Tạm Dừng" | gameOver ─▶ kết quả
 *
 *  HUD khi đang đấu:
 * ┌───────────────────────────────────────────────────────────────────┐
 * │  P1                          99s                           P2     │
 * │  [██████████░░░]            x2 DMG               [████████░░░░░]  │
 * │                                                                   │
 * │  thông báo sát thương (offline)                                   │
 * │                               3  (đếm ngược)                      │
 * │                                                                   │
 * │  gợi ý phím                                          Ping: 5 ms   │
 * └───────────────────────────────────────────────────────────────────┘
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    + UI                   nạp font chữ
 *    + addMessage           thêm một thông báo ngắn
 *    + draw                 chọn phần cần vẽ theo gameState
 *    - drawOnlineHud        ping, đồng hồ, nhãn x2, số đếm ngược
 *    - drawFighterBars      thanh máu và tên một đấu sĩ
 *    + drawMessage          các thông báo đang hiện, tự tắt sau 2 giây
 *    - drawControlsHint     dòng gợi ý phím ở cạnh dưới
 *    + drawTitleScreen      menu chính (offline)
 *    + drawPauseScreen      màn tạm dừng
 *    + drawGameOverScreen   màn kết quả
 *    + drawSubWindow        khung nền bo góc
 *    + getXforCenteredText  tính x để chữ nằm giữa màn hình
 * </pre>
 */
public class UI {
    GamePanel gp;
    Graphics2D g2;
    Font uiFont;
    public ArrayList<String> message = new ArrayList<>();
    ArrayList<Integer> messageCounter = new ArrayList<>();
    public int commandNum = 0;

    public UI(GamePanel gp) {
        this.gp = gp;

        try (InputStream is = ResourceLoader.getResourceAsStream("/font/x12y16pxMaruMonica.ttf")) {
            if (is == null) {
                throw new IOException("Missing font: /font/x12y16pxMaruMonica.ttf");
            }
            uiFont = Font.createFont(Font.TRUETYPE_FONT, is);
        } catch (FontFormatException | IOException e) {
            uiFont = new Font("SansSerif", Font.BOLD, 32);
            e.printStackTrace();
        }
    }

    public void addMessage(String text) {
        message.add(text);
        messageCounter.add(0);
    }

    public void draw(Graphics2D g2) {
        this.g2 = g2;
        g2.setFont(uiFont);
        g2.setColor(Color.white);

        if (gp.gameState == gp.titleState) {
            drawTitleScreen();
        }
        if (gp.gameState == gp.playState) {
            drawFighterBars(gp.player1, gp.tileSize, gp.tileSize / 2, new Color(40, 120, 220));
            drawFighterBars(gp.player2, gp.screenWidth - gp.tileSize * 6, gp.tileSize / 2, new Color(210, 60, 70));
            if (gp.onlineMode) {
                drawOnlineHud();
            }
            drawMessage();
            drawControlsHint();
        }
        if (gp.gameState == gp.pauseState) {
            drawFighterBars(gp.player1, gp.tileSize, gp.tileSize / 2, new Color(40, 120, 220));
            drawFighterBars(gp.player2, gp.screenWidth - gp.tileSize * 6, gp.tileSize / 2, new Color(210, 60, 70));
            drawPauseScreen();
        }
        if (gp.gameState == gp.gameOverState) {
            drawGameOverScreen();
        }
    }

    /* Chỉ online: ping, đồng hồ Sudden Death, nhãn x2, số đếm ngược */
    private void drawOnlineHud() {
        int ping = gp.netManager != null ? gp.netManager.getPingMs() : 0;
        g2.setFont(g2.getFont().deriveFont(Font.BOLD, 20f));
        g2.setColor(new Color(140, 255, 160));
        g2.drawString("Ping: " + ping + " ms", gp.screenWidth - gp.tileSize * 3, gp.screenHeight - 16);

        if (gp.onlineSpectator) {
            String specTag = gp.replayMode ? "[REPLAY - ESC: Quay lai]" : "[SPECTATING - ESC: Thoat]";
            g2.setFont(g2.getFont().deriveFont(Font.BOLD, 22f));
            int sx = getXforCenteredText(specTag);
            g2.setColor(new Color(255, 220, 120));
            g2.drawString(specTag, sx, gp.screenHeight - 16);
        }

        if (gp.onlineMatchPaused) {
            String pTag = "[DOI THU MAT KET NOI - CHO " + gp.onlinePauseGraceSec + "s]";
            g2.setFont(g2.getFont().deriveFont(Font.BOLD, 28f));
            int px = getXforCenteredText(pTag);
            int py = gp.screenHeight / 2 - 20;
            g2.setColor(new Color(0, 0, 0, 180));
            g2.fillRoundRect(px - 20, py - 34, g2.getFontMetrics().stringWidth(pTag) + 40, 50, 12, 12);
            g2.setColor(new Color(255, 210, 90));
            g2.drawString(pTag, px, py);
        }

        if ((gp.onlineModeFlags & Protocol.MODE_SUDDEN_DEATH) != 0) {
            String timer = gp.onlineRemainingSec + "s";
            g2.setFont(g2.getFont().deriveFont(Font.BOLD, 42f));
            int x = getXforCenteredText(timer);
            g2.setColor(Color.BLACK);
            g2.drawString(timer, x + 2, gp.tileSize + 2);
            g2.setColor(gp.onlineRemainingSec <= 15 ? new Color(255, 90, 90) : Color.YELLOW);
            g2.drawString(timer, x, gp.tileSize);
        }

        if ((gp.onlineModeFlags & Protocol.MODE_DOUBLE_DAMAGE) != 0) {
            String badge = "x2 DMG";
            g2.setFont(g2.getFont().deriveFont(Font.BOLD, 22f));
            int x = getXforCenteredText(badge);
            g2.setColor(new Color(255, 140, 40));
            g2.drawString(badge, x, gp.tileSize + 26);
        }

        long elapsedSec = (System.currentTimeMillis() - gp.onlineMatchStartMs) / 1000L;
        int cdLeft = gp.onlineCountdownSec - (int) elapsedSec;
        if (cdLeft > 0) {
            String cdText = String.valueOf(cdLeft);
            g2.setFont(g2.getFont().deriveFont(Font.BOLD, 120f));
            int x = getXforCenteredText(cdText);
            int y = gp.screenHeight / 2;
            g2.setColor(Color.BLACK);
            g2.drawString(cdText, x + 4, y + 4);
            g2.setColor(Color.WHITE);
            g2.drawString(cdText, x, y);
        }
    }

    private void drawFighterBars(Fighter fighter, int x, int y, Color hpColor) {
        int barWidth = gp.tileSize * 5;
        int barHeight = gp.tileSize / 2;
        int arcWidth = 15;
        int arcHeight = 15;

        g2.setFont(g2.getFont().deriveFont(Font.BOLD, 22f));
        g2.setColor(Color.white);
        g2.drawString(fighter.displayName, x, y - 6);

        double healthPercentage = (double) fighter.combat.life / fighter.combat.maxLife;
        if (healthPercentage < 0) {
            healthPercentage = 0;
        }
        int currentHealthBarWidth = (int) (barWidth * healthPercentage);

        g2.setColor(Color.WHITE);
        g2.fillRoundRect(x, y, barWidth, barHeight, arcWidth, arcHeight);
        g2.setColor(hpColor);
        g2.fillRoundRect(x, y, currentHealthBarWidth, barHeight, arcWidth, arcHeight);
        g2.setStroke(new BasicStroke(4));
        g2.setColor(Color.BLACK);
        g2.drawRoundRect(x, y, barWidth, barHeight, arcWidth, arcHeight);
        g2.setStroke(new BasicStroke(1));
    }

    /* Mỗi thông báo sống 120 khung (2 giây) */
    public void drawMessage() {
        int messageX = gp.tileSize;
        int messageY = gp.tileSize * 4;
        g2.setFont(g2.getFont().deriveFont(Font.BOLD, 28f));

        for (int i = 0; i < message.size(); i++) {
            if (message.get(i) != null) {
                g2.setColor(Color.black);
                g2.drawString(message.get(i), messageX + 2, messageY + 2);
                g2.setColor(Color.white);
                g2.drawString(message.get(i), messageX, messageY);

                int counter = messageCounter.get(i) + 1;
                messageCounter.set(i, counter);
                messageY += 32;

                if (messageCounter.get(i) > 120) {
                    message.remove(i);
                    messageCounter.remove(i);
                    i--;
                }
            }
        }
    }

    private void drawControlsHint() {
        g2.setFont(g2.getFont().deriveFont(Font.PLAIN, 16f));
        g2.setColor(new Color(255, 255, 255, 180));
        if (gp.onlineMode) {
            g2.drawString("WASD di chuyen | J chem | K do | F lua | I plasma | 1-4 Emote | ESC Dau hang",
                    gp.tileSize, gp.screenHeight - 16);
        } else {
            g2.drawString("P1: WASD  J chem  K do  F lua  I plasma", gp.tileSize, gp.screenHeight - 28);
            g2.drawString("P2: Mui ten  L chem  / do  . lua  , plasma", gp.tileSize, gp.screenHeight - 10);
        }
    }

    public void drawTitleScreen() {
        BufferedImage image;
        UtilityTool uTool = new UtilityTool();
        try (InputStream bgStream = ResourceLoader.getResourceAsStream("/maps/background_1.png")) {
            if (bgStream != null) {
                image = ImageIO.read(bgStream);
                image = uTool.scaleImage(image, gp.screenWidth, gp.screenHeight);
                g2.drawImage(image, 0, 0, null);
            } else {
                g2.setColor(Color.black);
                g2.fillRect(0, 0, gp.screenWidth, gp.screenHeight);
            }
        } catch (IOException e) {
            g2.setColor(Color.black);
            g2.fillRect(0, 0, gp.screenWidth, gp.screenHeight);
        }

        g2.setFont(g2.getFont().deriveFont(Font.BOLD, 96F));
        String text = "BKPvP";
        int x = getXforCenteredText(text);
        int y = gp.tileSize * 3;

        drawSubWindow(x - 80, y - 80, 520, 420);

        g2.setColor(Color.gray);
        g2.drawString(text, x + 5, y + gp.tileSize + 5);
        g2.setColor(Color.white);
        g2.drawString(text, x, y + gp.tileSize);

        g2.setFont(g2.getFont().deriveFont(Font.BOLD, 36F));
        text = "Dau truong 1 vs 1";
        x = getXforCenteredText(text);
        y += gp.tileSize * 2;
        g2.drawString(text, x, y);

        g2.setFont(g2.getFont().deriveFont(Font.BOLD, 42F));
        text = "BAT DAU";
        x = getXforCenteredText(text);
        y += gp.tileSize * 2;
        g2.drawString(text, x, y);
        if (commandNum == 0) {
            g2.drawString(">", x - 48, y);
        }

        text = "THOAT";
        x = getXforCenteredText(text);
        y += gp.tileSize;
        g2.drawString(text, x, y);
        if (commandNum == 1) {
            g2.drawString(">", x - 48, y);
        }
    }

    public void drawPauseScreen() {
        g2.setFont(g2.getFont().deriveFont(Font.PLAIN, 80F));
        String text = "Tam Dung";
        int x = getXforCenteredText(text);
        int y = gp.screenHeight / 2;
        g2.drawString(text, x, y);
    }

    public void drawGameOverScreen() {
        g2.setColor(new Color(0, 0, 0, 150));
        g2.fillRect(0, 0, gp.screenWidth, gp.screenHeight);

        g2.setFont(g2.getFont().deriveFont(Font.BOLD, 90f));
        String text = gp.winnerName.equals("Hoa") ? "Hoa nhau!" : gp.winnerName + " thang!";
        int x = getXforCenteredText(text);
        int y = gp.tileSize * 4;
        g2.setColor(Color.black);
        g2.drawString(text, x, y);
        g2.setColor(Color.white);
        g2.drawString(text, x - 4, y - 4);

        if (gp.onlineMode) {
            g2.setFont(g2.getFont().deriveFont(Font.BOLD, 28f));
            if (!gp.onlineEndReason.isEmpty()) {
                int rx = getXforCenteredText(gp.onlineEndReason);
                g2.setColor(new Color(255, 220, 130));
                g2.drawString(gp.onlineEndReason, rx, y + 48);
            }
            if (!gp.onlineEloText.isEmpty()) {
                int ex = getXforCenteredText(gp.onlineEloText);
                g2.setColor(new Color(140, 235, 255));
                g2.drawString(gp.onlineEloText, ex, y + 86);
            }
        }

        g2.setFont(g2.getFont().deriveFont(50f));
        if (gp.onlineMode && gp.onlineSpectator) {
            text = "Back";
            x = getXforCenteredText(text);
            y += gp.tileSize * 3;
            g2.setColor(Color.white);
            g2.drawString(text, x, y);
            g2.drawString(">", x - 40, y);
            return;
        }
        text = gp.onlineMode ? "Ready" : "Dau lai";
        x = getXforCenteredText(text);
        y += gp.tileSize * 3;
        g2.setColor(Color.white);
        g2.drawString(text, x, y);
        if (commandNum == 0) {
            g2.drawString(">", x - 40, y);
        }

        text = gp.onlineMode ? "Back" : "Ve menu";
        x = getXforCenteredText(text);
        y += 55;
        g2.drawString(text, x, y);
        if (commandNum == 1) {
            g2.drawString(">", x - 40, y);
        }
    }

    public void drawSubWindow(int x, int y, int width, int height) {
        g2.setColor(new Color(0, 0, 0, 180));
        g2.fillRoundRect(x, y, width, height, 35, 35);
        g2.setColor(new Color(255, 255, 255));
        g2.setStroke(new BasicStroke(5));
        g2.drawRoundRect(x + 5, y + 5, width - 10, height - 10, 25, 25);
        g2.setStroke(new BasicStroke(1));
    }

    public int getXforCenteredText(String text) {
        int length = (int) g2.getFontMetrics().getStringBounds(text, g2).getWidth();
        return gp.screenWidth / 2 - length / 2;
    }
}
