package tile;

import java.awt.Color;
import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.util.ArrayList;
import javax.imageio.ImageIO;
import main.GamePanel;
import main.ResourceLoader;
import main.UtilityTool;
import net.Protocol;

/**
 * Nạp loại ô và 2 bản đồ, vẽ nền.
 * <pre>
 *    res/maps/tiledate.txt : cặp dòng (tên ảnh, true/false chặn đường)
 *    res/maps/arena.txt    : 12 dòng x 20 số   ─▶ map 0
 *    res/maps/volcano.txt  : 12 dòng x 20 số   ─▶ map 1  (4 = dung nham, vẽ bằng code)
 *
 *  Sửa file map thì phải sửa bản đồ tích hợp trong server/src/map_mode.c.
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    + TileManager    đọc danh sách ô, nạp ảnh và hai bản đồ
 *    + getTileImage   nạp ảnh cho mọi loại ô
 *    - setupLavaTile  tự vẽ ô dung nham (không có file ảnh)
 *    + setup          nạp ảnh một loại ô
 *    + loadMap        đọc file bản đồ vào mảng
 *    + draw           vẽ các ô nền
 * </pre>
 */
public class TileManager {
    GamePanel gp;
    public Tile[] tile;
    public int mapTileNum[][][];
    ArrayList<String> fileNames = new ArrayList<>();
    ArrayList<String> collisionStatus = new ArrayList<>();

    public TileManager(GamePanel gp) {
        this.gp = gp;

        InputStream is = ResourceLoader.getResourceAsStream("/maps/tiledate.txt");
        if (is == null) {
            throw new RuntimeException("Missing resource: /maps/tiledate.txt");
        }
        BufferedReader br = new BufferedReader(new InputStreamReader(is));

        String line;
        try {
            while ((line = br.readLine()) != null) {
                fileNames.add(line);
                collisionStatus.add(br.readLine());
            }
        } catch (IOException e) {
            e.printStackTrace();
        }

        int tileCount = Math.max(fileNames.size(), Protocol.TILE_LAVA_ID + 1);
        tile = new Tile[tileCount];
        getTileImage();
        setupLavaTile(Protocol.TILE_LAVA_ID);

        is = ResourceLoader.getResourceAsStream("/maps/arena.txt");
        if (is == null) {
            throw new RuntimeException("Missing resource: /maps/arena.txt");
        }
        br = new BufferedReader(new InputStreamReader(is));
        try {
            java.util.List<String> mapLines = new ArrayList<>();
            while ((line = br.readLine()) != null) {
                if (!line.isBlank()) {
                    mapLines.add(line);
                }
            }
            br.close();

            gp.maxWorldCol = mapLines.get(0).split(" ").length;
            gp.maxWorldRow = mapLines.size();
            mapTileNum = new int[gp.maxMap][gp.maxWorldCol][gp.maxWorldRow];
        } catch (IOException e) {
            System.out.println("Exception!");
        }

        loadMap("/maps/arena.txt", Protocol.MAP_ARENA_CLASSIC);
        loadMap("/maps/volcano.txt", Protocol.MAP_VOLCANO_LAVA);
    }

    public void getTileImage() {
        for (int i = 0; i < fileNames.size(); i++) {
            String fileName = fileNames.get(i);
            boolean collision = collisionStatus.get(i).equals("true");
            setup(i, fileName, collision);
        }
    }

    private void setupLavaTile(int index) {
        int s = gp.tileSize;
        BufferedImage img = new BufferedImage(s, s, BufferedImage.TYPE_INT_ARGB);
        Graphics2D g = img.createGraphics();
        g.setColor(new Color(205, 55, 18));
        g.fillRect(0, 0, s, s);
        g.setColor(new Color(245, 130, 28));
        g.fillOval(s / 8, s / 6, s / 2, s / 3);
        g.fillOval(s / 2, s / 2, s / 3, s / 3);
        g.setColor(new Color(255, 220, 85));
        g.fillOval(s / 4, s / 4, s / 5, s / 6);
        g.fillOval((int) (s * 0.62), (int) (s * 0.58), s / 6, s / 7);
        g.dispose();

        tile[index] = new Tile();
        tile[index].image = img;
        tile[index].collision = false; // Ô nguy hiểm vẫn đi qua được (server trừ 2 HP mỗi 30 tick)
    }

    public void setup(int index, String imageName, boolean collision) {
        UtilityTool uTool = new UtilityTool();

        try (InputStream imageStream = ResourceLoader.getResourceAsStream("/tiles/" + imageName)) {
            if (imageStream == null) {
                throw new IOException("Missing tile image: /tiles/" + imageName);
            }
            tile[index] = new Tile();
            tile[index].image = ImageIO.read(imageStream);
            tile[index].image = uTool.scaleImage(
                    tile[index].image,
                    gp.tileSize,
                    gp.tileSize,
                    true);
            tile[index].collision = collision;
        } catch (IOException e) {
            e.printStackTrace();
        }
    }

    public void loadMap(String filePath, int map) {
        try {
            InputStream is = ResourceLoader.getResourceAsStream(filePath);
            if (is == null) {
                throw new RuntimeException("Missing map resource: " + filePath);
            }
            BufferedReader br = new BufferedReader(new InputStreamReader(is));

            int col = 0;
            int row = 0;

            while (col < gp.maxWorldCol && row < gp.maxWorldRow) {
                String line = br.readLine();
                if (line == null) {
                    break;
                }

                while (col < gp.maxWorldCol) {
                    String numbers[] = line.split(" ");
                    int num = Integer.parseInt(numbers[col]);

                    mapTileNum[map][col][row] = num;
                    col++;
                }

                if (col == gp.maxWorldCol) {
                    col = 0;
                    row++;
                }
            }
            br.close();
        } catch (Exception e) {
            e.printStackTrace();
        }
    }

    public void draw(Graphics2D g2) {
        int worldCol = 0;
        int worldRow = 0;

        while (worldCol < gp.maxWorldCol && worldRow < gp.maxWorldRow) {
            int tileNum = mapTileNum[gp.currentMap][worldCol][worldRow];
            if (tileNum < 0 || tileNum >= tile.length || tile[tileNum] == null) {
                tileNum = 0;
            }

            int worldX = worldCol * gp.tileSize;
            int worldY = worldRow * gp.tileSize;
            int screenX = worldX - gp.cameraX;
            int screenY = worldY - gp.cameraY;

            if (worldX + gp.tileSize > gp.cameraX &&
                    worldX - gp.tileSize < gp.cameraX + gp.screenWidth &&
                    worldY + gp.tileSize > gp.cameraY &&
                    worldY - gp.tileSize < gp.cameraY + gp.screenHeight) {
                g2.drawImage(tile[tileNum].image, screenX, screenY, null);
            }

            worldCol++;

            if (worldCol == gp.maxWorldCol) {
                worldCol = 0;
                worldRow++;
            }
        }
    }
}
