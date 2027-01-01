package net;

/**
 * PacketModels - mỗi record ứng với một struct trong protocol.h.
 * <pre>
 * ┌──────────────────┬─────────────────────────┬───────┐
 * │ record           │ struct C                │ chiều │
 * ├──────────────────┼─────────────────────────┼───────┤
 * │ LoginResp        │ tcp_login_resp_t        │ S→C   │
 * │ RoomInfo         │ tcp_room_info_t         │ S→C   │
 * │ RoomUpdate       │ tcp_room_update_t       │ S→C   │
 * │ GameStart        │ tcp_game_start_t        │ S→C   │
 * │ GameOver         │ tcp_game_over_t         │ S→C   │
 * │ EloUpdate        │ tcp_elo_update_t        │ S→C   │
 * │ LeaderboardEntry │ tcp_leaderboard_entry_t │ S→C   │
 * │ ChatMessage      │ tcp_chat_msg_t          │ C↔S   │
 * │ FighterState     │ fighter_state_t         │ S→C   │
 * │ ProjectileState  │ projectile_state_t      │ S→C   │
 * │ WorldSnapshot    │ world_snapshot_pkt_t    │ S→C   │
 * └──────────────────┴─────────────────────────┴───────┘
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *      - PacketModels      chặn tạo đối tượng (lớp chỉ chứa các record ở bảng trên)
 *
 *    record: chỉ chứa dữ liệu
 *      + TcpFrame          một frame TCP đã tách
 *      + LoginResp         hồ sơ người chơi
 *      + RoomInfo          một dòng trong danh sách phòng
 *      + RoomUpdate        trạng thái đầy đủ của phòng
 *      + GameStart         thông tin vào trận
 *      + GameOver          kết quả trận
 *      + EloUpdate         thay đổi Elo
 *      + LeaderboardEntry  một dòng bảng xếp hạng
 *      + ChatMessage       một tin chat
 *      + FighterState      trạng thái một đấu sĩ
 *      + ProjectileState   trạng thái một viên đạn
 *      + WorldSnapshot     toàn cảnh trận ở một tick
 * </pre>
 */
public final class PacketModels {
    private PacketModels() {
    }

    public record TcpFrame(int opcode, int status, int seq, byte[] payload) {
    }

    public record LoginResp(int userId, int elo, int wins, int losses, String username) {
    }

    public record RoomInfo(int roomId, String roomName, int playerCount, int status, int mapId, int modeFlags) {
    }

    public record MatchFound(int roomId, String opponentName) {
    }

    public record ReplayInfo(int matchId, int mapId, int modeFlags, int frameCount, int totalBytes) {
        @Override
        public String toString() {
            return String.format("Match #%d (%s, %d frames, %d B)",
                    matchId, Protocol.mapName(mapId), frameCount, totalBytes);
        }
    }

    public record ReplayMeta(int matchId, int totalBytes, int totalChunks) {
    }

    public record ReplayChunk(int chunkIdx, byte[] data) {
    }

    public record RoomUpdate(
            int roomId,
            String roomName,
            int mapId,
            int modeFlags,
            boolean p1Ready,
            boolean p2Ready,
            int p1UserId,
            int p2UserId,
            int p1Elo,
            int p2Elo,
            String p1Name,
            String p2Name) {
    }

    public record GameStart(
            int sessionToken,
            int roomId,
            int udpPort,
            int yourSlot,
            int mapId,
            int modeFlags,
            int countdownSec) {
    }

    public record GameOver(int winnerUserId, int reason, int p1Hp, int p2Hp) {
    }

    public record EloUpdate(int oldElo, int newElo, int delta) {
    }

    public record LeaderboardEntry(int userId, int elo, int wins, int losses, String username) {
    }

    public record ChatMessage(String sender, String text) {
    }

    public record FighterState(
            int posX,
            int posY,
            int hp,
            int direction,
            int stateFlags,
            int spriteNum,
            int attackCounter,
            int skillCooldown,
            int emoteId) {
    }

    public record ProjectileState(
            boolean active,
            int owner,
            int projType,
            int direction,
            int posX,
            int posY) {
    }

    public record WorldSnapshot(
            int seq,
            long serverTick,
            int remainingSec,
            int mapId,
            int modeFlags,
            FighterState p1,
            FighterState p2,
            ProjectileState[] projs) {
    }
}
