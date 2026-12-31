package ua.net.program.tangoprojector;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

import org.json.JSONException;

import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.InterfaceAddress;
import java.net.MalformedURLException;
import java.net.NetworkInterface;
import java.net.Proxy;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** The connection to Tango Tagger; see ../core/protocol.h. Stays connected and
 *  reports on the main thread. */
final class Client {
    interface Listener {
        void onState(State state, Bitmap picture);
        void onSearching(boolean several);
    }

    static final class Endpoint {
        final String address, name;   // "host:port"

        Endpoint(String address, String name) {
            this.address = address;
            this.name = name;
        }
    }

    private static final int PORT = 1945;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Listener listener;
    private volatile Object current;   // anything of an older attempt is ignored

    Client(Listener listener) { this.listener = listener; }

    /** To `address`, or to whom it finds if that is empty. */
    void start(String address) {
        Object mine = new Object();
        current = mine;
        new Thread(() -> run(mine, address)).start();
    }

    /** The thread notices at the next message, which is a ping at the latest. */
    void stop() { current = null; }

    private void report(Object mine, Runnable r) {
        main.post(() -> { if (mine == current) r.run(); });
    }

    private void run(Object mine, String address) {
        while (mine == current) {
            String to = address(address);
            boolean several = false;
            if (address.isEmpty()) {
                List<Endpoint> found = discover(1500);
                several = found.size() > 1;
                if (found.size() == 1) to = found.get(0).address;
            }
            if (to != null) {
                try {
                    listen(mine, to);
                } catch (IOException e) {
                    // Gone, or not there yet: tried again below.
                }
            }
            boolean choose = several;
            report(mine, () -> listener.onSearching(choose));
            SystemClock.sleep(1000);
        }
    }

    private void listen(Object mine, String to) throws IOException {
        HttpURLConnection c = open(to, "/events", 40000);   // of silence; there is a ping every 15 seconds
        try {
            if (c.getResponseCode() != 200) return;
            BufferedReader in = new BufferedReader(new InputStreamReader(c.getInputStream(), StandardCharsets.UTF_8));
            String data = null, news = null, path = "";
            boolean ping = false;
            Bitmap picture = null;
            for (String line; mine == current && (line = in.readLine()) != null; ) {
                if (line.startsWith("data: ")) data = line.substring(6);
                if (line.startsWith("event: ")) ping = true;
                if (!line.isEmpty()) continue;
                if (!ping && data != null) news = data;
                data = null;
                ping = false;
                // Several may have come at once; the last says it all.
                if (news == null || in.ready()) continue;
                State s;
                try {
                    s = new State(news);
                } catch (JSONException e) {
                    continue;
                } finally {
                    news = null;
                }
                if (!s.picture.equals(path)) {
                    path = s.picture;
                    picture = path.isEmpty() ? null : picture(to, path);
                    // To try again with the next message, which must not look the same.
                    if (picture == null) path = s.picture = "";
                }
                Bitmap p = picture;
                report(mine, () -> listener.onState(s, p));
            }
        } finally {
            c.disconnect();
        }
    }

    private static HttpURLConnection open(String to, String path, int timeout) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL("http://" + to + path).openConnection(Proxy.NO_PROXY);
        c.setConnectTimeout(5000);
        c.setReadTimeout(timeout);
        c.setUseCaches(false);
        return c;
    }

    private static Bitmap picture(String to, String path) {
        try {
            HttpURLConnection c = open(to, path, 10000);
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] buffer = new byte[16384];
                for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
                byte[] all = out.toByteArray();
                BitmapFactory.Options o = new BitmapFactory.Options();
                o.inJustDecodeBounds = true;
                BitmapFactory.decodeByteArray(all, 0, all.length, o);
                o.inJustDecodeBounds = false;
                // Android refuses to draw a bitmap of more than 100 MB.
                for (o.inSampleSize = 1; Math.max(o.outWidth, o.outHeight) / o.inSampleSize > 4096; ) o.inSampleSize *= 2;
                Bitmap b = BitmapFactory.decodeByteArray(all, 0, all.length, o);
                if (b != null) b.setHasMipMap(true);   // smooth when shown much smaller
                return b;
            } finally {
                c.disconnect();
            }
        } catch (IOException e) {
            return null;
        }
    }

    /** "host:port" from "host", "host:port" or a link copied from the browser;
     *  null if it is none. */
    static String address(String text) {
        try {
            URL u = new URL(text.contains("://") ? text : "http://" + text);
            if (u.getHost().isEmpty()) return null;
            return u.getHost() + ":" + (u.getPort() < 0 ? PORT : u.getPort());
        } catch (MalformedURLException e) {
            return null;
        }
    }

    /** From "TANGOPROJECTOR!1 <port> <name>"; null if it is something else. */
    static Endpoint answer(String host, String text) {
        String[] parts = text.split(" ", 3);
        if (parts.length < 2 || !parts[0].equals("TANGOPROJECTOR!1") || !parts[1].matches("[0-9]{1,5}")) return null;
        int port = Integer.parseInt(parts[1]);
        if (port < 1 || port > 65535) return null;
        return new Endpoint(host + ":" + port, parts.length > 2 ? parts[2] : host);
    }

    /** Who answers within `millis`. */
    static List<Endpoint> discover(int millis) {
        List<Endpoint> found = new ArrayList<>();
        try (DatagramSocket s = new DatagramSocket()) {
            s.setBroadcast(true);
            byte[] query = "TANGOPROJECTOR?1".getBytes(StandardCharsets.US_ASCII);
            // Each network's own broadcast address, as 255.255.255.255 leaves
            // through one network only.
            for (NetworkInterface n : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                for (InterfaceAddress a : n.getInterfaceAddresses()) {
                    InetAddress b = a.getBroadcast();
                    if (b == null) continue;
                    try {
                        s.send(new DatagramPacket(query, query.length, b, PORT));
                    } catch (IOException e) {
                        // Another network may still work.
                    }
                }
            }
            long end = SystemClock.elapsedRealtime() + millis;
            for (long left; (left = end - SystemClock.elapsedRealtime()) > 0; ) {
                s.setSoTimeout((int) left);
                DatagramPacket p = new DatagramPacket(new byte[512], 512);
                s.receive(p);
                Endpoint e = answer(p.getAddress().getHostAddress(), new String(p.getData(), 0, p.getLength(), StandardCharsets.UTF_8));
                if (e == null) continue;
                // A computer on both cable and wifi answers twice.
                String port = e.address.substring(e.address.lastIndexOf(':'));
                boolean known = false;
                for (Endpoint f : found) known |= f.address.equals(e.address) || f.name.equals(e.name) && f.address.endsWith(port);
                if (!known) found.add(e);
            }
        } catch (IOException e) {
            // The time is up, or there is no network.
        }
        return found;
    }
}
