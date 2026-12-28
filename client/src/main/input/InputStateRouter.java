package main.input;

import java.util.HashMap;
import java.util.Map;

import main.GameOverInputState;
import main.GamePanel;
import main.KeyHandler;
import main.PauseInputState;
import main.PlayInputState;
import main.TitleInputState;

/**
 * Chọn bộ xử lý phím theo gameState.
 * <pre>
 *    gameState ─┬─ title    ─▶ TitleInputState
 *               ├─ play     ─▶ PlayInputState
 *               ├─ pause    ─▶ PauseInputState
 *               └─ gameOver ─▶ GameOverInputState
 * </pre>
 * <pre>
 *  Mục lục hàm
 *
 *    InputStateRouter  lập bảng gameState và lớp xử lý
 *    dispatch          chuyển phím cho lớp xử lý của màn hiện tại
 * </pre>
 */
public class InputStateRouter {

    private final Map<Integer, InputState> statesByGameState = new HashMap<>();

    public InputStateRouter(GamePanel gp) {
        statesByGameState.put(gp.titleState, new TitleInputState());
        statesByGameState.put(gp.playState, new PlayInputState());
        statesByGameState.put(gp.pauseState, new PauseInputState());
        statesByGameState.put(gp.gameOverState, new GameOverInputState());
    }

    public void dispatch(KeyHandler keyHandler, int keyCode) {
        InputState state = statesByGameState.get(keyHandler.getGamePanel().gameState);
        if (state != null) {
            state.onKeyPressed(keyHandler, keyCode);
        }
    }
}
