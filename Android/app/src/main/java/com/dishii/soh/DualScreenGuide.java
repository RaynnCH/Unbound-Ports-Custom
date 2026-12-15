package com.dishii.soh;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.LinearLayout;

import org.json.JSONObject;
import org.jsoup.Jsoup;
import org.jsoup.nodes.Document;
import org.jsoup.nodes.Element;
import org.jsoup.safety.Safelist;

import java.io.File;
import java.io.InputStream;
import java.io.IOException;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.ByteArrayOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import android.util.AtomicFile;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class DualScreenGuide extends LinearLayout {
    static final int MISSING_LINK = 3;
    private static final String ROOT = "The Legend of Zelda: Ocarina of Time";
    private static final String HOST = "https://strategywiki.org";
    private static final String ILLUSTRATED = "https://www.zeldadungeon.net/ocarina-of-time-walkthrough/";
    private final Activity activity;
    private final WebView reader;
    private final SharedPreferences prefs;
    private final ExecutorService network = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());
    private final String key, book;
    private final int quest;
    private int request;
    private final ArrayDeque<String> history = new ArrayDeque<>();
    private String chapter;
    private boolean loaded;
    private static final String[] DUNGEONS = {"Inside the Deku Tree", "Dodongo's Cavern", "Jabu-Jabu's Belly",
        "Forest Temple", "Fire Temple", "Water Temple", "Spirit Temple", "Shadow Temple", "Bottom of the Well", "Ice Cavern"};
    private static final String GUIDE_FEEDBACK = "https://github.com/linkzenic/Unbound-Ports/issues/new";
    private static final String GUIDE_NOTICE = "<p><small>This walkthrough is a work in progress. "
        + "Found a missing step or a better route? <a href='" + GUIDE_FEEDBACK
        + "'>Suggest a correction on GitHub</a> and tell us which room you’re in.</small></p>";
    private static final String OOT_INDEX = "oot/walkthrough";
    private static final String[] OOT_CHAPTERS = {"The Beginning", "Inside the Deku Tree", "Hyrule Castle",
        "Kakariko Village", "Goron City", "The Lost Woods", "Dodongo's Cavern", "Jabu-Jabu's Belly",
        "Temple of Time", "Forest Temple", "Fire Temple", "Ice Cavern", "Water Temple", "Bottom of the Well",
        "Shadow Temple", "Gerudo Fortress", "Spirit Temple", "Ganon's Castle"};
    private static final String MQ_INDEX = "mq/walkthrough";
    private static final String[] MQ_CHAPTERS = {"Inside the Deku Tree", "Dodongo's Cavern", "Jabu-Jabu's Belly",
        "Forest Temple", "Fire Temple", "Ice Cavern", "Water Temple", "Bottom of the Well", "Shadow Temple",
        "Spirit Temple", "Ganon's Castle", "Gerudo Training Grounds"};
    private static final String NMQ_INDEX = "nmq/contents";
    private static final String NMQ_PLAYLIST = "PL0dO6BBnaC3D8KuNDeKCBDBf6JkQ-aODG";
    private static final String NMQ_ORIGIN = "https://linkzenic.github.io";
    // Scene order follows OoT's dungeon indices. Times are the author's chapter markers in seconds.
    private static final class VideoChapter {
        final String name, video;
        final int start, textResource;
        VideoChapter(String name, String video, int start, int textResource) {
            this.name = name; this.video = video; this.start = start; this.textResource = textResource;
        }
    }
    private static final VideoChapter[] NMQ = {
        new VideoChapter("Inside the Deku Tree", "TREoiusIn2Q", 0, R.raw.nmq_deku_tree),
        new VideoChapter("Dodongo’s Cavern", "ookXCHcJTbU", 1557, R.raw.nmq_dodongo),
        new VideoChapter("Jabu-Jabu’s Belly", "kuoa8rPtDCI", 1240, R.raw.nmq_jabu),
        new VideoChapter("Forest Temple", "oRxcQs5lv0w", 1557, R.raw.nmq_forest),
        new VideoChapter("Fire Temple", "92JXo3Vw4Po", 1955, R.raw.nmq_fire),
        new VideoChapter("Water Temple", "KG6rbbL_3jM", 2128, R.raw.nmq_water),
        new VideoChapter("Spirit Temple", "4LWSxqwtckg", 0, R.raw.nmq_spirit),
        new VideoChapter("Shadow Temple", "4LWSxqwtckg", 2225, R.raw.nmq_shadow),
        new VideoChapter("Bottom of the Well", "eHZLI-2vwiA", 268, R.raw.nmq_well),
        new VideoChapter("Ice Cavern", "GNHcJyhFa-Q", 2019, R.raw.nmq_ice),
        new VideoChapter("Gerudo Training Ground", "yLwEObqqAe8", 1220, R.raw.nmq_training),
        new VideoChapter("Ganon’s Castle", "NoPaal_dFcA", 1640, R.raw.nmq_castle),
        new VideoChapter("Ganon’s Tower", "J5M_Sl-rAao", 720, R.raw.nmq_tower),
    };
    private int scene;

    DualScreenGuide(Activity activity, Context context, int quest, int file, int scene, boolean firstOpenAfterLoad) {
        super(context);
        this.activity = activity;
        this.scene = scene;
        this.quest = quest;
        book = quest == 1 ? ROOT + " Master Quest" : ROOT;
        key = (quest == 2 ? "nmq-video." : "guide.") + quest + "." + file;
        prefs = activity.getSharedPreferences("dual-screen-guide", Context.MODE_PRIVATE);
        setOrientation(VERTICAL);
        LinearLayout tools = new LinearLayout(context);
        addView(tools);
        reader = new WebView(context);
        if (quest == MISSING_LINK) {
            button(tools, "Walkthrough start", () -> reader.scrollTo(0, 0));
        } else {
            button(tools, "‹ Back", () -> { if (!history.isEmpty()) display(history.pop()); });
            button(tools, "Contents", () -> open(contentsPage()));
            button(tools, "Current dungeon", () -> open(currentChapter()));
            button(tools, quest == 2 ? "Full playlist ↗" : "Zelda Dungeon ↗", () -> {
                Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(quest == 2 ? "https://www.youtube.com/playlist?list=" + NMQ_PLAYLIST : ILLUSTRATED));
                try { activity.startActivity(intent); } catch (android.content.ActivityNotFoundException ignored) { android.widget.Toast.makeText(activity, "No browser available", android.widget.Toast.LENGTH_SHORT).show(); }
            });
        }
        reader.getSettings().setAllowFileAccess(false);
        reader.getSettings().setAllowContentAccess(false);
        reader.getSettings().setBlockNetworkLoads(true);
        reader.getSettings().setTextZoom(110);
        reader.setWebViewClient(new WebViewClient() {
            @Override public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest req) {
                Uri link = req.getUrl();
                String path = link.getPath();
                if (quest == 2 || quest == MISSING_LINK) {
                    if (!req.isForMainFrame()) return false;
                    if (quest == 2 && "https".equals(link.getScheme()) && "linkzenic.github.io".equals(link.getHost()) && path != null && path.startsWith("/nmq/"))
                        open(path.substring(1));
                    else if (GUIDE_FEEDBACK.equals(link.toString()) || ("https".equals(link.getScheme()) && "www.youtube.com".equals(link.getHost())))
                        try { activity.startActivity(new Intent(Intent.ACTION_VIEW,link)); } catch (android.content.ActivityNotFoundException ignored) { }
                    return true;
                }
                if ("creativecommons.org".equals(link.getHost()) || ("strategywiki.org".equals(link.getHost()) && "/w/index.php".equals(path))) {
                    try { activity.startActivity(new Intent(Intent.ACTION_VIEW,link)); } catch (android.content.ActivityNotFoundException ignored) { }
                    return true;
                }
                if ("strategywiki.org".equals(link.getHost()) && path != null && path.startsWith("/wiki/")) {
                    String page = path.substring(6).replace('_',' ');
                    if (page.equals(ROOT) || page.startsWith(ROOT + "/") || page.startsWith(ROOT + " Master Quest/"))
                        open(page);
                }
                return true;
            }
            @Override public void onPageFinished(WebView view, String url) {
                if (chapter != null && loaded && !MQ_INDEX.equals(chapter) && !OOT_INDEX.equals(chapter)) reader.post(() -> reader.scrollTo(0, prefs.getInt(key + ".scroll." + chapter, 0)));
            }
        });
        addView(reader, new LayoutParams(-1, 0, 1));
        display((quest == 0 || quest == 1) && firstOpenAfterLoad ? contentsPage() : prefs.getString(key, currentChapter()));
    }
    private void button(LinearLayout bar, String title, Runnable action) {
        Button b = new Button(getContext()); b.setText(title); b.setAllCaps(false); b.setTextSize(12); b.setPadding(2,0,2,0); b.setTextColor(0xfff2deb2); b.setBackgroundTintList(android.content.res.ColorStateList.valueOf(0xff273449));
        b.setOnClickListener(v -> action.run()); bar.addView(b, new LayoutParams(0, -2, 1));
    }
    private String contentsPage() {
        if (quest == 0) return OOT_INDEX;
        if (quest == 1) return MQ_INDEX;
        if (quest == 2) return NMQ_INDEX;
        return book + "/Table of Contents";
    }
    private String currentChapter() {
        if (quest == MISSING_LINK) return "missinglink/walkthrough";
        int dungeon = scene >= 17 && scene <= 24 ? scene - 17 : scene;
        if (quest == 2) {
            if (dungeon >= 0 && dungeon < 10) return "nmq/" + dungeon;
            if (scene == 11) return "nmq/10";
            if (scene == 13) return "nmq/11";
            if (scene == 10 || scene == 14 || scene == 15 || scene == 25 || scene == 26 || scene == 0x4F) return "nmq/12";
            return NMQ_INDEX;
        }
        return dungeon >= 0 && dungeon < DUNGEONS.length ? book + "/" + DUNGEONS[dungeon] : contentsPage();
    }
    void updateScene(int scene) { this.scene = scene; }
    void move(int dx,int dy) {
        int key = dx < 0 ? android.view.KeyEvent.KEYCODE_DPAD_LEFT : dx > 0 ? android.view.KeyEvent.KEYCODE_DPAD_RIGHT :
                  dy < 0 ? android.view.KeyEvent.KEYCODE_DPAD_UP : android.view.KeyEvent.KEYCODE_DPAD_DOWN;
        reader.requestFocus();
        reader.dispatchKeyEvent(new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN,key));
        reader.dispatchKeyEvent(new android.view.KeyEvent(android.view.KeyEvent.ACTION_UP,key));
    }
    void press() {
        reader.dispatchKeyEvent(new android.view.KeyEvent(0,android.view.KeyEvent.KEYCODE_ENTER));
        reader.dispatchKeyEvent(new android.view.KeyEvent(1,android.view.KeyEvent.KEYCODE_ENTER));
    }
    void remember() {
        if (chapter != null && loaded) prefs.edit().putString(key, chapter).putInt(key + ".scroll." + chapter, reader.getScrollY()).apply();
    }
    void close() { remember(); ++request; network.shutdownNow(); removeView(reader); reader.destroy(); }
    private void show(String body) {
        reader.loadDataWithBaseURL(quest == 2 || quest == MISSING_LINK ? NMQ_ORIGIN : HOST, "<meta name='viewport' content='width=device-width, initial-scale=1'><style>body{background:#15191e;color:#f0e8da;font:17px/1.5 sans-serif;margin:14px}h1,h2,h3{font-family:serif;color:#ffe3a0}a{color:#9ad7ff}li{margin:.35em 0}table{max-width:100%}</style>" + body, "text/html", "UTF-8", null);
    }
    private void displayNewMasterQuest(String page) {
        StringBuilder body = new StringBuilder("<small>New Master Quest</small>");
        reader.getSettings().setJavaScriptEnabled(false);
        reader.getSettings().setBlockNetworkLoads(true);
        for (int i = 0; i < NMQ.length; ++i) {
            VideoChapter part = NMQ[i];
            String route = "nmq/" + i;
            boolean watching = page.equals(route + "/watch");
            if (!watching && !page.equals(route)) continue;
            if (!watching) {
                try (InputStream input = getResources().openRawResource(part.textResource)) {
                    Document guide = Jsoup.parse(input, "UTF-8", NMQ_ORIGIN);
                    loaded = true;
                    Element heading = guide.selectFirst("h1");
                    if (heading != null) heading.after(GUIDE_NOTICE);
                    else guide.body().prepend(GUIDE_NOTICE);
                    show(guide.body().html() + "<p><a href='/" + route + "/watch'>Watch on the lower screen</a></p>");
                    return;
                } catch (IOException ignored) {
                    // Offer the matching episode if the bundled text is unreadable.
                }
            }
            body.append("<h1>").append(part.name).append("</h1>");
            if (watching) {
                reader.getSettings().setBlockNetworkLoads(false);
                reader.getSettings().setJavaScriptEnabled(true);
                body.append("<iframe style='width:100%;aspect-ratio:16/9;border:0' allowfullscreen src='https://www.youtube-nocookie.com/embed/")
                    .append(part.video).append("?playsinline=1&amp;start=").append(part.start).append("'></iframe>");
            } else body.append("<p><a href='/").append(route).append("/watch'>Watch on the lower screen</a></p>");
            body.append("<p><a href='https://www.youtube.com/watch?v=").append(part.video).append("&amp;t=").append(part.start)
                .append("&amp;list=").append(NMQ_PLAYLIST).append("'>Open this chapter on YouTube ↗</a></p>");
            loaded = true;
            show(body.toString());
            return;
        }
        body.append("<h1>New Master Quest walkthrough</h1><p>Choose a dungeon to read its New Master Quest 3.0 guide.</p>").append(GUIDE_NOTICE).append("<ol>");
        for (int i = 0; i < NMQ.length; ++i)
            body.append("<li><a href='/nmq/").append(i).append("'>").append(NMQ[i].name).append("</a></li>");
        loaded = true;
        show(body.append("</ol>").toString());
    }
    private void open(String page) {
        if (chapter != null && !chapter.equals(page)) history.push(chapter);
        display(page);
    }
    private JSONObject fetchChapter(String page) throws Exception {
        File dir = new File(activity.getCacheDir(), "strategywiki");
        dir.mkdirs();
        File file = new File(dir, Uri.encode(page) + ".json");
        AtomicFile cache = new AtomicFile(file);
        if (!file.exists() || System.currentTimeMillis()-file.lastModified() > 7L*86400000L) {
            try {
                String json = Jsoup.connect(HOST + "/w/api.php").data("action","parse","prop","text","format","json","redirects","1","page",page)
                    .userAgent("Unbound-Ports/1.0 (Android walkthrough reader)").ignoreContentType(true).timeout(10000).maxBodySize(4 << 20).execute().body();
                JSONObject parsed = new JSONObject(json).getJSONObject("parse");
                FileOutputStream stream = cache.startWrite();
                try { stream.write(json.getBytes(StandardCharsets.UTF_8)); cache.finishWrite(stream); }
                catch (Exception failed) { cache.failWrite(stream); throw failed; }
                return parsed;
            } catch (Exception e) { if (!file.exists()) throw e; }
        }
        try (FileInputStream input = cache.openRead(); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[8192]; int n;
            while ((n = input.read(buffer)) != -1) out.write(buffer, 0, n);
            return new JSONObject(out.toString("UTF-8")).getJSONObject("parse");
        }
    }
    private void display(String page) {
        remember(); chapter = page; loaded = false;
        final int id = ++request;
        if ((quest == 0 && OOT_INDEX.equals(page)) || (quest == 1 && MQ_INDEX.equals(page))) {
            Element body = new Element("div");
            body.appendElement("h1").text(quest == 0 ? "Ocarina of Time walkthrough" : "Master Quest walkthrough");
            body.appendElement("small").text(quest == 0 ? "Story walkthrough from StrategyWiki" : "Dungeon guides from StrategyWiki");
            Element chapters = body.appendElement("ol");
            for (String name : (quest == 0 ? OOT_CHAPTERS : MQ_CHAPTERS)) {
                String path = "/wiki/" + (book + "/" + name).replace(' ', '_');
                chapters.appendElement("li").appendElement("a").attr("href", HOST + path).text(name);
            }
            loaded = true;
            show(body.html());
            return;
        }
        if (quest == MISSING_LINK) {
            try (InputStream input = getResources().openRawResource(R.raw.missing_link_walkthrough)) {
                Document guide = Jsoup.parse(input, "UTF-8", NMQ_ORIGIN);
                guide.selectFirst("h1").after(GUIDE_NOTICE);
                loaded = true;
                show(guide.body().html());
            } catch (IOException error) {
                show("<p>The Missing Link walkthrough could not be read.</p>");
            }
            return;
        }
        if (quest == 2) {
            displayNewMasterQuest(page);
            return;
        }
        show("<p>Loading StrategyWiki…</p>");
        network.execute(() -> {
            try {
                JSONObject parsed = fetchChapter(page);
                String canonical = parsed.getString("title");
                Document doc = Jsoup.parseBodyFragment(parsed.getJSONObject("text").getString("*"), HOST);
                doc.select("script,style,img,figure,.thumb,.mw-editsection,.noprint,.navbox,.nomobile,.toc,.metadata,.t_tag,.header_box,.printfooter,.mw-editsection-like").remove();
                Safelist allowed = new Safelist().addTags("p","div","span","br","b","strong","i","em","h2","h3","h4","ol","ul","li","dl","dt","dd","table","tr","td","th","tbody","a").addAttributes("a","href").addProtocols("a","href","https");
                String title = new Element("h1").text(canonical.substring(canonical.lastIndexOf('/')+1)).outerHtml();
                String credit = "<small><a href='" + HOST + "/w/index.php?title=" + Uri.encode(canonical)
                    + "'>StrategyWiki contributors</a> · <a href='https://creativecommons.org/licenses/by-sa/4.0/'>CC BY-SA 4.0</a> · Text adapted for Unbound</small>";
                String body = title + credit + Jsoup.clean(doc.body().html(), HOST, allowed);
                main.post(() -> { if (request == id) { loaded = true; show(body); } });
            } catch (Exception failure) {
                main.post(() -> { if (request == id) show("<p>This chapter could not be loaded. Check your connection or open Contents.</p>"); });
            }
        });
    }
}
