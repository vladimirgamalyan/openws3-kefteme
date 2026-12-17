package com.kefteme.ws3rescue;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Color;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbEndpoint;
import android.hardware.usb.UsbInterface;
import android.hardware.usb.UsbManager;
import android.hardware.usb.UsbRequest;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.util.Collections;
import java.util.Locale;
import java.util.concurrent.TimeoutException;

/* WS3 Rescue: the rescue page (the root of assets/, the same files as the web version) in a WebView, served from a private https origin,
   with navigator.hid provided by android-hid.js on top of Android's USB host API: Chrome on Android has WebHID only from Android 17,
   the app works from Android 8. All the flashing logic stays in the page (stc-core.js); this class only moves HID reports. */
public class MainActivity extends Activity {
    private static final String ORIGIN = "https://appassets.androidplatform.net/";
    private static final String ACTION_PERMISSION = "com.kefteme.ws3rescue.USB_PERMISSION";
    private static final int VID = 0x34BF, PID_FW = 0x1004;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Object lock = new Object();
    private WebView web;
    private UsbManager usb;

    // the device the page has open (guarded by lock)
    private UsbDevice dev;
    private UsbDeviceConnection conn;
    private UsbInterface intf;
    private UsbEndpoint epOut;
    private Thread reader;
    private volatile boolean reading;

    // a requestDevice waiting for the user's answer to Android's permission dialog (main thread only)
    private int pendingId = -1;
    private UsbDevice pendingDev;

