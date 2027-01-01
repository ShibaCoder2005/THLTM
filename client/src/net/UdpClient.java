package net;

import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.Consumer;

import net.PacketModels.WorldSnapshot;

/**
 * UdpClient - kênh thời gian thực (port 5501), chỉ tồn tại trong một trận.
 * <pre>
 *  GỬI  (game thread gọi tickSend 60 lần/giây)
 *    chưa nhận ACK?  ─▶ gửi HANDSHAKE (lặp lại vì UDP có thể mất)
 *    buttons = phím đang giữ + phím chém/skill còn hạn (giữ 3 tick)
 *    gửi INPUT (kèm emote đang chờ)
 *    mỗi 1000 ms     ─▶ gửi PING
 *
 *  NHẬN (luồng "bkpvp-udp-reader")
 *    magic 0x55? ─┬─ HANDSHAKE_ACK ─▶ ngừng gửi handshake
 *                 ├─ PONG          ─▶ RTT = bây giờ - timestamp trong gói
 *                 └─ SNAPSHOT      ─▶ seq mới hơn? ─▶ giải mã ─▶ onSnapshot
 *
 *  Client KHÔNG gửi HEARTBEAT: INPUT 60Hz đã đủ để server biết còn kết nối.
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    + UdpClient              mở socket UDP, tạo luồng đọc
 *    + getPingMs              độ trễ gần nhất
 *    + isHandshakeAcked       server đã nhận handshake chưa (hiện chưa nơi nào gọi)
 *    + latchActionButtons     giữ phím chém, kỹ năng trong 3 gói
 *    + queueEmote             gửi biểu cảm, kèm lại trong INPUT kế tiếp
 *    + sendHandshakeIfNeeded  gửi HANDSHAKE nếu chưa được xác nhận
 *    + tickSend               gửi INPUT mỗi tick, PING mỗi giây
 *    - nextSeq                số thứ tự gói kế tiếp
 *    - sendRaw                gửi mảng byte ra socket
 *    - recvLoop               vòng nhận: ACK, PONG, SNAPSHOT
 *    + close                  dừng luồng đọc và đóng socket
 * </pre>
 */
public class UdpClient {
    private final DatagramSocket socket;
    private final InetAddress serverAddr;
    private final int serverPort;
    private final int sessionToken;
    private final int mySlot;
    private final Consumer<WorldSnapshot> onSnapshot;

    private final AtomicBoolean running = new AtomicBoolean(true);
    private final AtomicBoolean handshakeAcked = new AtomicBoolean(false);
    private final AtomicInteger seq = new AtomicInteger(1);
    private final AtomicInteger pingMs = new AtomicInteger(0);

    private boolean hasSnapshotSeq = false;
    private int lastSnapshotSeq = 0;

    private int attackLatch = 0;
    private int skillFLatch = 0;
    private int skillILatch = 0;
    private int pendingEmote = Protocol.EMOTE_NONE;
    private int frameCounter = 0;
    private long lastSendMs = 0L;
    private long lastPingMs = 0L;

    private final Thread recvThread;

    public UdpClient(String host, int port, int sessionToken, int mySlot,
                     Consumer<WorldSnapshot> onSnapshot) throws IOException {
        this.serverAddr = InetAddress.getByName(host);
        this.serverPort = port;
        this.sessionToken = sessionToken;
        this.mySlot = mySlot;
        this.onSnapshot = onSnapshot;
        this.socket = new DatagramSocket();
        this.socket.setSoTimeout(250);

        this.recvThread = new Thread(this::recvLoop, "bkpvp-udp-reader");
        this.recvThread.setDaemon(true);
        this.recvThread.start();
    }

    public int getPingMs() {
        return pingMs.get();
    }

    public boolean isHandshakeAcked() {
        return handshakeAcked.get();
    }

    /* Sticky input: bấm chém/skill rất nhanh vẫn nằm trong 3 gói INPUT liên tiếp */
    public synchronized void latchActionButtons(int pressedButtons) {
        if (mySlot == Protocol.SLOT_SPECTATOR) {
            return;
        }
        if ((pressedButtons & Protocol.BTN_ATTACK) != 0) {
            attackLatch = Protocol.STICKY_LATCH_FRAMES;
        }
        if ((pressedButtons & Protocol.BTN_SKILL_F) != 0) {
            skillFLatch = Protocol.STICKY_LATCH_FRAMES;
        }
        if ((pressedButtons & Protocol.BTN_SKILL_I) != 0) {
            skillILatch = Protocol.STICKY_LATCH_FRAMES;
        }
    }

    /* Gửi EMOTE ngay, đồng thời gắn vào gói INPUT kế tiếp phòng khi gói này mất */
    public synchronized void queueEmote(int emoteId) {
        if (mySlot == Protocol.SLOT_SPECTATOR) {
            return;
        }
        if (emoteId >= Protocol.EMOTE_YAY && emoteId <= Protocol.EMOTE_HAHAHA) {
            pendingEmote = emoteId;
            sendRaw(PacketCodec.encodeUdpEmote(nextSeq(), sessionToken, emoteId));
        }
    }

