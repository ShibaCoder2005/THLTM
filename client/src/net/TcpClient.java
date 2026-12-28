package net;

import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.Consumer;

import net.PacketModels.TcpFrame;

/**
 * TcpClient - kết nối tin cậy (port 5500).
 * <pre>
 *    gửi : sendFrame ─▶ [header 8B][payload] ─▶ socket      (synchronized: không chen nhau)
 *    nhận: readLoop (luồng riêng)
 *          magic ─▶ opcode ─▶ status ─▶ seq ─▶ length ─▶ readFully(payload) ─▶ onFrame
 *          lỗi hoặc EOF ─▶ onDisconnect (đúng 1 lần) ─▶ đóng socket
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    + TcpClient         kết nối server, tạo luồng đọc
 *    - readLoop          vòng đọc: tách từng frame rồi chuyển đi
 *    - notifyDisconnect  báo mất kết nối (chỉ một lần)
 *    + sendFrame         gửi một frame
 *    + close             chủ động đóng, không báo mất kết nối
 *    - closeInternal     đóng socket
 *    + isConnected       còn kết nối không
 * </pre>
 */
public class TcpClient {
    private final Socket socket;
    private final DataInputStream in;
    private final OutputStream out;
    private final AtomicInteger seq = new AtomicInteger(0);
    private final AtomicBoolean running = new AtomicBoolean(true);
    private final Consumer<TcpFrame> onFrame;
    private final Consumer<String> onDisconnect;
    private final Thread readerThread;

    public TcpClient(String host, int port,
                     Consumer<TcpFrame> onFrame,
                     Consumer<String> onDisconnect) throws IOException {
        this.onFrame = onFrame;
        this.onDisconnect = onDisconnect;
        this.socket = new Socket();
        this.socket.connect(new InetSocketAddress(host, port), 4000);
        this.socket.setTcpNoDelay(true);
        this.in = new DataInputStream(socket.getInputStream());
        this.out = socket.getOutputStream();

        this.readerThread = new Thread(this::readLoop, "bkpvp-tcp-reader");
        this.readerThread.setDaemon(true);
        this.readerThread.start();
    }

    /* readFully chờ đủ số byte, nên không lo tin bị cắt hay dính nhau */
    private void readLoop() {
        try {
            while (running.get()) {
                int magic = in.readUnsignedByte();
                if (magic != Protocol.TCP_MAGIC) {
                    throw new IOException("Invalid TCP magic: 0x" + Integer.toHexString(magic));
                }
                int opcode = in.readUnsignedByte();
                int status = in.readUnsignedByte();
                int pktSeq = in.readUnsignedByte();
                int length = in.readInt();
                if (length < 0 || length > Protocol.MAX_TCP_PAYLOAD) {
                    throw new IOException("Invalid TCP payload length: " + length);
                }
                byte[] payload = new byte[length];
                if (length > 0) {
                    in.readFully(payload);
                }
                if (onFrame != null) {
                    onFrame.accept(new TcpFrame(opcode, status, pktSeq, payload));
                }
            }
        } catch (EOFException e) {
            notifyDisconnect("Server da dong ket noi.");
        } catch (IOException e) {
            notifyDisconnect(e.getMessage());
        } finally {
            closeInternal();
        }
    }

    private void notifyDisconnect(String reason) {
        if (running.getAndSet(false) && onDisconnect != null) {
            onDisconnect.accept(reason);
        }
    }

    public synchronized void sendFrame(int opcode, byte[] payload) throws IOException {
        if (!running.get()) {
            throw new IOException("TCP client disconnected");
        }
        int len = payload == null ? 0 : payload.length;
        byte[] hdr = PacketCodec.encodeTcpHeader(opcode, Protocol.STATUS_OK, seq.getAndIncrement(), len);
        out.write(hdr);
        if (len > 0) {
            out.write(payload);
        }
        out.flush();
    }

    public void close() {
        running.set(false);
        closeInternal();
    }

    private void closeInternal() {
        try {
            socket.close();
        } catch (IOException ignored) {
        }
    }

    public boolean isConnected() {
        return running.get() && !socket.isClosed();
    }
}
