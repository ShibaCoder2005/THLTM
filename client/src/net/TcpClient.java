package net;

import java.io.DataInputStream;
import java.io.EOFException;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.security.KeyStore;
import java.security.SecureRandom;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.Consumer;

import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;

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
        this(host, port, false, onFrame, onDisconnect);
    }

    public TcpClient(String host, int port, boolean useTls,
                     Consumer<TcpFrame> onFrame,
                     Consumer<String> onDisconnect) throws IOException {
        this.onFrame = onFrame;
        this.onDisconnect = onDisconnect;
        Socket raw = new Socket();
        raw.connect(new InetSocketAddress(host, port), 4000);
        raw.setTcpNoDelay(true);
        if (useTls) {
            try {
                SSLContext sslCtx = createTlsContext();
                SSLSocket ssl = (SSLSocket) sslCtx.getSocketFactory().createSocket(raw, host, port, true);
                ssl.setTcpNoDelay(true);
                ssl.startHandshake();
                this.socket = ssl;
            } catch (IOException e) {
                try {
                    raw.close();
                } catch (IOException ignored) {
                }
                throw e;
            } catch (Exception e) {
                try {
                    raw.close();
                } catch (IOException ignored) {
                }
                throw new IOException("TLS handshake error: " + e.getMessage(), e);
            }
        } else {
            this.socket = raw;
        }
        this.in = new DataInputStream(this.socket.getInputStream());
        this.out = this.socket.getOutputStream();

        this.readerThread = new Thread(this::readLoop, "bkpvp-tcp-reader");
        this.readerThread.setDaemon(true);
        this.readerThread.start();
    }

    private static SSLContext createTlsContext() throws Exception {
        SSLContext ctx = SSLContext.getInstance("TLS");
        String certPath = System.getProperty("bkpvp.tls.cert");
        if (certPath != null && !certPath.isBlank()) {
            CertificateFactory cf = CertificateFactory.getInstance("X.509");
            try (FileInputStream fis = new FileInputStream(certPath)) {
                X509Certificate cert = (X509Certificate) cf.generateCertificate(fis);
                KeyStore ks = KeyStore.getInstance(KeyStore.getDefaultType());
                ks.load(null, null);
                ks.setCertificateEntry("bkpvp-server", cert);
                TrustManagerFactory tmf = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
                tmf.init(ks);
                ctx.init(null, tmf.getTrustManagers(), new SecureRandom());
                return ctx;
            }
        }
        /* Môi trường LAN dev: chấp nhận chứng chỉ tự ký khi không chỉ định -Dbkpvp.tls.cert */
        TrustManager[] trustAll = new TrustManager[] {
            new X509TrustManager() {
                @Override
                public X509Certificate[] getAcceptedIssuers() {
                    return new X509Certificate[0];
                }
                @Override
                public void checkClientTrusted(X509Certificate[] chain, String authType) {
                }
                @Override
                public void checkServerTrusted(X509Certificate[] chain, String authType) {
                }
            }
        };
        ctx.init(null, trustAll, new SecureRandom());
        return ctx;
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
