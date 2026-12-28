package main;

import java.net.URL;
import javax.sound.sampled.AudioInputStream;
import javax.sound.sampled.AudioSystem;
import javax.sound.sampled.Clip;
import javax.sound.sampled.FloatControl;

/**
 * Phát âm thanh theo chỉ số.
 * <pre>
 * ┌────────┬─────────────────┬────────────────────────┐
 * │ chỉ số │ file            │ dùng khi               │
 * ├────────┼─────────────────┼────────────────────────┤
 * │ 0      │ FinalBattle.wav │ nhạc nền               │
 * │ 5      │ hitmonster.wav  │ đánh trúng             │
 * │ 7      │ swingweapon.wav │ vung kiếm              │
 * │ 9      │ cursor.wav      │ di chuyển con trỏ menu │
 * │ 10     │ burning.wav     │ bắn skill              │
 * │ 12     │ gameover.wav    │ kết thúc trận          │
 * └────────┴─────────────────┴────────────────────────┘
 * </pre>
 * Máy không có thiết bị âm thanh (hay gặp trong WSL) thì clip và fc là null:
 * các hàm dưới đây bỏ qua, game chạy tiếp không tiếng.
 * <pre>
 *  Mục lục hàm
 *
 *    Sound        lập bảng chỉ số và file âm thanh
 *    setFile      mở một file; máy không có âm thanh thì bỏ qua
 *    play         phát một lần
 *    loop         phát lặp lại
 *    stop         dừng phát
 *    checkVolume  đổi mức 0..5 sang decibel
 * </pre>
 */
public class Sound {
    Clip clip;
    URL soundUrl[] = new URL[30];
    FloatControl fc;
    int volumeScale = 3;
    float volume;

    public Sound() {
        soundUrl[0] = ResourceLoader.getResource("/sound/FinalBattle.wav");
        soundUrl[4] = ResourceLoader.getResource("/sound/fanfare.wav");
        soundUrl[5] = ResourceLoader.getResource("/sound/hitmonster.wav");
        soundUrl[6] = ResourceLoader.getResource("/sound/receivedamage.wav");
        soundUrl[7] = ResourceLoader.getResource("/sound/swingweapon.wav");
        soundUrl[8] = ResourceLoader.getResource("/sound/levelup.wav");
        soundUrl[9] = ResourceLoader.getResource("/sound/cursor.wav");
        soundUrl[10] = ResourceLoader.getResource("/sound/burning.wav");
        soundUrl[12] = ResourceLoader.getResource("/sound/gameover.wav");
    }

    public void setFile(int i) {
        try {
            AudioInputStream ais = AudioSystem.getAudioInputStream(soundUrl[i]);
            clip = AudioSystem.getClip();
            clip.open(ais);
            fc = (FloatControl) clip.getControl(FloatControl.Type.MASTER_GAIN);
            checkVolume();
        } catch (Exception e) {
        }
    }

    public void play() {
        if (clip != null) clip.start();
    }

    public void loop() {
        if (clip != null) clip.loop(Clip.LOOP_CONTINUOUSLY);
    }

    public void stop() {
        if (clip != null) clip.stop();
    }

    public void checkVolume() {
        switch (volumeScale) {
            case 0:
                volume = -80f;
                break;
            case 1:
                volume = -20f;
                break;
            case 2:
                volume = -12f;
                break;
            case 3:
                volume = -5f;
                break;
            case 4:
                volume = 1f;
                break;
            case 5:
                volume = 6f;
                break;
        }

        if (fc != null) fc.setValue(volume);
    }
}
