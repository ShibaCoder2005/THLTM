package main;

import java.awt.event.KeyEvent;

import main.input.InputState;
import net.Protocol;

/**
 * Phím khi đang đấu.
 * <pre>
 * ┌───────────┬────────────────────────┬────────────┬────────────┐
 * │ Hành động │ Online (1 người 1 máy) │ Offline P1 │ Offline P2 │
 * ├───────────┼────────────────────────┼────────────┼────────────┤
 * │ Di chuyển │ WASD hoặc mũi tên      │ WASD       │ mũi tên    │
 * │ Chém      │ J, L                   │ J          │ L, Num1    │
 * │ Đỡ (giữ)  │ K, /                   │ K          │ /, Num0    │
 * │ Fireball  │ F, .                   │ F          │ ., Num2    │
 * │ Plasma    │ I, ,                   │ I          │ ,, Num3    │
 * │ Emote     │ 1 2 3 4                │ -          │ -          │
 * │ Khác      │ ESC đầu hàng           │ P tạm dừng │            │
 * └───────────┴────────────────────────┴────────────┴────────────┘
 *
 *  Online: phím giữ ─▶ bit trong onlineButtons; chém/skill ─▶ latch 3 tick.
 * </pre>
 * <pre>
 *  Mục lục hàm
 *
 *    onKeyPressed  bật cờ phím khi đang đấu (online và offline)
 * </pre>
 */
public class PlayInputState implements InputState {

    @Override
    public void onKeyPressed(KeyHandler keyHandler, int code) {
        var gp = keyHandler.getGamePanel();

        if (gp.onlineMode) {
            if (code == KeyEvent.VK_W || code == KeyEvent.VK_UP) {
                gp.onlineButtons |= Protocol.BTN_UP;
            }
            if (code == KeyEvent.VK_S || code == KeyEvent.VK_DOWN) {
                gp.onlineButtons |= Protocol.BTN_DOWN;
            }
            if (code == KeyEvent.VK_A || code == KeyEvent.VK_LEFT) {
                gp.onlineButtons |= Protocol.BTN_LEFT;
            }
            if (code == KeyEvent.VK_D || code == KeyEvent.VK_RIGHT) {
                gp.onlineButtons |= Protocol.BTN_RIGHT;
            }
            if (code == KeyEvent.VK_J || code == KeyEvent.VK_L) {
                gp.onlineLatch(Protocol.BTN_ATTACK);
            }
            if (code == KeyEvent.VK_F || code == KeyEvent.VK_PERIOD) {
                gp.onlineButtons |= Protocol.BTN_SKILL_F;
                gp.onlineLatch(Protocol.BTN_SKILL_F);
            }
            if (code == KeyEvent.VK_I || code == KeyEvent.VK_COMMA) {
                gp.onlineButtons |= Protocol.BTN_SKILL_I;
                gp.onlineLatch(Protocol.BTN_SKILL_I);
            }
            if (code == KeyEvent.VK_K || code == KeyEvent.VK_SLASH) {
                gp.onlineButtons |= Protocol.BTN_BLOCK;
            }
            if (code == KeyEvent.VK_1) {
                gp.onlineSendEmote(Protocol.EMOTE_YAY);
            } else if (code == KeyEvent.VK_2) {
                gp.onlineSendEmote(Protocol.EMOTE_AW);
            } else if (code == KeyEvent.VK_3) {
                gp.onlineSendEmote(Protocol.EMOTE_THANKS);
            } else if (code == KeyEvent.VK_4) {
                gp.onlineSendEmote(Protocol.EMOTE_HAHAHA);
            } else if (code == KeyEvent.VK_ESCAPE) {
                gp.onlineSurrender();
            }
            return;
        }

        var p1 = gp.player1.controls;
        var p2 = gp.player2.controls;

        if (code == KeyEvent.VK_W) {
            p1.upPressed = true;
        }
        if (code == KeyEvent.VK_S) {
            p1.downPressed = true;
        }
        if (code == KeyEvent.VK_A) {
            p1.leftPressed = true;
        }
        if (code == KeyEvent.VK_D) {
            p1.rightPressed = true;
        }
        if (code == KeyEvent.VK_J) {
            p1.attackPressed = true;
        }
        if (code == KeyEvent.VK_F) {
            p1.skillFPressed = true;
        }
        if (code == KeyEvent.VK_I) {
            p1.skillIPressed = true;
        }
        if (code == KeyEvent.VK_K) {
            p1.blockPressed = true;
        }

        if (code == KeyEvent.VK_UP) {
            p2.upPressed = true;
        }
        if (code == KeyEvent.VK_DOWN) {
            p2.downPressed = true;
        }
        if (code == KeyEvent.VK_LEFT) {
            p2.leftPressed = true;
        }
        if (code == KeyEvent.VK_RIGHT) {
            p2.rightPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD1 || code == KeyEvent.VK_L) {
            p2.attackPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD2 || code == KeyEvent.VK_PERIOD) {
            p2.skillFPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD3 || code == KeyEvent.VK_COMMA) {
            p2.skillIPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD0 || code == KeyEvent.VK_SLASH) {
            p2.blockPressed = true;
        }

        if (code == KeyEvent.VK_P) {
            gp.gameState = gp.pauseState;
        }
    }
}