    private final BroadcastReceiver permissionReceiver = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            if (!ACTION_PERMISSION.equals(i.getAction()) || pendingId < 0) return;
            int id = pendingId; UsbDevice d = pendingDev;
            pendingId = -1; pendingDev = null;
            if (i.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false) && d != null && usb.hasPermission(d)) resolve(id, deviceJson(d));
            else resolve(id, error("no permission to access the charger. Tap \u201cConnect\u201d again and allow access"));
        }
    };

    private final BroadcastReceiver detachReceiver = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            if (!UsbManager.ACTION_USB_DEVICE_DETACHED.equals(i.getAction())) return;
            UsbDevice gone = i.getParcelableExtra(UsbManager.EXTRA_DEVICE);
            boolean ours;
            synchronized (lock) { ours = gone != null && dev != null && dev.getDeviceName().equals(gone.getDeviceName()); }
            if (ours) { closeDevice(); js("__ws3.gone()"); }
        }
    };

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        usb = (UsbManager) getSystemService(Context.USB_SERVICE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.rgb(0x17, 0x1a, 0x21));
        web = new WebView(this);
        root.addView(web, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        if (Build.VERSION.SDK_INT >= 30) {
            root.setOnApplyWindowInsetsListener((v, ins) -> {
                android.graphics.Insets b = ins.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(b.left, b.top, b.right, b.bottom);
                return WindowInsets.CONSUMED;
            });
        }
        setContentView(root);

        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        web.setWebChromeClient(new WebChromeClient());
        web.setWebViewClient(new WebViewClient() {
            @Override public WebResourceResponse shouldInterceptRequest(WebView v, WebResourceRequest r) { return serve(r.getUrl()); }
            @Override public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) {
                Uri u = r.getUrl();
                if (u.toString().startsWith(ORIGIN)) return false;
                try { startActivity(new Intent(Intent.ACTION_VIEW, u)); } catch (Exception ignored) { }
                return true;
            }
        });
        web.addJavascriptInterface(new Bridge(), "WS3Usb");

        IntentFilter pf = new IntentFilter(ACTION_PERMISSION), df = new IntentFilter(UsbManager.ACTION_USB_DEVICE_DETACHED);
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(permissionReceiver, pf, Context.RECEIVER_NOT_EXPORTED);
            registerReceiver(detachReceiver, df, Context.RECEIVER_EXPORTED);
        } else {
            registerReceiver(permissionReceiver, pf);
            registerReceiver(detachReceiver, df);
        }

        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::askExit);
        }
        web.loadUrl(ORIGIN + "index.html");
    }

    @Override public void onBackPressed() { askExit(); }   // before Android 13

    private void askExit() {
        new AlertDialog.Builder(this)
            .setTitle("Close WS3 Rescue?")
            .setMessage("If flashing is in progress, it will be interrupted and the charger will have to be flashed again.")
            .setPositiveButton("Close", (d, w) -> finish())
            .setNegativeButton("Stay", null)
            .show();
    }

    @Override protected void onDestroy() {
        closeDevice();
        try { unregisterReceiver(permissionReceiver); } catch (Exception ignored) { }
        try { unregisterReceiver(detachReceiver); } catch (Exception ignored) { }
        web.destroy();
        super.onDestroy();
    }

    // ---- the page's files from assets/ (flat: aapt2 on Windows writes subfolder names with '\\'), at ORIGIN; anything else is refused ----
    private WebResourceResponse serve(Uri u) {
        String url = u.toString();
        if (!url.startsWith(ORIGIN)) return notFound();
        String path = u.getPath() == null ? "" : u.getPath().replaceFirst("^/+", "");
        if (path.isEmpty()) path = "index.html";
        if (path.contains("/") || path.contains("\\") || path.startsWith(".")) return notFound();   // the site is flat
        try {
            InputStream in = getAssets().open(path);
            WebResourceResponse r = new WebResourceResponse(mime(path), "utf-8", in);
            r.setResponseHeaders(Collections.singletonMap("Cache-Control", "no-store"));
            return r;
        } catch (IOException e) {
            return notFound();
        }
    }

    private static WebResourceResponse notFound() {
        return new WebResourceResponse("text/plain", "utf-8", 404, "Not Found", Collections.emptyMap(), new ByteArrayInputStream(new byte[0]));
    }

    private static String mime(String p) {
        String e = p.substring(p.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT);
        switch (e) {
            case "html": return "text/html";
            case "js": return "text/javascript";
            case "css": return "text/css";
            case "png": return "image/png";
            case "svg": return "image/svg+xml";
            case "webmanifest": case "json": return "application/json";
            default: return "text/plain";
        }
    }

    // ---- page <-> app ----
    private void js(String code) { main.post(() -> { if (web != null) web.evaluateJavascript(code, null); }); }

    private void resolve(int id, String json) { js("__ws3.resolve(" + id + "," + JSONObject.quote(json) + ")"); }

    private static String error(String msg) {
        try { return new JSONObject().put("error", msg).toString(); } catch (Exception e) { return "{\"error\":\"?\"}"; }
    }

    private static String hex4(int v) { return String.format(Locale.US, "%04X", v); }

    private static String deviceJson(UsbDevice d) {
        try {
            JSONObject o = new JSONObject();
            o.put("vendorId", d.getVendorId()).put("productId", d.getProductId()).put("key", d.getDeviceName());
            String n = null;
            try { n = d.getProductName(); } catch (SecurityException ignored) { }
            o.put("productName", n == null ? "" : n);
            return new JSONObject().put("device", o).toString();
        } catch (Exception e) {
            return error("could not describe the device: " + e.getMessage());
        }
    }

    private static boolean matches(UsbDevice d, JSONArray filters) {
        if (filters.length() == 0) return true;
        for (int i = 0; i < filters.length(); i++) {
            JSONObject f = filters.optJSONObject(i);
            if (f == null) continue;
            if (f.has("vendorId") && f.optInt("vendorId") != d.getVendorId()) continue;
            if (f.has("productId") && f.optInt("productId") != d.getProductId()) continue;
            return true;
        }
        return false;
    }

    // requestDevice: the first device that matches; the browser's chooser becomes Android's permission dialog
    private void request(String filtersJson, int id) {
        JSONArray filters;
        try { filters = new JSONArray(filtersJson); } catch (Exception e) { filters = new JSONArray(); }
        UsbDevice found = null;
        StringBuilder seen = new StringBuilder();
        boolean fw = false;
        for (UsbDevice d : usb.getDeviceList().values()) {
            if (matches(d, filters)) { found = d; break; }
            if (d.getVendorId() == VID && d.getProductId() == PID_FW) fw = true;
            seen.append(seen.length() == 0 ? "" : ", ").append(hex4(d.getVendorId())).append(':').append(hex4(d.getProductId()));
        }
        if (found == null) {
            String msg;
            if (fw) msg = "the phone is connected to the charger running its firmware (34BF:1004), not to the bootloader";
            else if (seen.length() == 0) msg = "the phone sees no USB device: check that the cable carries data and is plugged in all the way";
            else msg = "the charger's bootloader was not found, the phone only sees " + seen;
            resolve(id, error(msg));
            return;
        }
        if (usb.hasPermission(found)) { resolve(id, deviceJson(found)); return; }
        if (pendingId >= 0) resolve(pendingId, error("request cancelled"));
        pendingId = id; pendingDev = found;
        Intent i = new Intent(ACTION_PERMISSION).setPackage(getPackageName());
        int flags = Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0;
        usb.requestPermission(found, PendingIntent.getBroadcast(this, 0, i, flags));
    }

    private String open(String key) {
        synchronized (lock) {
            closeLocked();
            UsbDevice d = usb.getDeviceList().get(key);
            if (d == null) return "the charger is already disconnected";
            if (!usb.hasPermission(d)) return "no permission to access the charger";
            UsbInterface f = null;
            for (int i = 0; i < d.getInterfaceCount(); i++) {
                if (d.getInterface(i).getInterfaceClass() == UsbConstants.USB_CLASS_HID) { f = d.getInterface(i); break; }
            }
            if (f == null && d.getInterfaceCount() > 0) f = d.getInterface(0);
            if (f == null) return "the device has no interfaces";
            UsbEndpoint in = null, out = null;
            for (int i = 0; i < f.getEndpointCount(); i++) {
                UsbEndpoint e = f.getEndpoint(i);
                if (e.getType() != UsbConstants.USB_ENDPOINT_XFER_INT && e.getType() != UsbConstants.USB_ENDPOINT_XFER_BULK) continue;
                if (e.getDirection() == UsbConstants.USB_DIR_IN) { if (in == null) in = e; } else if (out == null) out = e;
            }
            if (in == null) return "the device has no input endpoint";
            UsbDeviceConnection c = usb.openDevice(d);
            if (c == null) return "Android would not open the device";
            if (!c.claimInterface(f, true)) { c.close(); return "could not claim the device interface"; }
            dev = d; conn = c; intf = f; epOut = out;
            startReader(c, in);
            return "";
        }
    }

    // input reports: one interrupt IN request kept queued, each completed one goes to the page in order
    private void startReader(UsbDeviceConnection c, UsbEndpoint in) {
        reading = true;
        reader = new Thread(() -> {
            UsbRequest req = new UsbRequest();
            if (!req.initialize(c, in)) return;
            int size = Math.max(64, in.getMaxPacketSize());
            ByteBuffer buf = ByteBuffer.allocateDirect(size);
            try {
                if (!req.queue(buf)) return;
                while (reading) {
                    UsbRequest done;
                    try { done = c.requestWait(250); } catch (TimeoutException t) { continue; }
                    if (done == null || !reading) break;
                    if (done != req) continue;
                    int n = buf.position();
                    if (n > 0) {
                        byte[] b = new byte[n];
                        for (int k = 0; k < n; k++) b[k] = buf.get(k);
                        js("__ws3.input('" + Base64.encodeToString(b, Base64.NO_WRAP) + "')");
                    }
                    buf.clear();
                    if (!req.queue(buf)) break;
                }
            } catch (Exception ignored) {
                // the connection was closed under us: the device is gone or the page closed it
            } finally {
                try { req.cancel(); } catch (Exception ignored) { }
                try { req.close(); } catch (Exception ignored) { }
            }
        }, "usb-in");
        reader.start();
    }

    private String send(int reportId, String b64) {
        byte[] data = Base64.decode(b64, Base64.DEFAULT);
        synchronized (lock) {
            if (conn == null) return "the charger is not connected";
            int n;
            if (epOut != null) {
                byte[] out = data;
                if (reportId != 0) { out = new byte[data.length + 1]; out[0] = (byte) reportId; System.arraycopy(data, 0, out, 1, data.length); }
                n = conn.bulkTransfer(epOut, out, out.length, 2000);
            } else {   // no OUT endpoint: SET_REPORT (output) on the control pipe
                n = conn.controlTransfer(0x21, 0x09, 0x0200 | (reportId & 0xFF), intf.getId(), data, data.length, 2000);
            }
            return n < 0 ? "USB write failed" : "";
        }
    }

    private void closeDevice() { synchronized (lock) { closeLocked(); } }

    private void closeLocked() {
        reading = false;   // the reader leaves within one requestWait (250 ms), then the connection can go
        Thread t = reader;
        if (t != null && t != Thread.currentThread()) { try { t.join(1000); } catch (InterruptedException ignored) { } }
        if (conn != null) {
            try { if (intf != null) conn.releaseInterface(intf); } catch (Exception ignored) { }
            try { conn.close(); } catch (Exception ignored) { }
        }
        reader = null; conn = null; dev = null; intf = null; epOut = null;
    }

    // ---- what android-hid.js calls (on WebView's bridge thread) ----
    private class Bridge {
        @JavascriptInterface public void request(String filtersJson, int id) { main.post(() -> MainActivity.this.request(filtersJson, id)); }
        @JavascriptInterface public String open(String key) { return MainActivity.this.open(key); }
        @JavascriptInterface public String send(int reportId, String b64) { return MainActivity.this.send(reportId, b64); }
        @JavascriptInterface public void close() { closeDevice(); }
    }
}
