/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Tablet Mode "From web" references: a built-in browser to collect reference images.
 * Every picture on a page gets a + button; collected pictures go to a basket (the large version of the picture
 * is downloaded, not the grid thumbnail), and "Apply to References" hands the whole basket to Krita at once.
 *
 * The hand-over is a file: <files>/webrefs/applied.json (a list of {file, url, page, title}); the Tablet Mode
 * plugin reads it when Krita comes back to the front. The basket itself (<files>/webrefs/basket.json) stays when
 * the window is closed without Apply. Images shared to Krita from other apps go straight to applied.json.
 */
package org.krita.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.util.Base64;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public class WebRefActivity extends Activity {
    private static final String TAG = "TabletModeWeb";
    private static final int MAX_SIDE = 2048;
    private static final int MAX_BYTES = 60 * 1024 * 1024;
    private static final Object LOCK = new Object();

    // ------------------------------------------------------------------ called from the plugin (C++, via JNI)
    public static String dir(Context c) {
        File d = new File(c.getFilesDir(), "webrefs");
        d.mkdirs();
        new File(d, "basket").mkdirs();
        return d.getAbsolutePath();
    }

    public static boolean isOnline(Context c) {
        try {
            ConnectivityManager cm = (ConnectivityManager) c.getSystemService(Context.CONNECTIVITY_SERVICE);
            if (cm == null) return true;
            Network n = cm.getActiveNetwork();
            if (n == null) return false;
            NetworkCapabilities nc = cm.getNetworkCapabilities(n);
            return nc != null && nc.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET);
        } catch (Exception e) {
            return true;
        }
    }

    /** url: page to open ("" = the last page or the start page); colors: "#bar,#panel,#chip,#text,#dim,#fill" */
    public static void open(final Activity a, final String url, final String colors) {
        a.runOnUiThread(() -> {
            Intent i = new Intent(a, WebRefActivity.class);
            i.putExtra("url", url);
            i.putExtra("colors", colors);
            a.startActivity(i);
        });
    }

    /** Number of pictures waiting in the basket (not applied yet). */
    public static int basketCount(Context c) {
        synchronized (LOCK) {
            return readList(new File(dir(c), "basket.json")).length();
        }
    }

    // ------------------------------------------------------------------ state
    private int cBar = 0xff3b3b3b, cPanel = 0xff343434, cChip = 0xff2c2c2c, cText = 0xffdddddd, cDim = 0xff8a8a8a,
            cFill = 0xff6f90b6;
    private WebView web;
    private EditText address;
    private TextView counter, applyBtn, backBtn, fwdBtn, notice;
    private TextView noticeBtn;
    private LinearLayout chips, noticeBar;
    private ProgressBar progress;
    private final ExecutorService pool = Executors.newFixedThreadPool(3);
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final HashSet<String> pending = new HashSet<>();     // image urls being downloaded
    private final HashSet<String> cancelled = new HashSet<>();   // tapped again while downloading
    private String userAgent = "";
    private FrameLayout webBox;
    private LinearLayout popupBox;      // a sign-in window opened by the page
    private WebView popup;
    private boolean destroyed = false;

    private File root() { return new File(dir(this)); }
    private File basketFile() { return new File(root(), "basket.json"); }
    private File appliedFile() { return new File(root(), "applied.json"); }

    private int dp(float v) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()));
    }

    // ------------------------------------------------------------------ life cycle
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Intent in = getIntent();
        readColors(in.getStringExtra("colors"));
        if (handleShare(in)) return;
        buildUi();
        immersive();
        String url = in.getStringExtra("url");
        if (url == null || url.isEmpty()) url = prefs().getString("last", "");
        if (url.isEmpty()) url = "https://www.pinterest.com/";
        if (state != null) web.restoreState(state);
        else web.loadUrl(url);
        updateCounter();
    }

    @Override
    protected void onNewIntent(Intent in) {
        super.onNewIntent(in);
        if (handleShare(in)) return;
        String url = in.getStringExtra("url");
        if (url != null && !url.isEmpty() && web != null) web.loadUrl(url);
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        if (web != null) web.saveState(out);
    }

    @Override
    protected void onPause() {
        super.onPause();
        CookieManager.getInstance().flush();       // stay signed in to the sites
        if (web != null && web.getUrl() != null) prefs().edit().putString("last", web.getUrl()).apply();
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) immersive();
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        pool.shutdown();
        if (web != null) {
            web.removeJavascriptInterface("TmRef");
            web.destroy();
        }
        super.onDestroy();
    }

    @Override
    public boolean onKeyDown(int code, KeyEvent e) {
        if (code == KeyEvent.KEYCODE_BACK && popup != null) {
            if (popup.canGoBack()) popup.goBack();
            else closePopup();
            return true;
        }
        if (code == KeyEvent.KEYCODE_BACK && web != null && web.canGoBack()) {
            web.goBack();
            return true;
        }
        return super.onKeyDown(code, e);
    }

    private void immersive() {
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController wic = getWindow().getInsetsController();
            if (wic != null) {
                wic.hide(WindowInsets.Type.systemBars());
                wic.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    private void readColors(String s) {
        if (s == null) return;
        String[] p = s.split(",");
        try {
            if (p.length > 0) cBar = Color.parseColor(p[0]);
            if (p.length > 1) cPanel = Color.parseColor(p[1]);
            if (p.length > 2) cChip = Color.parseColor(p[2]);
            if (p.length > 3) cText = Color.parseColor(p[3]);
            if (p.length > 4) cDim = Color.parseColor(p[4]);
            if (p.length > 5) cFill = Color.parseColor(p[5]);
        } catch (IllegalArgumentException e) {
            Log.w(TAG, "bad colours " + s);
        }
    }

    private SharedPreferences prefs() { return getSharedPreferences("tm_webrefs", MODE_PRIVATE); }

    // ------------------------------------------------------------------ the window
    private GradientDrawable round(int color, float radius, int stroke) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(dp(radius));
        if (stroke != 0) g.setStroke(dp(1), stroke);
        return g;
    }

    private TextView button(String text, String tip, View.OnClickListener l) {
        TextView b = new TextView(this);
        b.setText(text);
        b.setTextColor(cText);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 17);
        b.setGravity(Gravity.CENTER);
        b.setMinWidth(dp(46));
        b.setPadding(dp(12), 0, dp(12), 0);
        b.setBackground(round(cChip, 7, 0));
        b.setContentDescription(tip);
        if (Build.VERSION.SDK_INT >= 26) b.setTooltipText(tip);
        b.setOnClickListener(l);
        return b;
    }

    private LinearLayout.LayoutParams lp(int w, int h, int marginDp) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(w, h);
        p.setMargins(dp(marginDp), dp(marginDp), 0, dp(marginDp));
        return p;
    }

    private void buildUi() {
        LinearLayout rootView = new LinearLayout(this);
        rootView.setOrientation(LinearLayout.VERTICAL);
        rootView.setBackgroundColor(cPanel);

        // top bar: close, back, forward, reload, address, open in browser, counter, apply
        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setBackgroundColor(cBar);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(0, 0, dp(6), 0);
        int H = dp(44);
        bar.addView(button("✕", "Close (the basket is kept)", v -> finish()), lp(ViewGroup.LayoutParams.WRAP_CONTENT, H, 6));
        backBtn = button("‹", "Back", v -> { if (web.canGoBack()) web.goBack(); });
        backBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24);
        bar.addView(backBtn, lp(ViewGroup.LayoutParams.WRAP_CONTENT, H, 6));
        fwdBtn = button("›", "Forward", v -> { if (web.canGoForward()) web.goForward(); });
        fwdBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24);
        bar.addView(fwdBtn, lp(ViewGroup.LayoutParams.WRAP_CONTENT, H, 6));
        bar.addView(button("↻", "Reload", v -> web.reload()), lp(ViewGroup.LayoutParams.WRAP_CONTENT, H, 6));

        address = new EditText(this);
        address.setSingleLine(true);
        address.setHint("Search or type a web address");
        address.setHintTextColor(cDim);
        address.setTextColor(cText);
        address.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        address.setPadding(dp(14), 0, dp(14), 0);
        address.setBackground(round(cChip, 7, 0));
        address.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        address.setImeOptions(EditorInfo.IME_ACTION_GO);
        address.setSelectAllOnFocus(true);
        address.setOnEditorActionListener((v, id, ev) -> {
            go(address.getText().toString());
            return true;
        });
        LinearLayout.LayoutParams ap = lp(0, H, 6);
        ap.weight = 1;
        bar.addView(address, ap);

        bar.addView(button("Open in browser", "Open this page in your web browser (for sites that need Google sign-in)",
                v -> openOutside()), lp(ViewGroup.LayoutParams.WRAP_CONTENT, H, 6));
        counter = button("0 collected", "The basket: pictures waiting to be added", v -> basketMenu());
        bar.addView(counter, lp(ViewGroup.LayoutParams.WRAP_CONTENT, H, 6));
        applyBtn = button("✓  Apply to References", "Add every collected picture to the reference window", v -> apply());
        applyBtn.setTypeface(Typeface.DEFAULT_BOLD);
        bar.addView(applyBtn, lp(ViewGroup.LayoutParams.WRAP_CONTENT, H, 6));
        rootView.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(56)));

        // saved sources
        HorizontalScrollView hs = new HorizontalScrollView(this);
        hs.setHorizontalScrollBarEnabled(false);
        hs.setBackgroundColor(cPanel);
        chips = new LinearLayout(this);
        chips.setOrientation(LinearLayout.HORIZONTAL);
        chips.setGravity(Gravity.CENTER_VERTICAL);
        chips.setPadding(dp(4), 0, dp(10), 0);
        hs.addView(chips);
        rootView.addView(hs, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(50)));
        fillChips();

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(100);
        progress.setProgressTintList(android.content.res.ColorStateList.valueOf(cFill));
        rootView.addView(progress, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(3)));

        // a line for "no internet" and "Google sign-in" notes
        noticeBar = new LinearLayout(this);
        noticeBar.setOrientation(LinearLayout.HORIZONTAL);
        noticeBar.setGravity(Gravity.CENTER_VERTICAL);
        noticeBar.setBackgroundColor(cChip);
        noticeBar.setPadding(dp(14), 0, dp(6), 0);
        notice = new TextView(this);
        notice.setTextColor(cText);
        notice.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        LinearLayout.LayoutParams np = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT);
        np.weight = 1;
        noticeBar.addView(notice, np);
        noticeBtn = button("", "", null);
        noticeBar.addView(noticeBtn, lp(ViewGroup.LayoutParams.WRAP_CONTENT, dp(38), 5));
        noticeBar.setVisibility(View.GONE);
        rootView.addView(noticeBar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(48)));

        web = new WebView(this);
        setupWeb();
        // the page, and over it a sign-in window when a site opens one ("Continue with Google")
        webBox = new FrameLayout(this);
        webBox.addView(web, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        LinearLayout.LayoutParams wp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0);
        wp.weight = 1;
        rootView.addView(webBox, wp);
        setContentView(rootView);
    }

    private void showNotice(String text, String button, View.OnClickListener l) {
        if (text == null) {
            noticeBar.setVisibility(View.GONE);
            return;
        }
        notice.setText(text);
        noticeBtn.setText(button);
        noticeBtn.setOnClickListener(l);
        noticeBtn.setVisibility(button == null || button.isEmpty() ? View.GONE : View.VISIBLE);
        noticeBar.setVisibility(View.VISIBLE);
    }

    // ------------------------------------------------------------------ sources (saved shortcuts)
    private JSONArray sources() {
        try {
            String s = prefs().getString("sources", "");
            if (!s.isEmpty()) return new JSONArray(s);
            JSONArray a = new JSONArray();
            a.put(new JSONObject().put("name", "Pinterest").put("url", "https://www.pinterest.com/"));
            a.put(new JSONObject().put("name", "ArtStation").put("url", "https://www.artstation.com/"));
            return a;
        } catch (Exception e) {
            return new JSONArray();
        }
    }

    private void fillChips() {
        chips.removeAllViews();
        final JSONArray a = sources();
        for (int i = 0; i < a.length(); ++i) {
            final JSONObject o = a.optJSONObject(i);
            if (o == null) continue;
            final int index = i;
            TextView chip = button(o.optString("name"), o.optString("url"), v -> web.loadUrl(o.optString("url")));
            chip.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
            chip.setOnLongClickListener(v -> {
                new AlertDialog.Builder(this)
                        .setMessage("Remove \"" + o.optString("name") + "\" from the shortcuts?")
                        .setPositiveButton("Remove", (d, w) -> {
                            JSONArray b = new JSONArray();
                            for (int j = 0; j < a.length(); ++j) if (j != index) b.put(a.opt(j));
                            prefs().edit().putString("sources", b.toString()).apply();
                            fillChips();
                        })
                        .setNegativeButton("Cancel", null).show();
                return true;
            });
            chips.addView(chip, lp(ViewGroup.LayoutParams.WRAP_CONTENT, dp(38), 6));
        }
        TextView add = button("+  Save this site", "Keep the open site as a shortcut (hold a shortcut to remove it)",
                v -> saveSource());
        add.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        add.setTextColor(cDim);
        chips.addView(add, lp(ViewGroup.LayoutParams.WRAP_CONTENT, dp(38), 6));
    }

    private void saveSource() {
        String url = web.getUrl();
        if (url == null || !url.startsWith("http")) return;
        final EditText name = new EditText(this);
        String host = Uri.parse(url).getHost();
        if (host != null && host.startsWith("www.")) host = host.substring(4);
        name.setText(host == null ? "" : host);
        name.setSelectAllOnFocus(true);
        final String u = url;
        new AlertDialog.Builder(this)
                .setTitle("Save this site")
                .setView(name)
                .setPositiveButton("Save", (d, w) -> {
                    try {
                        JSONArray a = sources();
                        a.put(new JSONObject().put("name", name.getText().toString().trim()).put("url", u));
                        prefs().edit().putString("sources", a.toString()).apply();
                        fillChips();
                    } catch (Exception e) {
                        Log.w(TAG, "save source", e);
                    }
                })
                .setNegativeButton("Cancel", null).show();
    }

    // ------------------------------------------------------------------ browsing
    private void go(String text) {
        text = text.trim();
        if (text.isEmpty()) return;
        String url;
        if (text.matches("(?i)^https?://.*")) url = text;
        else if (!text.contains(" ") && text.matches("^[^/\\s]+\\.[a-zA-Z]{2,}(/.*)?$")) url = "https://" + text;
        else {
            try {
                url = "https://www.google.com/search?tbm=isch&q=" + URLEncoder.encode(text, "UTF-8");
            } catch (Exception e) {
                url = "https://www.google.com/search?tbm=isch&q=" + text;
            }
        }
        InputMethodManager imm = (InputMethodManager) getSystemService(INPUT_METHOD_SERVICE);
        if (imm != null) imm.hideSoftInputFromWindow(address.getWindowToken(), 0);
        address.clearFocus();
        web.requestFocus();
        web.loadUrl(url);
    }

    private void openOutside() {
        String url = web.getUrl();
        if (url == null) return;
        try {
            Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
            i.addCategory(Intent.CATEGORY_BROWSABLE);
            startActivity(i);
            Toast.makeText(this, "Share pictures from the browser to Krita to add them", Toast.LENGTH_LONG).show();
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, "No web browser found", Toast.LENGTH_SHORT).show();
        }
    }

    private void setupWeb() {
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setDatabaseEnabled(true);
        s.setLoadWithOverviewMode(true);
        s.setUseWideViewPort(true);
        s.setBuiltInZoomControls(true);
        s.setDisplayZoomControls(false);
        // Sign-in buttons ("Continue with Google") open a window of their own: allowed, see onCreateWindow
        s.setSupportMultipleWindows(true);
        s.setJavaScriptCanOpenWindowsAutomatically(true);
        s.setMediaPlaybackRequiresUserGesture(true);
        // Google refuses to sign in inside an app's web view, which it tells by "; wv" and "Version/4.0" in the
        // browser name: we present ourselves as the Chrome this web view is built on
        userAgent = s.getUserAgentString().replace("; wv)", ")").replaceAll("Version/\\S+\\s", "");
        s.setUserAgentString(userAgent);
        CookieManager cm = CookieManager.getInstance();
        cm.setAcceptCookie(true);
        cm.setAcceptThirdPartyCookies(web, true);
        web.setBackgroundColor(cPanel);
        web.addJavascriptInterface(new Bridge(), "TmRef");
        web.setWebChromeClient(new WebChromeClient() {
            @Override
            public void onProgressChanged(WebView v, int p) {
                progress.setProgress(p);
                progress.setVisibility(p >= 100 ? View.INVISIBLE : View.VISIBLE);
                if (p >= 50) inject();
            }

            @Override
            public boolean onCreateWindow(WebView v, boolean dialog, boolean gesture, android.os.Message msg) {
                openPopup(msg);
                return true;
            }

            @Override
            public void onCloseWindow(WebView w) {
                closePopup();
            }
        });
        web.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) {
                String scheme = r.getUrl().getScheme();
                if ("http".equals(scheme) || "https".equals(scheme)) return false;
                String fallback = r.getUrl().getQueryParameter("browser_fallback_url");
                if ("intent".equals(scheme)) {
                    String u = r.getUrl().toString();
                    int k = u.indexOf("S.browser_fallback_url=");
                    if (k >= 0) {
                        String f = u.substring(k + 23);
                        int e = f.indexOf(';');
                        if (e >= 0) f = f.substring(0, e);
                        v.loadUrl(Uri.decode(f));
                    }
                } else if (fallback != null) {
                    v.loadUrl(fallback);
                }
                return true;          // app links (pinterest://, intent://) stay out: we are the browser here
            }

            @Override
            public void onPageStarted(WebView v, String url, Bitmap icon) {
                if (!address.hasFocus()) address.setText(url);
                updateNav();
                Uri u = Uri.parse(url);
                if ("accounts.google.com".equals(u.getHost()) && url.contains("disallowed")) {
                    showNotice("Google refused to sign in here. Sign in with email and password, "
                            + "or open the page in your browser and share pictures to Krita.",
                            "Open in browser", x -> openOutside());
                } else if (isOnline(WebRefActivity.this)) {
                    showNotice(null, null, null);
                }
            }

            @Override
            public void onPageFinished(WebView v, String url) {
                if (!address.hasFocus()) address.setText(url);
                updateNav();
                inject();
                CookieManager.getInstance().flush();
            }

            @Override
            public void onReceivedError(WebView v, WebResourceRequest r, WebResourceError e) {
                if (!r.isForMainFrame()) return;
                if (!isOnline(WebRefActivity.this)) {
                    showNotice("No internet. Pictures you already collected are kept.", "Try again", x -> web.reload());
                } else {
                    showNotice("This page couldn't be loaded.", "Try again", x -> web.reload());
                }
            }
        });
    }

    /** True for the pages of a sign-in window (Google, Apple, Facebook and the sites' own login pages). */
    private static boolean signInPage(Uri u) {
        String h = u.getHost() == null ? "" : u.getHost();
        String all = (h + u.getPath()).toLowerCase(java.util.Locale.ROOT);
        return h.startsWith("accounts.") || h.contains("appleid.") || h.contains("facebook.com")
                || all.contains("oauth") || all.contains("login") || all.contains("signin") || all.contains("auth")
                || all.contains("gsi/") || all.contains("about:blank") || u.toString().startsWith("about:");
    }

    private void openPopup(android.os.Message msg) {
        closePopup();
        WebView w = new WebView(this);
        WebSettings s = w.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setSupportMultipleWindows(true);
        s.setJavaScriptCanOpenWindowsAutomatically(true);
        s.setUserAgentString(userAgent);
        CookieManager.getInstance().setAcceptThirdPartyCookies(w, true);
        w.setWebChromeClient(new WebChromeClient() {
            @Override
            public void onCloseWindow(WebView x) {
                closePopup();
            }
        });
        w.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) {
                Uri u = r.getUrl();
                String scheme = u.getScheme();
                if (!"http".equals(scheme) && !"https".equals(scheme)) return true;
                if (!signInPage(u) && r.isForMainFrame()) {
                    // an ordinary link that wanted a new tab: open it in the page itself
                    web.loadUrl(u.toString());
                    closePopup();
                    return true;
                }
                return false;
            }

            @Override
            public void onPageFinished(WebView v, String url) {
                CookieManager.getInstance().flush();
            }
        });
        popup = w;
        popupBox = new LinearLayout(this);
        popupBox.setOrientation(LinearLayout.VERTICAL);
        popupBox.setBackgroundColor(cBar);
        LinearLayout head = new LinearLayout(this);
        head.setGravity(Gravity.CENTER_VERTICAL);
        head.setPadding(dp(8), 0, dp(8), 0);
        TextView title = new TextView(this);
        title.setText("Sign in");
        title.setTextColor(cText);
        title.setTextSize(15);
        LinearLayout.LayoutParams tp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT);
        tp.weight = 1;
        head.addView(title, tp);
        head.addView(button("✕  Close", "Close the sign-in window", v -> closePopup()),
                lp(ViewGroup.LayoutParams.WRAP_CONTENT, dp(38), 4));
        popupBox.addView(head, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(48)));
        LinearLayout.LayoutParams wp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0);
        wp.weight = 1;
        popupBox.addView(w, wp);
        webBox.addView(popupBox, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        WebView.WebViewTransport t = (WebView.WebViewTransport) msg.obj;
        t.setWebView(w);
        msg.sendToTarget();
    }

    private void closePopup() {
        if (popup == null) return;
        WebView w = popup;
        popup = null;
        if (popupBox != null) webBox.removeView(popupBox);
        popupBox = null;
        w.stopLoading();
        w.destroy();
        CookieManager.getInstance().flush();
        web.reload();           // the page now knows you are signed in
    }

    private void updateNav() {
        backBtn.setAlpha(web.canGoBack() ? 1f : 0.35f);
        fwdBtn.setAlpha(web.canGoForward() ? 1f : 0.35f);
    }

    // the + buttons over the pictures of a page
    private static final String JS =
        "(function(){\n"
        + "if(window.__tmref){window.__tmref.refresh();return;}\n"
        + "var FILL='%FILL%';\n"
        + "var layer=document.createElement('div');\n"
        + "layer.style.cssText='position:fixed;left:0;top:0;width:0;height:0;overflow:visible;z-index:2147483647;pointer-events:none;';\n"
        + "(document.body||document.documentElement).appendChild(layer);\n"
        + "var btns=new Map(),raf=0;\n"
        + "function best(im){var u=im.currentSrc||im.src||'';var ss=im.getAttribute('srcset');\n"
        + " if(ss){var bw=-1;ss.split(/,\\s+/).forEach(function(p){var t=p.trim().split(/\\s+/);if(!t[0])return;var w=1;\n"
        + "  if(t[1]){w=parseFloat(t[1])||1;if(/x$/.test(t[1]))w*=1000;}if(w>=bw){bw=w;u=t[0];}});}\n"
        + " try{u=new URL(u,location.href).href;}catch(e){}\n"
        + " var a=im.closest?im.closest('a[href]'):null;\n"
        + " if(a&&/\\.(jpe?g|png|webp|gif|avif)(\\?|#|$)/i.test(a.href))u=a.href;return u;}\n"
        + "function look(b,st){b.dataset.st=st;var on=st!=='none';\n"
        + " b.textContent=st==='wait'?'\\u2026':(on?'Collected \\u2713':'+');\n"
        + " b.style.background=on?FILL:'rgba(28,30,36,.62)';b.style.width=on?'auto':'30px';\n"
        + " b.style.padding=on?'0 9px':'0';b.style.fontSize=on?'12px':'20px';}\n"
        + "function make(im){var b=document.createElement('div');\n"
        + " b.style.cssText='position:absolute;left:0;top:0;height:30px;border-radius:15px;border:1.5px solid #fff;'\n"
        + "  +'color:#fff;font:600 20px/27px sans-serif;text-align:center;box-sizing:border-box;white-space:nowrap;'\n"
        + "  +'pointer-events:auto;box-shadow:0 1px 6px rgba(0,0,0,.5);user-select:none;-webkit-user-select:none;cursor:pointer;';\n"
        + " ['pointerdown','pointerup','mousedown','mouseup','touchstart','touchend','contextmenu'].forEach(function(t){\n"
        + "  b.addEventListener(t,function(e){e.stopPropagation();},true);});\n"
        + " b.addEventListener('click',function(e){e.preventDefault();e.stopPropagation();\n"
        + "  var u=best(im);var st=TmRef.toggle(u,location.href,document.title||'');sync(u,st);},true);\n"
        + " layer.appendChild(b);look(b,TmRef.state(best(im)));return b;}\n"
        + "function sync(u,st){btns.forEach(function(b,im){if(best(im)===u)look(b,st);});}\n"
        + "function place(){raf=0;var vw=innerWidth,vh=innerHeight,imgs=document.images,seen=new Set();\n"
        + " for(var i=0;i<imgs.length;i++){var im=imgs[i];var r=im.getBoundingClientRect();\n"
        + "  if(r.width<96||r.height<96||r.bottom<30||r.top>vh-30||r.right<30||r.left>vw-30)continue;\n"
        + "  var u=im.currentSrc||im.src||'';if(!u||u.indexOf('blob:')===0)continue;\n"
        + "  seen.add(im);var b=btns.get(im);if(!b){b=make(im);btns.set(im,b);}\n"
        + "  var x=Math.min(r.right,vw)-b.offsetWidth-6,y=Math.max(r.top,0)+6;\n"
        + "  b.style.transform='translate('+Math.round(x)+'px,'+Math.round(y)+'px)';b.style.display='block';}\n"
        + " btns.forEach(function(b,im){if(!seen.has(im)){if(!im.isConnected){b.remove();btns.delete(im);}else b.style.display='none';}});}\n"
        + "function later(){if(!raf)raf=requestAnimationFrame(place);}\n"
        + "addEventListener('scroll',later,true);addEventListener('resize',later);\n"
        + "new MutationObserver(later).observe(document.documentElement,{childList:true,subtree:true,attributes:true,attributeFilter:['src','srcset','style','class']});\n"
        + "setInterval(later,700);\n"
        + "window.__tmref={refresh:function(){btns.forEach(function(b,im){look(b,TmRef.state(best(im)));});later();},\n"
        + " failed:function(u){sync(u,'none');}};\n"
        + "later();})();";

    private void inject() {
        if (web == null) return;
        String fill = String.format("#%06x", cFill & 0xffffff);
        web.evaluateJavascript(JS.replace("%FILL%", fill), null);
    }

    private void refreshPage() {
        ui.post(() -> {
            if (web != null) web.evaluateJavascript("window.__tmref&&window.__tmref.refresh()", null);
        });
    }

    // ------------------------------------------------------------------ the basket
    private static JSONArray readList(File f) {
        try {
            if (!f.exists()) return new JSONArray();
            byte[] b = new byte[(int) f.length()];
            try (InputStream in = new java.io.FileInputStream(f)) {
                int off = 0;
                while (off < b.length) {
                    int n = in.read(b, off, b.length - off);
                    if (n < 0) break;
                    off += n;
                }
            }
            return new JSONArray(new String(b, StandardCharsets.UTF_8));
        } catch (Exception e) {
            return new JSONArray();
        }
    }

    private static void writeList(File f, JSONArray a) {
        try {
            File tmp = new File(f.getPath() + ".tmp");
            try (FileOutputStream out = new FileOutputStream(tmp)) {
                out.write(a.toString().getBytes(StandardCharsets.UTF_8));
            }
            if (!tmp.renameTo(f)) Log.w(TAG, "rename failed " + f);
        } catch (Exception e) {
            Log.w(TAG, "write " + f, e);
        }
    }

    private static int indexOfUrl(JSONArray a, String url) {
        for (int i = 0; i < a.length(); ++i) {
            JSONObject o = a.optJSONObject(i);
            if (o != null && url.equals(o.optString("url"))) return i;
        }
        return -1;
    }

    private class Bridge {
        @JavascriptInterface
        public String state(String url) {
            synchronized (LOCK) {
                if (pending.contains(url)) return "wait";
                return indexOfUrl(readList(basketFile()), url) >= 0 ? "in" : "none";
            }
        }

        @JavascriptInterface
        public String toggle(String url, String page, String title) {
            if (url == null || url.isEmpty()) return "none";
            synchronized (LOCK) {
                if (pending.contains(url)) {            // tapped again while it was still downloading: forget it
                    cancelled.add(url);
                    pending.remove(url);
                    ui.post(WebRefActivity.this::updateCounter);
                    return "none";
                }
                JSONArray a = readList(basketFile());
                int i = indexOfUrl(a, url);
                if (i >= 0) {
                    JSONObject o = a.optJSONObject(i);
                    new File(o.optString("file")).delete();
                    a.remove(i);
                    writeList(basketFile(), a);
                    ui.post(WebRefActivity.this::updateCounter);
                    return "none";
                }
                pending.add(url);
                cancelled.remove(url);
            }
            ui.post(WebRefActivity.this::updateCounter);
            pool.execute(() -> collect(url, page, title));
            return "wait";
        }
    }

    private void collect(String url, String page, String title) {
        File f = null;
        String used = null;
        for (String cand : candidates(url)) {
            f = download(cand, page);
            if (f != null) {
                used = cand;
                break;
            }
        }
        boolean ok = false;
        synchronized (LOCK) {
            boolean dropped = cancelled.remove(url);
            pending.remove(url);
            if (f != null && !dropped) {
                try {
                    JSONArray a = readList(basketFile());
                    a.put(new JSONObject().put("file", f.getAbsolutePath()).put("url", url).put("image", used)
                            .put("page", page).put("title", title));
                    writeList(basketFile(), a);
                    ok = true;
                } catch (Exception e) {
                    Log.w(TAG, "basket", e);
                }
            }
            if (!ok && f != null) f.delete();
            if (!ok && !dropped) {
                final String u = url;
                ui.post(() -> {
                    if (destroyed) return;
                    Toast.makeText(this, "This picture couldn't be downloaded", Toast.LENGTH_SHORT).show();
                    web.evaluateJavascript("window.__tmref&&window.__tmref.failed(" + JSONObject.quote(u) + ")", null);
                });
            }
        }
        ui.post(this::updateCounter);
        refreshPage();
    }

    /** The large picture first: sites show small thumbnails in their grids. */
    static List<String> candidates(String url) {
        ArrayList<String> c = new ArrayList<>();
        try {
            Uri u = Uri.parse(url);
            String host = u.getHost() == null ? "" : u.getHost();
            if (host.endsWith("pinimg.com")) {
                String big = url.replaceFirst("/(\\d+x\\d*|\\d+x\\d+_RS)/", "/originals/");
                if (!big.equals(url)) c.add(big);
                String mid = url.replaceFirst("/(\\d+x\\d*|\\d+x\\d+_RS)/", "/736x/");
                if (!mid.equals(url) && !c.contains(mid)) c.add(mid);
            } else if (host.contains("artstation.com")) {
                String re = "/(smaller_square|small_square|micro_square|small|medium|thumb|square)/";
                String big = url.replaceFirst(re, "/4k/");
                if (!big.equals(url)) c.add(big);
                String large = url.replaceFirst(re, "/large/");
                if (!large.equals(url)) c.add(large);
            } else if (host.equals("upload.wikimedia.org") && url.contains("/thumb/")) {
                String full = url.replaceFirst("/thumb/", "/").replaceFirst("/[^/]+$", "");
                c.add(full);
            } else if (host.endsWith("gstatic.com") || host.endsWith("googleusercontent.com")) {
                // Google Images previews: ask for a bigger size where the address carries one
                String big = url.replaceAll("=w\\d+-h\\d+", "=w2048-h2048").replaceAll("=s\\d+", "=s2048");
                if (!big.equals(url)) c.add(big);
            }
        } catch (Exception e) {
            Log.w(TAG, "candidates", e);
        }
        if (!c.contains(url)) c.add(url);
        return c;
    }

    private File newBasketFile() {
        return new File(new File(root(), "basket"), "ref-" + System.currentTimeMillis() + "-"
                + Math.abs((int) (Math.random() * 1e6)));
    }

    /** Downloads one picture into the basket folder, made at most 2048 px; null if it is not a picture. */
    private File download(String url, String page) {
        try {
            byte[] data;
            if (url.startsWith("data:")) {
                int k = url.indexOf(',');
                if (k < 0 || !url.substring(0, k).contains(";base64")) return null;
                data = Base64.decode(url.substring(k + 1), Base64.DEFAULT);
            } else {
                HttpURLConnection con = null;
                URL target = new URL(url);
                for (int hop = 0; hop < 5; ++hop) {
                    con = (HttpURLConnection) target.openConnection();
                    con.setInstanceFollowRedirects(false);
                    con.setConnectTimeout(15000);
                    con.setReadTimeout(30000);
                    con.setRequestProperty("User-Agent", userAgent);
                    con.setRequestProperty("Accept", "image/avif,image/webp,image/png,image/jpeg,image/*;q=0.8");
                    if (page != null && !page.isEmpty()) con.setRequestProperty("Referer", page);
                    String cookie = CookieManager.getInstance().getCookie(target.toString());
                    if (cookie != null) con.setRequestProperty("Cookie", cookie);
                    int code = con.getResponseCode();
                    if (code >= 300 && code < 400 && con.getHeaderField("Location") != null) {
                        target = new URL(target, con.getHeaderField("Location"));
                        con.disconnect();
                        continue;
                    }
                    if (code != 200) {
                        con.disconnect();
                        return null;
                    }
                    break;
                }
                if (con == null) return null;
                try (InputStream in = con.getInputStream()) {
                    ByteArrayOutputStream bo = new ByteArrayOutputStream();
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = in.read(buf)) > 0) {
                        bo.write(buf, 0, n);
                        if (bo.size() > MAX_BYTES) return null;
                    }
                    data = bo.toByteArray();
                } finally {
                    con.disconnect();
                }
            }
            return store(data);
        } catch (Exception e) {
            Log.i(TAG, "download failed " + url + ": " + e);
            return null;
        }
    }

    /** Keeps the picture as it is when it is a PNG / JPEG of at most 2048 px, otherwise makes one. */
    private File store(byte[] data) throws Exception {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(data, 0, data.length, o);
        if (o.outWidth <= 0 || o.outHeight <= 0) return null;
        String mime = o.outMimeType == null ? "" : o.outMimeType;
        boolean keep = Math.max(o.outWidth, o.outHeight) <= MAX_SIDE
                && (mime.equals("image/jpeg") || mime.equals("image/png"));
        File f = newBasketFile();
        if (keep) {
            try (FileOutputStream out = new FileOutputStream(f)) {
                out.write(data);
            }
            return f;
        }
        int sample = 1;
        while (Math.max(o.outWidth, o.outHeight) / (sample * 2) >= MAX_SIDE) sample *= 2;
        BitmapFactory.Options d = new BitmapFactory.Options();
        d.inSampleSize = sample;
        Bitmap bm = BitmapFactory.decodeByteArray(data, 0, data.length, d);
        if (bm == null) return null;
        int side = Math.max(bm.getWidth(), bm.getHeight());
        if (side > MAX_SIDE) {
            float k = (float) MAX_SIDE / side;
            Bitmap s = Bitmap.createScaledBitmap(bm, Math.max(1, Math.round(bm.getWidth() * k)),
                    Math.max(1, Math.round(bm.getHeight() * k)), true);
            if (s != bm) bm.recycle();
            bm = s;
        }
        try (FileOutputStream out = new FileOutputStream(f)) {
            if (bm.hasAlpha()) bm.compress(Bitmap.CompressFormat.PNG, 100, out);
            else bm.compress(Bitmap.CompressFormat.JPEG, 92, out);
        }
        bm.recycle();
        return f;
    }

    private void updateCounter() {
        if (counter == null) return;
        int n, waiting;
        synchronized (LOCK) {
            n = readList(basketFile()).length();
            waiting = pending.size();
        }
        counter.setText(waiting > 0 ? n + " collected  ·  " + waiting + " loading" : n + " collected");
        applyBtn.setEnabled(n > 0);
        applyBtn.setAlpha(n > 0 ? 1f : 0.4f);
        applyBtn.setBackground(round(n > 0 ? cFill : cChip, 7, 0));
    }

    private void basketMenu() {
        int n = basketCount(this);
        if (n == 0) {
            Toast.makeText(this, "Tap + on a picture to collect it", Toast.LENGTH_SHORT).show();
            return;
        }
        new AlertDialog.Builder(this)
                .setMessage(n + (n == 1 ? " picture is" : " pictures are")
                        + " waiting in the basket. They stay here until you apply them.")
                .setPositiveButton("Apply to References", (d, w) -> apply())
                .setNeutralButton("Empty the basket", (d, w) -> {
                    synchronized (LOCK) {
                        JSONArray a = readList(basketFile());
                        for (int i = 0; i < a.length(); ++i) {
                            JSONObject o = a.optJSONObject(i);
                            if (o != null) new File(o.optString("file")).delete();
                        }
                        writeList(basketFile(), new JSONArray());
                    }
                    updateCounter();
                    refreshPage();
                })
                .setNegativeButton("Keep", null).show();
    }

    /** Hands the basket to Krita (added to applied.json, which the plugin reads) and closes. */
    private void apply() {
        int n;
        synchronized (LOCK) {
            JSONArray a = readList(basketFile());
            n = a.length();
            if (n == 0) return;
            JSONArray done = readList(appliedFile());
            for (int i = 0; i < a.length(); ++i) done.put(a.opt(i));
            writeList(appliedFile(), done);
            writeList(basketFile(), new JSONArray());
        }
        Log.i(TAG, "applied " + n);
        finish();
    }

    // ------------------------------------------------------------------ pictures shared from other apps
    private boolean handleShare(Intent in) {
        String act = in.getAction();
        if (Intent.ACTION_SEND.equals(act) || Intent.ACTION_SEND_MULTIPLE.equals(act)) {
            String type = in.getType() == null ? "" : in.getType();
            if (type.startsWith("text/")) {
                String text = in.getStringExtra(Intent.EXTRA_TEXT);
                if (web == null) {
                    buildUi();
                    immersive();
                    updateCounter();
                }
                if (text != null) {
                    java.util.regex.Matcher m = java.util.regex.Pattern.compile("https?://\\S+").matcher(text);
                    if (m.find()) web.loadUrl(m.group());
                    else go(text);
                }
                return true;
            }
            final ArrayList<Uri> uris = new ArrayList<>();
            if (Intent.ACTION_SEND.equals(act)) {
                Uri u = in.getParcelableExtra(Intent.EXTRA_STREAM);
                if (u != null) uris.add(u);
            } else {
                ArrayList<Uri> l = in.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
                if (l != null) uris.addAll(l);
            }
            final Context app = getApplicationContext();
            new Thread(() -> {
                int added = 0;
                for (Uri u : uris) {
                    try (InputStream s = app.getContentResolver().openInputStream(u)) {
                        if (s == null) continue;
                        ByteArrayOutputStream bo = new ByteArrayOutputStream();
                        byte[] buf = new byte[65536];
                        int n;
                        while ((n = s.read(buf)) > 0 && bo.size() <= MAX_BYTES) bo.write(buf, 0, n);
                        File f = store(bo.toByteArray());
                        if (f == null) continue;
                        synchronized (LOCK) {
                            JSONArray done = readList(appliedFile());
                            done.put(new JSONObject().put("file", f.getAbsolutePath()).put("url", u.toString())
                                    .put("page", "").put("title", "Shared"));
                            writeList(appliedFile(), done);
                        }
                        ++added;
                    } catch (Exception e) {
                        Log.w(TAG, "shared picture", e);
                    }
                }
                final int k = added;
                ui.post(() -> Toast.makeText(app, k > 0
                        ? (k == 1 ? "Sent to Krita's references" : k + " pictures sent to Krita's references")
                        : "Krita couldn't read this picture", Toast.LENGTH_LONG).show());
            }).start();
            finish();
            return true;
        }
        return false;
    }
}
