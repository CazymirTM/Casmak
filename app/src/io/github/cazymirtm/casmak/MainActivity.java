package io.github.cazymirtm.casmak;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.View;
import android.view.WindowInsets;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.EditText;
import android.widget.TextView;
import android.widget.Toast;
import android.window.OnBackInvokedDispatcher;
import java.util.Locale;

/** Finds the PS5 and shows its page, menu/web/index.html, which comes from the PS5 and so always fits its menu. */
public final class MainActivity extends Activity {
    private static final long RETRY_MILLISECONDS = 500;

    private WebView web;
    private View find;
    private View help;
    private View busy;
    private TextView status;
    private EditText address;
    private boolean isSearching;
    private boolean isFailed;
    private boolean isFirstLoad; /* of the page, after a search */
    private int triesLeft;

    @Override
    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        setContentView(R.layout.main);
        web = findViewById(R.id.web);
        find = findViewById(R.id.find);
        help = findViewById(R.id.help);
        busy = findViewById(R.id.busy);
        status = findViewById(R.id.status);
        address = findViewById(R.id.address);

        findViewById(R.id.root).setOnApplyWindowInsetsListener(MainActivity::keepClear);
        findViewById(R.id.again).setOnClickListener(view -> search());
        findViewById(R.id.connect).setOnClickListener(view -> connect());
        address.setOnEditorActionListener((view, action, event) -> {
            connect();
            return true;
        });
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher()
                    .registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::goBack);
        }

        web.setBackgroundColor(getColor(R.color.night));
        WebSettings settings = web.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);
        web.addJavascriptInterface(new Bridge(), "CasmakApp");
        web.setWebViewClient(new Client());
        search();
    }

    @Override
    protected void onResume() {
        super.onResume();
        web.onResume();
    }

    @Override
    protected void onPause() {
        web.onPause(); /* which closes the connection, so the TV does not think that the phone still listens */
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        web.destroy();
        super.onDestroy();
    }

    /** From Android 15 on, an app is also behind the bars of the phone and its keyboard. */
    private static WindowInsets keepClear(View view, WindowInsets insets) {
        if (Build.VERSION.SDK_INT < 30) {
            return view.onApplyWindowInsets(insets);
        }
        android.graphics.Insets bars = insets.getInsets(
                WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
        view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
        return WindowInsets.CONSUMED;
    }

    @Override
    @SuppressWarnings("deprecation") /* what Android calls before version 13 */
    @SuppressLint("GestureBackNavigation")
    public void onBackPressed() {
        goBack();
    }

    private void goBack() {
        if (web.getVisibility() == View.VISIBLE && web.canGoBack()) {
            web.goBack();
        } else {
            finish();
        }
    }

    /* --- Finding the PS5 --- */

    private void search() {
        if (isSearching) {
            return;
        }
        showLooking();
        new Thread(() -> {
            String found = Ps5.find(this);
            runOnUiThread(() -> show(found, getString(R.string.not_found)));
        }).start();
    }

    private void connect() {
        String typed = Ps5.addressIn(address.getText().toString());
        if (typed == null) {
            status.setText(R.string.bad_address);
            address.requestFocus();
            return;
        }
        if (isSearching) {
            return;
        }
        showLooking();
        new Thread(() -> {
            boolean isThere = Ps5.isThere(typed);
            if (isThere) {
                Ps5.remember(this, typed);
            }
            runOnUiThread(() -> show(isThere ? typed : null, getString(R.string.wrong_address, typed)));
        }).start();
    }

    private void showLooking() {
        isSearching = true;
        status.setText(R.string.looking);
        busy.setVisibility(View.VISIBLE);
        help.setVisibility(View.GONE);
        find.setVisibility(View.VISIBLE);
        web.setVisibility(View.GONE);
    }

    private void show(String found, String problem) {
        isSearching = false;
        if (isDestroyed()) {
            return;
        }
        if (found == null) {
            showProblem(problem);
            return;
        }
        triesLeft = 3;
        load(found);
    }

    private void load(String found) {
        isFailed = false;
        isFirstLoad = true;
        triesLeft--;
        web.loadUrl(Ps5.pageOf(found));
    }

    private void showProblem(String problem) {
        status.setText(problem);
        busy.setVisibility(View.GONE);
        help.setVisibility(View.VISIBLE);
        find.setVisibility(View.VISIBLE);
        web.setVisibility(View.GONE);
        if (address.getText().length() == 0) {
            address.setText(Ps5.lastAddress(this));
        }
    }

    private final class Client extends WebViewClient {
        /** Only the page of the PS5 opens in here, as it can reach the {@link Bridge}. The browser gets all other links. */
        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            Uri link = request.getUrl();
            if (link.toString().startsWith(Ps5.pageOf(Ps5.lastAddress(MainActivity.this)))) {
                return false;
            }
            if ("https".equals(link.getScheme())) {
                try {
                    startActivity(new Intent(Intent.ACTION_VIEW, link));
                } catch (ActivityNotFoundException e) {
                    Toast.makeText(MainActivity.this, R.string.no_app_for_link, Toast.LENGTH_SHORT).show();
                }
            }
            return true;
        }

        @Override
        public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
            Log.w("Casmak", request.getUrl() + ": " + error.getErrorCode() + " " + error.getDescription());
            if (request.isForMainFrame()) {
                isFailed = true;
                if (triesLeft > 0) { /* it was there a moment ago, so only the connection broke */
                    web.postDelayed(() -> load(Ps5.lastAddress(MainActivity.this)), RETRY_MILLISECONDS);
                } else {
                    showProblem(getString(R.string.not_found));
                }
            }
        }

        @Override
        public void onPageFinished(WebView view, String url) {
            /* Android also calls this when the page only moves to another part of itself. */
            if (isFirstLoad && !isFailed) {
                isFirstLoad = false;
                web.clearHistory(); /* Back leaves the app from here, and not to a page before a new search */
                web.setVisibility(View.VISIBLE);
                find.setVisibility(View.GONE);
            }
        }
    }

    /* --- What the page can ask for. It calls these on another thread. --- */

    private final class Bridge {
        /** Puts a row on the home screen. Gives a text for the player. */
        @JavascriptInterface
        public String pin(String path, String row, String label) {
            ShortcutManager manager = getSystemService(ShortcutManager.class);
            if (manager == null || !manager.isRequestPinShortcutSupported()) {
                return getString(R.string.no_pinning);
            }
            Intent press = new Intent(MainActivity.this, PressActivity.class)
                    .setAction(Intent.ACTION_VIEW)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK)
                    .putExtra(PressActivity.PATH, path)
                    .putExtra(PressActivity.ROW, row)
                    .putExtra(PressActivity.LABEL, label);
            ShortcutInfo shortcut = new ShortcutInfo.Builder(MainActivity.this, path + "/" + row)
                    .setShortLabel(label)
                    .setLongLabel(label)
                    .setIcon(Icon.createWithAdaptiveBitmap(pictureOf(label)))
                    .setIntent(press)
                    .build();
            boolean isAsked = manager.requestPinShortcut(shortcut, null);
            return isAsked ? getString(R.string.pin_asked, label) : getString(R.string.no_pinning);
        }

        /** When the PS5 stopped answering. The router may have given it another address. */
        @JavascriptInterface
        public void reconnect() {
            runOnUiThread(MainActivity.this::search);
        }
    }

    /** The first letters of the words on the blue of the menu, as all shortcuts of the app would look the same. */
    private Bitmap pictureOf(String label) {
        final int size = 432; /* of which the launcher shows the middle two thirds */
        Bitmap bitmap = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setShader(new LinearGradient(
                0, 0, size, 0, getColor(R.color.blue), getColor(R.color.navy), Shader.TileMode.CLAMP));
        canvas.drawPaint(paint);
        paint.setShader(null);
        paint.setColor(getColor(R.color.edge));
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        paint.setTextSize(size * 0.28F);
        StringBuilder letters = new StringBuilder();
        for (String word : label.split("[^\\p{L}\\p{N}]+")) {
            if (!word.isEmpty() && letters.length() < 2) {
                letters.append(word.charAt(0));
            }
        }
        float middle = (size - paint.ascent() - paint.descent()) / 2;
        canvas.drawText(letters.toString().toUpperCase(Locale.ROOT), size / 2F, middle, paint);
        return bitmap;
    }
}