    public void sendHandshakeIfNeeded() {
        if (!handshakeAcked.get()) {
            sendRaw(PacketCodec.encodeUdpHandshake(nextSeq(), sessionToken, mySlot));
        }
    }

    /* Được gọi mỗi tick game khi đang đấu */
    public synchronized void tickSend(int heldButtons) {
        if (!running.get()) {
            return;
        }
        long nowMs = System.currentTimeMillis();
        sendHandshakeIfNeeded();

        /* Khán giả (chỉ đọc): chỉ gửi HEARTBEAT và PING, tuyệt đối không gửi INPUT */
        if (mySlot == Protocol.SLOT_SPECTATOR) {
            if (nowMs - lastSendMs >= 500L) {
                lastSendMs = nowMs;
                sendRaw(PacketCodec.encodeUdpHeartbeat(nextSeq(), sessionToken));
            }
            if (nowMs - lastPingMs >= Protocol.PING_INTERVAL_MS) {
                lastPingMs = nowMs;
                sendRaw(PacketCodec.encodeUdpPing(nextSeq(), sessionToken, System.nanoTime() / 1_000_000L));
            }
            return;
        }

        int buttons = heldButtons;
        if (attackLatch > 0) {
            buttons |= Protocol.BTN_ATTACK;
            attackLatch--;
        }
        if (skillFLatch > 0) {
            buttons |= Protocol.BTN_SKILL_F;
            skillFLatch--;
        }
        if (skillILatch > 0) {
            buttons |= Protocol.BTN_SKILL_I;
            skillILatch--;
        }

        int emote = pendingEmote;
        pendingEmote = Protocol.EMOTE_NONE;

        sendRaw(PacketCodec.encodeUdpInput(nextSeq(), sessionToken, frameCounter++, buttons, emote));
        lastSendMs = nowMs;

        if (nowMs - lastPingMs >= Protocol.PING_INTERVAL_MS) {
            lastPingMs = nowMs;
            sendRaw(PacketCodec.encodeUdpPing(nextSeq(), sessionToken, System.nanoTime() / 1_000_000L));
        }
    }

    private int nextSeq() {
        return seq.getAndIncrement() & 0xFFFF;
    }

    private void sendRaw(byte[] data) {
        try {
            DatagramPacket pkt = new DatagramPacket(data, data.length, serverAddr, serverPort);
            socket.send(pkt);
        } catch (IOException ignored) {
        }
    }

    /* Timeout 250 ms để vòng lặp kiểm tra được cờ running */
    private void recvLoop() {
        byte[] buf = new byte[Protocol.MAX_UDP_PACKET];
        while (running.get()) {
            DatagramPacket pkt = new DatagramPacket(buf, buf.length);
            try {
                socket.receive(pkt);
            } catch (IOException e) {
                continue;
            }
            if (pkt.getLength() < Protocol.UDP_HEADER_LEN) {
                continue;
            }
            int magic = buf[0] & 0xFF;
            if (magic != Protocol.UDP_MAGIC) {
                continue;
            }
            int opcode = buf[1] & 0xFF;
            int pktSeq = ((buf[2] & 0xFF) << 8) | (buf[3] & 0xFF);
            if (opcode == Protocol.OP_UDP_HANDSHAKE_ACK) {
                handshakeAcked.set(true);
            } else if (opcode == Protocol.OP_UDP_PONG && pkt.getLength() == Protocol.UDP_HEADER_LEN + 8) {
                long sentMs = 0L;
                for (int i = 0; i < 8; i++) {
                    sentMs = (sentMs << 8) | (buf[Protocol.UDP_HEADER_LEN + i] & 0xFFL);
                }
                long rtt = (System.nanoTime() / 1_000_000L) - sentMs;
                if (rtt >= 0 && rtt < 10_000) {
                    pingMs.set((int) rtt);
                }
            } else if (opcode == Protocol.OP_UDP_SNAPSHOT && pkt.getLength() == Protocol.UDP_HEADER_LEN + 64) {
                /* Ép về short để so sánh đúng cả khi seq quay vòng 65535 -> 0 */
                if (hasSnapshotSeq && (short) (pktSeq - lastSnapshotSeq) <= 0) {
                    continue;
                }
                hasSnapshotSeq = true;
                lastSnapshotSeq = pktSeq;
                WorldSnapshot snap = PacketCodec.decodeWorldSnapshot(pktSeq, buf, Protocol.UDP_HEADER_LEN, 64);
                if (snap != null && onSnapshot != null) {
                    onSnapshot.accept(snap);
                }
            }
        }
    }

    public void close() {
        running.set(false);
        socket.close();
    }
}
