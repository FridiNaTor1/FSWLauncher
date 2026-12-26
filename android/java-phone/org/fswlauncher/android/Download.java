package org.fswlauncher.android;

import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.SocketTimeoutException;
import java.net.URL;

// One HTTP GET for launcher/core/http.h, read by the native code. HTTPS stays HTTPS (HttpURLConnection follows no
// redirect to another protocol), and Android refuses plain HTTP outside test builds.
public final class Download {
    private static final int TIMED_OUT = -3, INTERRUPTED = -2, NO_CONNECTION = -4;
    private HttpURLConnection connection;
    private InputStream in;
    private long length = -1;

    // The HTTP status, or a negative reason.
    public int open(String address, boolean api, String agent) {
        try {
            connection = (HttpURLConnection) new URL(address).openConnection();
            connection.setConnectTimeout(10000);
            connection.setReadTimeout(15000);
            connection.setRequestProperty("User-Agent", agent);
            connection.setRequestProperty("Accept-Encoding", "identity");
            if (api) connection.setRequestProperty("Accept", "application/vnd.github+json");
            int status = connection.getResponseCode();
            if (status == 200) {
                length = connection.getContentLengthLong();
                in = connection.getInputStream();
            }
            return status;
        } catch (SocketTimeoutException e) {
            return TIMED_OUT;
        } catch (IOException | RuntimeException e) {
            return NO_CONNECTION;
        }
    }

    // Bytes in all, -1 when the server does not say.
    public long length() {
        return length;
    }

    // Bytes read, 0 at the end, or a negative reason.
    public int read(byte[] buffer) {
        try {
            return Math.max(in.read(buffer), 0);
        } catch (SocketTimeoutException e) {
            return TIMED_OUT;
        } catch (IOException e) {
            return INTERRUPTED;
        }
    }

    public void close() {
        if (connection != null) connection.disconnect();
    }
}
