package net;

import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.SocketTimeoutException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Quet server BKPvP Arena trong mang LAN bang UDP Broadcast (cong 5502).
 *
 *   Client -> Broadcast 255.255.255.255:5502 : "BKPV" | version(BE16=1) | reserved(2B)   [8B]
 *   Server -> Unicast                        : "BKPR" | tcp(BE16) | udp(BE16)
 *                                              | online(1B) | rooms(1B) | flags(1B) | res(1B)
 *                                              | server_name[36]                         [48B]
 */
public final class LanDiscoveryClient {
    private static final int REQ_LEN = 8;
    private static final int RESP_LEN = 48;
    private static final int SERVER_NAME_LEN = 36;

    public record DiscoveredServer(
            String host,
            int tcpPort,
            int udpPort,
            int onlineCount,
            int roomCount,
            int flags,
            String serverName) {
        @Override
        public String toString() {
            return String.format("%s (%s:%d | %d online, %d phong)",
                    serverName, host, tcpPort, onlineCount, roomCount);
        }
    }

    private LanDiscoveryClient() {
    }

    public static List<DiscoveredServer> discover(int discoveryPort, int timeoutMs) throws IOException {
        byte[] req = ByteBuffer.allocate(REQ_LEN)
                .order(ByteOrder.BIG_ENDIAN)
                .put((byte) 'B').put((byte) 'K').put((byte) 'P').put((byte) 'V')
                .putShort((short) Protocol.DISCOVERY_VERSION)
                .putShort((short) 0)
                .array();

        Map<String, DiscoveredServer> found = new LinkedHashMap<>();

        try (DatagramSocket sock = new DatagramSocket()) {
            sock.setBroadcast(true);
            sock.setSoTimeout(Math.max(100, Math.min(timeoutMs, 250)));

            // Gui toi 255.255.255.255, loopback va dia chi broadcast tung interface dang hoat dong
            sendQuietly(sock, req, InetAddress.getByName("255.255.255.255"), discoveryPort);
            sendQuietly(sock, req, InetAddress.getByName("127.0.0.1"), discoveryPort);
            try {
                Enumeration<NetworkInterface> ifaces = NetworkInterface.getNetworkInterfaces();
                while (ifaces != null && ifaces.hasMoreElements()) {
                    NetworkInterface nif = ifaces.nextElement();
                    if (!nif.isUp() || nif.isLoopback()) {
                        continue;
                    }
                    for (InterfaceAddress ia : nif.getInterfaceAddresses()) {
                        InetAddress bcast = ia.getBroadcast();
                        if (bcast != null) {
                            sendQuietly(sock, req, bcast, discoveryPort);
                        }
                    }
                }
            } catch (IOException ignored) {
            }

            long deadline = System.currentTimeMillis() + timeoutMs;
            byte[] buf = new byte[128];
            while (System.currentTimeMillis() < deadline) {
                DatagramPacket pkt = new DatagramPacket(buf, buf.length);
                try {
                    sock.receive(pkt);
                } catch (SocketTimeoutException e) {
                    continue;
                }
                if (pkt.getLength() != RESP_LEN) {
                    continue;
                }
                ByteBuffer bb = ByteBuffer.wrap(pkt.getData(), 0, RESP_LEN).order(ByteOrder.BIG_ENDIAN);
                if (bb.get() != 'B' || bb.get() != 'K' || bb.get() != 'P' || bb.get() != 'R') {
                    continue;
                }
                int tcpPort = bb.getShort() & 0xFFFF;
                int udpPort = bb.getShort() & 0xFFFF;
                int online = bb.get() & 0xFF;
                int rooms = bb.get() & 0xFF;
                int flags = bb.get() & 0xFF;
                bb.get(); // reserved
                byte[] nameBytes = new byte[SERVER_NAME_LEN];
                bb.get(nameBytes);
                int end = 0;
                while (end < nameBytes.length && nameBytes[end] != 0) {
                    end++;
                }
                String name = new String(nameBytes, 0, end, StandardCharsets.UTF_8);
                String host = pkt.getAddress().getHostAddress();
                String key = host + ":" + tcpPort;
                found.putIfAbsent(key, new DiscoveredServer(host, tcpPort, udpPort, online, rooms, flags, name));
            }
        }
        return new ArrayList<>(found.values());
    }

    private static void sendQuietly(DatagramSocket sock, byte[] data, InetAddress dst, int port) {
        try {
            sock.send(new DatagramPacket(data, data.length, dst, port));
        } catch (IOException ignored) {
        }
    }
}
