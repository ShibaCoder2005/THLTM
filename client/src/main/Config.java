package main;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;

/**
 * Đọc / ghi config.txt.
 * <pre>
 *    dòng 1:  On | Off     toàn màn hình
 *    dòng 2:  0..5         âm lượng nhạc
 *    dòng 3:  0..5         âm lượng hiệu ứng
 * </pre>
 * <pre>
 *  Mục lục hàm
 *
 *    Config      gắn với GamePanel
 *    saveConfig  ghi config.txt (hiện chưa nơi nào gọi)
 *    loadConfig  đọc config.txt khi mở chương trình
 * </pre>
 */
public class Config {
    GamePanel gp;

    public Config(GamePanel gp) {
        this.gp = gp;
    }

    public void saveConfig() {
        try {
            BufferedWriter bw = new BufferedWriter(new FileWriter("config.txt"));

            if (gp.fullScreenOn == true) {
                bw.write("On");
            }

            if (gp.fullScreenOn == false) {
                bw.write("Off");
            }
            bw.newLine();

            bw.write(String.valueOf(gp.music.volumeScale));
            bw.newLine();

            bw.write(String.valueOf(gp.se.volumeScale));
            bw.newLine();

            bw.close();
        } catch (IOException e) {
            e.printStackTrace();
        }
    }

    public void loadConfig() {
        try {
            BufferedReader br = new BufferedReader(new FileReader("config.txt"));

            String s = br.readLine();

            if (s.equals("On")) {
                gp.fullScreenOn = true;
            }

            if (s.equals("Off")) {
                gp.fullScreenOn = false;
            }

            s = br.readLine();
            gp.music.volumeScale = Integer.parseInt(s);

            s = br.readLine();
            gp.se.volumeScale = Integer.parseInt(s);

            br.close();
        } catch (Exception e) {
            e.printStackTrace();
        }
    }
}
