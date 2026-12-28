package io.github.cazymirtm.casmak;

import android.content.Context;
import android.content.SharedPreferences;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.Socket;
import java.net.URI;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.CompletionService;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorCompletionService;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.regex.Pattern;
import org.json.JSONException;
import org.json.JSONObject;

/** The console with Casmak on it, and where it is. All of this waits for the network, so never call it on the main thread. */
final class Ps5 {
    static final int PORT = 8114;
    private static final String MENU = "Casmak";
    private static final int CONNECT_MILLISECONDS = 900;
    /** The menu itself gives up on a paused game after two seconds. */
    private static final int ANSWER_MILLISECONDS = 5000;
    private static final int SEARCHERS = 64;
    private static final Pattern ADDRESS = Pattern.compile("(\\d{1,3})(\\.\\d{1,3}){3}");

    private Ps5() {}

    static String pageOf(String address) {
        return "http://" + address + ":" + PORT + "/";
    }

    /** The address in what somebody typed or pasted, such as http://192.168.1.50:8114/. Null if there is none. */
    static String addressIn(String text) {
        String address = text.trim().replaceFirst("^(?i)https?://", "").replaceFirst("[:/].*$", "");
        if (!ADDRESS.matcher(address).matches()) {
            return null;
        }
        for (String part : address.split("\\.")) {
            if (Integer.parseInt(part) > 255) {
                return null;
            }
        }
        return address;
    }

    static String lastAddress(Context context) {
        return settings(context).getString("address", "");
    }

    static void remember(Context context, String address) {
        settings(context).edit().putString("address", address).apply();
    }

    private static SharedPreferences settings(Context context) {
        return context.getSharedPreferences("ps5", Context.MODE_PRIVATE);
    }

    static boolean isThere(String address) {
        try {
            return MENU.equals(ask(address, "/v1/info", null).optString("menu"));
        } catch (IOException | JSONException e) {
            return false;
        }
    }

    /** Where it was the last time, or else anywhere on the networks of this phone. Null if it is not there. */
    static String find(Context context) {
        String last = lastAddress(context);
        if (!last.isEmpty() && isThere(last)) {
            return last;
        }
        List<String> all = neighbours();
        ExecutorService searchers = Executors.newFixedThreadPool(SEARCHERS);
        try {
            CompletionService<String> answers = new ExecutorCompletionService<>(searchers);
            for (String address : all) {
                answers.submit(() -> isOpen(address) && isThere(address) ? address : null);
            }
            for (int i = 0; i < all.size(); i++) {
                String address = answers.take().get();
                if (address != null) {
                    remember(context, address);
                    return address;
                }
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        } catch (ExecutionException e) {
            throw new IllegalStateException(e);
        } finally {
            searchers.shutdownNow();
        }
        return null;
    }

    /** The other 253 addresses that start like those of this phone, which is what a home network has. */
    private static List<String> neighbours() {
        List<String> found = new ArrayList<>();
        try {
            for (NetworkInterface each : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!each.isUp() || each.isLoopback()) {
                    continue;
                }
                for (InterfaceAddress own : each.getInterfaceAddresses()) {
                    InetAddress address = own.getAddress();
                    if (!(address instanceof Inet4Address) || !address.isSiteLocalAddress()) {
                        continue;
                    }
                    String text = address.getHostAddress();
                    String start = text.substring(0, text.lastIndexOf('.') + 1);
                    for (int i = 1; i < 255; i++) {
                        if (!text.equals(start + i)) {
                            found.add(start + i);
                        }
                    }
                }
            }
        } catch (IOException e) {
            return found; /* no network */
        }
        return found;
    }

    private static boolean isOpen(String address) {
        try (Socket socket = new Socket()) {
            socket.connect(new InetSocketAddress(address, PORT), CONNECT_MILLISECONDS);
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    /** Presses a row and gives the answer of the menu, also when it refuses. */
    static JSONObject press(String address, String path, String row) throws IOException, JSONException {
        return ask(address, "/v1/press", new JSONObject().put("path", path).put("row", row));
    }

    private static JSONObject ask(String address, String request, JSONObject body) throws IOException, JSONException {
        URL url = URI.create("http://" + address + ":" + PORT + request).toURL();
        HttpURLConnection connection = (HttpURLConnection) url.openConnection();
        try {
            connection.setConnectTimeout(CONNECT_MILLISECONDS);
            connection.setReadTimeout(ANSWER_MILLISECONDS);
            connection.setUseCaches(false);
            if (body != null) {
                byte[] bytes = body.toString().getBytes(StandardCharsets.UTF_8);
                connection.setDoOutput(true);
                connection.setFixedLengthStreamingMode(bytes.length); /* so that it is never sent twice */
                connection.setRequestProperty("Content-Type", "application/json");
                try (OutputStream out = connection.getOutputStream()) {
                    out.write(bytes);
                }
            }
            boolean isGood = connection.getResponseCode() < 400;
            try (InputStream in = isGood ? connection.getInputStream() : connection.getErrorStream()) {
                return new JSONObject(in == null ? "" : textOf(in));
            }
        } finally {
            connection.disconnect();
        }
    }

    private static String textOf(InputStream in) throws IOException {
        final int most = 1 << 20;
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] part = new byte[4096];
        for (int length = in.read(part); length > 0; length = in.read(part)) {
            out.write(part, 0, length);
            if (out.size() > most) {
                throw new IOException("too long");
            }
        }
        return new String(out.toByteArray(), StandardCharsets.UTF_8);
    }
}
