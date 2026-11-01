package dev.recompkit;

import android.app.Activity;
import android.net.Uri;
import android.os.Bundle;
import android.os.Message;
import android.webkit.CookieManager;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.webkit.WebChromeClient;

/**
 * GOG.com's own sign-in page (host/launcher/linux/gog.cpp login_url), as the
 * SwiftUI launcher shows it in a web view: the player types their name and
 * password there, never into the app. When the page sends the browser on to
 * embed.gog.com/on_login_success, the code in that address goes to the
 * launcher (RecompActivity.nativeGogCode), which trades it for tokens, and
 * the page closes. Closing it without signing in hands back an empty code.
 * The page's cookies go with it.
 */
public class GogSignInActivity extends Activity {
    static final String EXTRA_URL = "url";
    private boolean delivered;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        WebView web = new WebView(this);
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setSupportMultipleWindows(true);
        web.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                return take(request.getUrl());
            }

            @Override
            public void onPageStarted(WebView view, String url, android.graphics.Bitmap favicon) {
                if (url != null)
                    take(Uri.parse(url));
            }
        });
        // The sign-in page's pop-ups (another provider's sign-in) open in
        // this same page, as createWebViewWith does on the Mac.
        web.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onCreateWindow(WebView view, boolean dialog, boolean user, Message result) {
                WebView.WebViewTransport transport = (WebView.WebViewTransport) result.obj;
                transport.setWebView(view);
                result.sendToTarget();
                return true;
            }
        });
        setContentView(web);
        String url = getIntent().getStringExtra(EXTRA_URL);
        if (url != null)
            web.loadUrl(url);
        else
            finish();
    }

    /** True when `uri` is the page the sign-in lands on: its code goes back. */
    private boolean take(Uri uri) {
        if (uri == null || !"embed.gog.com".equals(uri.getHost()) || !"/on_login_success".equals(uri.getPath()))
            return false;
        String code = uri.getQueryParameter("code");
        deliver(code != null ? code : "");
        finish();
        return true;
    }

    private void deliver(String code) {
        if (delivered)
            return;
        delivered = true;
        RecompActivity.nativeGogCode(code);
    }

    @Override
    protected void onDestroy() {
        deliver("");
        CookieManager.getInstance().removeAllCookies(null);
        super.onDestroy();
    }
}
