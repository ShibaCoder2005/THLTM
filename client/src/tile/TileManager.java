package tile;

import java.awt.Graphics2D;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.util.ArrayList;
import javax.imageio.ImageIO;
import main.GamePanel;
import main.ResourceLoader;
import main.UtilityTool;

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

        tile = new Tile[fileNames.size()];
        getTileImage();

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

        loadMap("/maps/arena.txt", 0);
    }

    public void getTileImage() {
        for (int i = 0; i < fileNames.size(); i++) {
            String fileName = fileNames.get(i);
            boolean collision = collisionStatus.get(i).equals("true");
            setup(i, fileName, collision);
        }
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
        }
    }

    public void draw(Graphics2D g2) {
        int worldCol = 0;
        int worldRow = 0;

        while (worldCol < gp.maxWorldCol && worldRow < gp.maxWorldRow) {
            int tileNum = mapTileNum[gp.currentMap][worldCol][worldRow];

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
