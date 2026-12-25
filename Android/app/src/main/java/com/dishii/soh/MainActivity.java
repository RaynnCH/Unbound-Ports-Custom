
package com.dishii.soh;
import org.libsdl.app.SDLActivity;

import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;

import android.provider.Settings;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.FileOutputStream;
import java.io.FileInputStream;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

import android.Manifest;
import android.content.pm.PackageManager;
import androidx.core.app.ActivityCompat;
import androidx.core.content.ContextCompat;
import android.os.Build;
import android.view.WindowManager;
import android.widget.Toast;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import android.util.Log;

import android.view.KeyEvent;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.graphics.Rect;
import android.graphics.Color;
import android.view.LayoutInflater;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewTreeObserver;
import android.widget.ImageView;
import java.util.Arrays;

import java.util.concurrent.Executors;
import android.app.AlertDialog;

import android.view.InputDevice;
import android.os.Vibrator;
import android.os.VibrationEffect;

//This class is the main SDLActivity and just sets up a bunch of default files
public class MainActivity extends SDLActivity{
    private DualScreen dualScreen;
    private boolean dualScreenOverlayHidden;
    void setDualScreenOverlayHidden(boolean hidden) {
        if (dualScreenOverlayHidden == hidden) return;
        dualScreenOverlayHidden = hidden;
        applyTouchControlsVisibility();
    }
    native void dualScreenFloor(int slot);
    native void dualScreenPage(int page);
    native void dualScreenRotate(int delta);
    native void dualScreenGear(int cell, int scene);
    native int[] dualScreenState();
    native String[] dualScreenLabels();
    native boolean dualScreenPixels(int[] pixels);
    native void dualScreenSurface(boolean ready);
    native void dualScreenFocus(boolean focused, boolean controller);
    native void dualScreenAssign(int slot, int button, int scene);
    private ControllerMotion controllerMotion;

    // Called by the native gyro mapping for the controller assigned to its port.
    public float[] getControllerGyro(String name) {
        return controllerMotion == null ? null : controllerMotion.read(name);
    }
    public boolean hasControllerGyro(String name) {
        return controllerMotion != null && controllerMotion.has(name);
    }

    SharedPreferences preferences;
    private final SetupGate activitySetupGate = new SetupGate();
    private static volatile SetupGate setupGate = new SetupGate();
    private SetupDiagnostics setupDiagnostics;
    private volatile boolean mIsAiming = false;
    private static final int COPY_BUFFER_SIZE = 65536;
    private static final int RUMBLE_MAX_DURATION_MS = 5000;
    private static final String DATA_FOLDER_NAME = !BuildConfig.DATA_FOLDER_NAME.isEmpty()
            ? BuildConfig.DATA_FOLDER_NAME : "Unbound";
    private static String currentDataRootPath = "/storage/emulated/0/" + DATA_FOLDER_NAME;
    private static final String PREF_DATA_ROOT_PATH = "dataRootPath";
    private static final String PREF_LEGACY_DATA_MIGRATION_COMPLETE = "legacyDataMigrationComplete";
    private static final String PREF_UNBOUNDR_MIGRATION_ASKED = "unboundrMigrationAsked";
    private static final String PREF_TOUCH_CONTROLS_DISABLED = "touchControlsDisabled";
    // Legacy key name: true means the touch controls are hidden, not visible.
    private static final String PREF_TOUCH_CONTROLS_HIDDEN = "controlsVisible";
    private static final String PREF_TOUCH_FACE_BUTTON_LAYOUT = "touchFaceButtonLayout";
    private static final String PREF_TOUCH_LEFT_STICK_FLOATING = "touchLeftStickFloating";
    private static final int TOUCH_FACE_BUTTON_LAYOUT_ABXY = 0;
    private static final int TOUCH_FACE_BUTTON_LAYOUT_BAYX = 1;
    private static final int TOUCH_FACE_BUTTON_LAYOUT_GAMECUBE = 2;
    private static final String SUPPORT_FILES_VERSION_MARKER = ".android_support_files_version";
    // Bump only for support archive/layout changes. Extractor YAML is content-versioned separately.
    private static final String SUPPORT_FILES_VERSION = "unbound-0.13.12-android-support-3";
    private AlertDialog dataRootMigrationDialog;
    private AlertDialog setupProgressDialog;
    private boolean awaitingStorageSettings;
    private volatile boolean startupComplete;

    private static native boolean nativeModStoreDownloadProgress(long received, long total);

    // Called synchronously by the native store worker, never the UI thread.
    public String downloadModStoreFile(String url, String destination, long maxBytes) {
        return ModStoreHttp.download(url, destination, maxBytes,
                (received, total) -> nativeModStoreDownloadProgress(received, total));
    }

    public void cancelModStoreDownload() {
        ModStoreHttp.cancel();
    }

    private MissingLinkHd.Plan missingLinkHdPlan;
    private MissingLinkHd.Plan getMissingLinkHdPlan() throws IOException {
        if (missingLinkHdPlan == null) missingLinkHdPlan = new MissingLinkHd.Plan(
                MissingLinkHd.read(getAssets().open(MissingLinkHd.ASSET)));
        return missingLinkHdPlan;
    }

    public void showMissingLinkHdDownload() {
        runOnUiThread(() -> {
            try { MissingLinkHdDialog.show(this, getTargetRootFolder(), getMissingLinkHdPlan()); }
            catch (IOException e) {
                new AlertDialog.Builder(this).setTitle("Missing Link HD textures")
                    .setMessage("Couldn’t open the texture download: " + e.getMessage()).setPositiveButton("OK", null).show();
            }
        });
    }

    // Called on archive discovery. A partial or damaged download is never mounted.
    public String getMissingLinkHdPack() {
        try { return MissingLinkHd.installed(getTargetRootFolder(), getMissingLinkHdPlan()); }
        catch (IOException e) { Log.e("MissingLinkHd", "Cannot read texture recipe", e); return ""; }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        setupGate = activitySetupGate;
        super.onCreate(savedInstanceState);
        recordPreviousExit();

        Log.i("SoH", "onCreate start");
        // These staging copies are owned by the file-picker bridge; user assets
        // and saves stay in the selected data directory.
        File pickedCache = new File(getCacheDir(), "mod-file-picker");
        File[] oldPickedFiles = pickedCache.listFiles();
        if (!pickerCachePrepared && oldPickedFiles != null) {
            for (File staged : oldPickedFiles) {
                if (staged.isFile()) staged.delete();
            }
        }

        pickerCachePrepared = true;
        File[] oldStoreDocuments = getFilesDir().listFiles();
        if (oldStoreDocuments != null) {
            for (File staged : oldStoreDocuments) {
                if (staged.isFile() && staged.getName().startsWith("neistore-document-") &&
                        staged.getName().endsWith(".tmp")) staged.delete();
            }
        }

        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        // Apply Android's immersive window style while support files are prepared,
        // before the native renderer creates its fullscreen window.
        setWindowStyle(true);

        preferences = getSharedPreferences("com.dishii.soh.prefs", Context.MODE_PRIVATE);
        updateCurrentDataRootPath();

        Log.i("SoH", "hasStoragePermission=" + hasStoragePermission());

        // Check if storage permissions are granted
        if (hasStoragePermission()) {
            beginSetupOrChooseDataRoot();
        } else {
            // Launch Settings after the first resume, so it cannot be mistaken for the return.
            getWindow().getDecorView().post(this::requestStoragePermission);
        }

        setupControllerOverlay();
        attachController();

        dualScreen = new DualScreen(this);

        Log.i("SoH", "onCreate complete");
    }

    public static boolean waitForSetupFromNative() {
        return setupGate.awaitReady();
    }

    public static String getDataRootPathFromNative() {
        return currentDataRootPath;
    }

    private void doVersionCheck() {
        int currentVersion = BuildConfig.VERSION_CODE;
        int storedVersion = preferences.getInt("appVersion", 1);

        if (currentVersion > storedVersion) {
            preferences.edit().putInt("appVersion", currentVersion).apply();
        }
    }

    private void refreshBundledSupportFiles() throws IOException {
        File targetRootFolder = getTargetRootFolder();

        // These files come from the APK. ROM archives are user-generated and
        // are retained across support updates; native version checks request
        // re-extraction only when their format is actually incompatible.
        deleteRequiredFile(new File(targetRootFolder, "soh.otr"));
        deleteRequiredFile(new File(targetRootFolder, "soh.o2r"));
        deleteRequiredFile(getSupportFilesMarkerFile(targetRootFolder));
    }

    private File getSupportFilesMarkerFile(File targetRootFolder) {
        return new File(targetRootFolder, SUPPORT_FILES_VERSION_MARKER);
    }

    private boolean isSupportFilesMarkerCurrent() {
        File markerFile = getSupportFilesMarkerFile(getTargetRootFolder());
        if (!markerFile.exists()) {
            return false;
        }

        try (InputStream in = new FileInputStream(markerFile)) {
            byte[] buffer = new byte[(int) markerFile.length()];
            int read = in.read(buffer);
            if (read <= 0) {
                return false;
            }
            String markerVersion = new String(buffer, 0, read).trim();
            return markerVersion.equals(SUPPORT_FILES_VERSION);
        } catch (IOException e) {
            Log.w("setupFiles", "Unable to read support files marker", e);
            return false;
        }
    }

    private void writeSupportFilesMarker(File targetRootFolder) throws IOException {
        File markerFile = getSupportFilesMarkerFile(targetRootFolder);
        try (OutputStream out = new FileOutputStream(markerFile)) {
            out.write(SUPPORT_FILES_VERSION.getBytes());
        }
    }

    private void deleteIfExists(File file) {
        if (file.exists()) {
            if (file.delete()) {
                Log.i("deleteAssets", "Deleted file: " + file.getAbsolutePath());
            } else {
                Log.w("deleteAssets", "Failed to delete file: " + file.getAbsolutePath());
            }
        } else {
            Log.i("deleteAssets", "File not found (skipped): " + file.getAbsolutePath());
        }
    }

    private void deleteRecursiveIfExists(File dir) throws IOException {
        if (dir.exists()) {
            deleteRecursive(dir);
            Log.i("deleteAssets", "Deleted directory: " + dir.getAbsolutePath());
        } else {
            Log.i("deleteAssets", "Directory not found (skipped): " + dir.getAbsolutePath());
        }
    }

    private void deleteRecursive(File fileOrDirectory) throws IOException {
        if (fileOrDirectory.isDirectory()) {
            File[] children = fileOrDirectory.listFiles();
            if (children == null) {
                throw new IOException("Unable to list bundled asset directory: " + fileOrDirectory);
            }
            for (File child : children) {
                deleteRecursive(child);
            }
        }
        deleteRequiredFile(fileOrDirectory);
    }

    private void deleteRequiredFile(File file) throws IOException {
        if (file.exists() && !file.delete()) {
            throw new IOException("Unable to refresh bundled support file: " + file);
        }
    }

    private File getTargetRootFolder() {
        String configuredPath = preferences.getString(PREF_DATA_ROOT_PATH, null);
        if (configuredPath == null || configuredPath.isEmpty()) {
            return getDefaultDataRootFolder();
        }

        return new File(configuredPath);
    }

    /**
     * Records why the previous process ended (Android 11+) into last-exit.txt in the data folder, or in the app's own
     * external files folder when the data folder is not writable yet. A native crash trace is added as readable text
     * (frames, signal) and, raw, as last-exit-trace.bin. It only reads system history, installs no crash handler and
     * runs on a background thread so it cannot delay or affect start-up.
     */
    private void recordPreviousExit() {
        if (Build.VERSION.SDK_INT < 30) {
            return;
        }
        final File primary = getDefaultDataRootFolder();
        final File fallback = getExternalFilesDir(null);
        new Thread(() -> {
            try {
                android.app.ActivityManager am = (android.app.ActivityManager) getSystemService(ACTIVITY_SERVICE);
                java.util.List<android.app.ApplicationExitInfo> exits = am.getHistoricalProcessExitReasons(null, 0, 5);
                if (exits == null || exits.isEmpty()) {
                    return;
                }
                File dir = (primary.isDirectory() && primary.canWrite()) ? primary : fallback;
                if (dir == null) {
                    return;
                }
                StringBuilder report = new StringBuilder();
                boolean savedRaw = false;
                for (android.app.ApplicationExitInfo info : exits) {
                    report.append(new java.util.Date(info.getTimestamp())).append(" reason=").append(info.getReason())
                            .append(" status=").append(info.getStatus()).append(" importance=")
                            .append(info.getImportance()).append(" desc=").append(info.getDescription()).append("\n");
                    int reason = info.getReason();
                    if (reason == android.app.ApplicationExitInfo.REASON_CRASH_NATIVE ||
                        reason == android.app.ApplicationExitInfo.REASON_ANR) {
                        try (InputStream trace = info.getTraceInputStream()) {
                            if (trace != null) {
                                java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
                                byte[] buffer = new byte[8192];
                                int length;
                                while ((length = trace.read(buffer)) > 0 && bytes.size() < 262144) {
                                    bytes.write(buffer, 0, length);
                                }
                                byte[] data = bytes.toByteArray();
                                if (!savedRaw && reason == android.app.ApplicationExitInfo.REASON_CRASH_NATIVE) {
                                    try (FileOutputStream raw = new FileOutputStream(new File(dir, "last-exit-trace.bin"))) {
                                        raw.write(data);
                                    }
                                    savedRaw = true;
                                }
                                // Readable parts of the trace (signal line, frames with library names and symbols)
                                StringBuilder run = new StringBuilder();
                                int lines = 0;
                                for (byte b : data) {
                                    if (b >= 32 && b < 127) {
                                        run.append((char) b);
                                    } else {
                                        if (run.length() >= 6 && lines < 200) {
                                            report.append("  ").append(run).append("\n");
                                            lines++;
                                        }
                                        run.setLength(0);
                                    }
                                }
                            }
                        } catch (Throwable ignored) { }
                    }
                    report.append("\n");
                }
                try (FileOutputStream out = new FileOutputStream(new File(dir, "last-exit.txt"))) {
                    out.write(report.toString().getBytes("UTF-8"));
                }
            } catch (Throwable ignored) { }
        }, "SoH-last-exit").start();
    }

    private File getDefaultDataRootFolder() {
        return new File(Environment.getExternalStorageDirectory(), DATA_FOLDER_NAME);
    }

    private void updateCurrentDataRootPath() {
        currentDataRootPath = getTargetRootFolder().getAbsolutePath();
        Log.i("setupFiles", "Current data root: " + currentDataRootPath);
    }

    private void beginSetupOrChooseDataRoot() {
        if (!preferences.contains(PREF_DATA_ROOT_PATH)) {
            File legacy = new File(Environment.getExternalStorageDirectory(), "Unbound-Preview");
            File initial = BuildConfig.DATA_FOLDER_NAME.isEmpty() && legacy.isDirectory()
                    ? legacy : getDefaultDataRootFolder();
            preferences.edit().putString(PREF_DATA_ROOT_PATH, initial.getAbsolutePath()).commit();
        }
        if (BuildConfig.DATA_FOLDER_NAME.isEmpty()) {
            File previous = getTargetRootFolder();
            try {
                File migrated = UnboundDataRootMigration.migrate(previous);
                if (!migrated.equals(previous) && !preferences.edit()
                        .putString(PREF_DATA_ROOT_PATH, migrated.getAbsolutePath()).commit()) {
                    throw new IOException("Could not save the new data-folder location");
                }
                if ("Unbound-Preview".equals(migrated.getName()) &&
                        new File(migrated.getParentFile(), "Unbound").exists()) {
                    Toast.makeText(this, "An Unbound folder already exists. Your current data folder was kept to protect both sets of files.", Toast.LENGTH_LONG).show();
                }
            } catch (IOException e) {
                Log.e("setupFiles", "Could not finish the data-folder rename", e);
                showSetupFailure("Could not finish renaming the data folder. Your files are preserved; reopen Unboundr to retry.");
                return;
            }
        }
        if (maybeAskUnboundrMigration()) {
            return;
        }
        beginSetupIfStorageReady();
    }

    // Unboundr: ask once before copying an existing upstream /sdcard/Unbound
    // folder into /sdcard/Unboundr. Copy only, never move, never overwrite.
    private boolean maybeAskUnboundrMigration() {
        if (!"Unboundr".equals(DATA_FOLDER_NAME) ||
                preferences.getBoolean(PREF_UNBOUNDR_MIGRATION_ASKED, false)) {
            return false;
        }
        File source = new File(Environment.getExternalStorageDirectory(), "Unbound");
        File target = getTargetRootFolder();
        cleanupStaleUnboundrMigrationStaging(target);
        if (!source.isDirectory() || isDirectoryEmpty(source) || !isEffectivelyEmptyDirectory(target)) {
            return false;
        }
        runOnUiThread(() -> new AlertDialog.Builder(this)
                .setTitle("Copy existing Unbound data?")
                .setMessage("An existing /sdcard/Unbound folder was found. Copy its saves, mods, "
                        + "and settings to " + target.getAbsolutePath() + "? The original folder is left unchanged.")
                .setCancelable(false)
                .setPositiveButton("Copy", (dialog, which) -> copyUnboundrMigration(source, target))
                .setNegativeButton("Start fresh", (dialog, which) -> {
                    preferences.edit().putBoolean(PREF_UNBOUNDR_MIGRATION_ASKED, true).apply();
                    beginSetupIfStorageReady();
                })
                .show());
        return true;
    }

    private void cleanupStaleUnboundrMigrationStaging(File target) {
        File parent = target.getParentFile();
        File[] siblings = parent == null ? null : parent.listFiles();
        if (siblings == null) return;
        String prefix = target.getName() + ".migrating-";
        for (File sibling : siblings) {
            if (sibling.isDirectory() && sibling.getName().startsWith(prefix)) {
                try { deleteRecursiveIfExists(sibling); }
                catch (IOException e) { Log.w("setupFiles", "Could not remove stale migration staging", e); }
            }
        }
    }

    private boolean isEffectivelyEmptyDirectory(File directory) {
        File[] files = directory.listFiles();
        if (files == null || files.length == 0) return true;
        for (File file : files) {
            if (file.isDirectory() && isEffectivelyEmptyDirectory(file)) continue;
            if (file.isFile() && (".write_test".equals(file.getName()) ||
                    "setup-diagnostics.log".equals(file.getName()))) continue;
            return false;
        }
        return true;
    }

    private long directorySize(File directory) {
        File[] files = directory.listFiles();
        if (files == null) return 0;
        long total = 0;
        for (File file : files) {
            total += file.isDirectory() ? directorySize(file) : file.length();
            if (total < 0) return Long.MAX_VALUE;
        }
        return total;
    }

    private void copyUnboundrMigration(File source, File target) {
        showDataRootMigrationDialog();
        Executors.newSingleThreadExecutor().execute(() -> {
            File staging = new File(target.getParentFile(),
                    target.getName() + ".migrating-" + System.currentTimeMillis());
            try {
                long needed = directorySize(source);
                File parent = target.getParentFile();
                long usable = parent == null ? 0 : parent.getUsableSpace();
                if (usable > 0 && needed > usable) {
                    throw new IOException("Not enough free space for Unboundr migration");
                }
                if (!staging.mkdirs()) {
                    throw new IOException("Could not create migration staging folder");
                }
                AssetCopyUtil.copyDirectoryContentsNoOverwrite(source, staging);
                if (target.exists()) {
                    if (!isEffectivelyEmptyDirectory(target)) {
                        throw new IOException("Unboundr folder is no longer empty");
                    }
                    deleteRecursiveIfExists(target);
                }
                if (!staging.renameTo(target)) {
                    throw new IOException("Could not finish moving copied data into Unboundr");
                }
                preferences.edit().putBoolean(PREF_UNBOUNDR_MIGRATION_ASKED, true).apply();
                dismissDataRootMigrationDialog();
                runOnUiThread(this::beginSetupIfStorageReady);
            } catch (IOException e) {
                Log.e("setupFiles", "Unboundr migration copy failed", e);
                try { deleteRecursiveIfExists(staging); } catch (IOException ignored) {}
                dismissDataRootMigrationDialog();
                runOnUiThread(() -> new AlertDialog.Builder(this)
                        .setTitle("Copy failed")
                        .setMessage("Copying from /sdcard/Unbound did not finish. Your original "
                                + "folder is unchanged. Check free space, then reopen Unboundr to retry, "
                                + "or start fresh now.")
                        .setCancelable(false)
                        .setPositiveButton("Start fresh", (dialog, which) -> {
                            preferences.edit().putBoolean(PREF_UNBOUNDR_MIGRATION_ASKED, true).apply();
                            beginSetupIfStorageReady();
                        })
                        .setNegativeButton("Close", (dialog, which) -> finish())
                        .show());
            }
        });
    }

    private static class DataRootOption {
        final String label;
        final File folder;

        DataRootOption(String label, File folder) {
            this.label = label;
            this.folder = folder;
        }
    }

    private List<DataRootOption> getDataRootOptions() {
        Map<String, DataRootOption> options = new LinkedHashMap<>();
        File defaultFolder = getDefaultDataRootFolder();
        options.put(defaultFolder.getAbsolutePath(),
                new DataRootOption("Internal storage: " + defaultFolder.getAbsolutePath(), defaultFolder));

        File[] externalDirs = getExternalFilesDirs(null);
        if (externalDirs != null) {
            for (File externalDir : externalDirs) {
                if (externalDir == null || !Environment.isExternalStorageRemovable(externalDir)) {
                    continue;
                }

                File volumeRoot = getVolumeRootFromExternalFilesDir(externalDir);
                if (volumeRoot == null) {
                    continue;
                }

                File sdFolder = new File(volumeRoot, DATA_FOLDER_NAME);
                options.put(sdFolder.getAbsolutePath(),
                        new DataRootOption("SD card: " + sdFolder.getAbsolutePath(), sdFolder));
            }
        }

        return new ArrayList<>(options.values());
    }

    private File getVolumeRootFromExternalFilesDir(File externalDir) {
        String path = externalDir.getAbsolutePath();
        String suffix = "/Android/data/" + getPackageName() + "/files";
        int suffixIndex = path.indexOf(suffix);
        if (suffixIndex > 0) {
            return new File(path.substring(0, suffixIndex));
        }

        File parent = externalDir;
        for (int i = 0; i < 4 && parent != null; i++) {
            parent = parent.getParentFile();
        }
        return parent;
    }

    private void showDataRootChooser(boolean restartRequired) {
        List<DataRootOption> options = getDataRootOptions();

        if (options.size() < 2) {
            runOnUiThread(() -> new AlertDialog.Builder(this)
                    .setTitle("Change Data Folder")
                    .setMessage("No alternate writable data folder was found. Insert or mount an SD card and try again.")
                    .setPositiveButton("OK", null)
                    .setCancelable(true)
                    .show());
            return;
        }

        runOnUiThread(() -> {
            LinearLayout layout = new LinearLayout(this);
            layout.setOrientation(LinearLayout.VERTICAL);
            int padding = (int) (20 * getResources().getDisplayMetrics().density);
            layout.setPadding(padding, padding, padding, padding);

            TextView message = new TextView(this);
            message.setText("Choose where Unboundr stores saves, mods, settings, and support files.");
            message.setTextColor(Color.BLACK);
            layout.addView(message);

            AlertDialog dialog = new AlertDialog.Builder(this)
                    .setTitle("Change Data Folder")
                    .setView(layout)
                    .setNegativeButton("Cancel", null)
                    .setCancelable(true)
                    .create();

            for (DataRootOption option : options) {
                Button optionButton = new Button(this);
                optionButton.setAllCaps(false);
                optionButton.setText(option.label);
                optionButton.setTextColor(Color.BLACK);
                optionButton.setOnClickListener((view) -> {
                    dialog.dismiss();
                    Executors.newSingleThreadExecutor()
                            .execute(() -> applyDataRootSelection(option.folder, restartRequired));
                });
                layout.addView(optionButton);
            }

            dialog.show();
        });
    }

    private void applyDataRootSelection(File targetRootFolder, boolean restartRequired) {
        File previousRoot = getTargetRootFolder();
        Log.i("setupFiles", "Changing data root from " + previousRoot.getAbsolutePath() +
                " to " + targetRootFolder.getAbsolutePath());
        preferences.edit().putString(PREF_DATA_ROOT_PATH, targetRootFolder.getAbsolutePath()).apply();
        updateCurrentDataRootPath();

        if (!ensureTargetRootFolderReady(targetRootFolder)) {
            preferences.edit().putString(PREF_DATA_ROOT_PATH, previousRoot.getAbsolutePath()).apply();
            updateCurrentDataRootPath();
            showSetupFailure("The selected data folder is not writable.");
            return;
        }

        boolean willMigrateData = shouldMigrateExistingRoot(previousRoot, targetRootFolder) ||
                shouldMigrateExistingRoot(getDefaultDataRootFolder(), targetRootFolder);
        if (willMigrateData) {
            showDataRootMigrationDialog();
        }
        migrateExistingRootIfNeeded(previousRoot, targetRootFolder);
        migrateExistingRootIfNeeded(getDefaultDataRootFolder(), targetRootFolder);
        if (willMigrateData) {
            dismissDataRootMigrationDialog();
        }

        if (restartRequired) {
            runOnUiThread(() -> new AlertDialog.Builder(this)
                    .setTitle("Restart Required")
                    .setMessage("Unbound will use the new data folder after restarting. Existing data was copied when needed; the old folder was left in place.")
                    .setCancelable(false)
                    .setPositiveButton("Close App", (dialog, which) -> finish())
                    .show());
            return;
        }

        beginSetupIfStorageReady();
    }

    private void showDataRootMigrationDialog() {
        runOnUiThread(() -> {
            if (dataRootMigrationDialog != null && dataRootMigrationDialog.isShowing()) {
                return;
            }

            LinearLayout layout = new LinearLayout(this);
            layout.setOrientation(LinearLayout.VERTICAL);
            int padding = (int) (20 * getResources().getDisplayMetrics().density);
            layout.setPadding(padding, padding, padding, padding);

            ProgressBar progressBar = new ProgressBar(this);
            progressBar.setIndeterminate(true);
            layout.addView(progressBar);

            TextView message = new TextView(this);
            message.setText("Copying saves, mods, settings, and support files. This may take a few minutes.");
            message.setTextColor(Color.BLACK);
            layout.addView(message);

            dataRootMigrationDialog = new AlertDialog.Builder(this)
                    .setTitle("Moving Data Folder")
                    .setView(layout)
                    .setCancelable(false)
                    .create();
            dataRootMigrationDialog.show();
        });
    }

    private void dismissDataRootMigrationDialog() {
        runOnUiThread(() -> {
            if (dataRootMigrationDialog != null && dataRootMigrationDialog.isShowing()) {
                dataRootMigrationDialog.dismiss();
            }
            dataRootMigrationDialog = null;
        });
    }

    private void showSetupProgressDialog(String title, String text) {
        runOnUiThread(() -> {
            if (setupProgressDialog != null && setupProgressDialog.isShowing()) {
                return;
            }

            LinearLayout layout = new LinearLayout(this);
            layout.setOrientation(LinearLayout.VERTICAL);
            int padding = (int) (20 * getResources().getDisplayMetrics().density);
            layout.setPadding(padding, padding, padding, padding);

            ProgressBar progressBar = new ProgressBar(this);
            progressBar.setIndeterminate(true);
            layout.addView(progressBar);

            TextView message = new TextView(this);
            message.setText(text);
            message.setTextColor(Color.BLACK);
            layout.addView(message);

            setupProgressDialog = new AlertDialog.Builder(this)
                    .setTitle(title)
                    .setView(layout)
                    .setCancelable(false)
                    .create();
            setupProgressDialog.show();
        });
    }

    private void dismissSetupProgressDialog() {
        runOnUiThread(() -> {
            if (setupProgressDialog != null && setupProgressDialog.isShowing()) {
                setupProgressDialog.dismiss();
            }
            setupProgressDialog = null;
        });
    }

    private void migrateExistingRootIfNeeded(File sourceRoot, File targetRoot) {
        if (!shouldMigrateExistingRoot(sourceRoot, targetRoot)) {
            return;
        }

        try {
            Log.i("setupFiles", "Copying existing data from " + sourceRoot.getAbsolutePath() +
                    " to " + targetRoot.getAbsolutePath());
            AssetCopyUtil.copyDirectoryContentsNoOverwrite(sourceRoot, targetRoot);
            Log.i("setupFiles", "Copied existing data from: " + sourceRoot.getAbsolutePath());
        } catch (IOException e) {
            Log.e("setupFiles", "Failed to copy existing data from: " + sourceRoot.getAbsolutePath(), e);
            runOnUiThread(() -> Toast.makeText(this, "Could not copy existing data", Toast.LENGTH_LONG).show());
        }
    }

    private boolean shouldMigrateExistingRoot(File sourceRoot, File targetRoot) {
        return sourceRoot != null && targetRoot != null &&
                !sourceRoot.getAbsolutePath().equals(targetRoot.getAbsolutePath()) &&
                sourceRoot.isDirectory() && isDirectoryEmpty(targetRoot);
    }

    private boolean isDirectoryEmpty(File directory) {
        File[] files = directory.listFiles();
        return files == null || files.length == 0;
    }



    // Check if storage permission is granted
    private boolean hasStoragePermission() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            // Android 11 and above
            return Environment.isExternalStorageManager();
        } else {
            // Android 10 and below
            return ContextCompat.checkSelfPermission(this, Manifest.permission.READ_EXTERNAL_STORAGE)
                    == PackageManager.PERMISSION_GRANTED &&
                    ContextCompat.checkSelfPermission(this, Manifest.permission.WRITE_EXTERNAL_STORAGE)
                            == PackageManager.PERMISSION_GRANTED;
        }
    }

    private static final int MIC_PERMISSION_REQUEST_CODE = 2297;

    // Called from native code (MicOcarina) when the microphone ocarina is turned on.
    public boolean hasMicPermission() {
        return Build.VERSION.SDK_INT < Build.VERSION_CODES.M
                || ActivityCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO)
                        == PackageManager.PERMISSION_GRANTED;
    }

    // Permission is asked at most once per session: a denial must never turn
    // into a dialog every second while the ocarina is out.
    private boolean micPermissionRequested = false;
    private boolean micPermissionDenied = false;

    public boolean micPermissionDenied() {
        return micPermissionDenied && !hasMicPermission();
    }

    public void requestMicPermission() {
        runOnUiThread(() -> {
            if (!hasMicPermission() && !micPermissionRequested) {
                micPermissionRequested = true;
                ActivityCompat.requestPermissions(this, new String[]{ Manifest.permission.RECORD_AUDIO },
                        MIC_PERMISSION_REQUEST_CODE);
            }
        });
    }

    private static final int STORAGE_PERMISSION_REQUEST_CODE = 2296;
    private static final int FILE_PICKER_REQUEST_CODE = 0;
    private static final int MOD_FILE_PICKER_REQUEST_CODE = 2301;
    private static boolean pickerCachePrepared;

    private void requestStoragePermission() {
        if (isFinishing() || isDestroyed() || awaitingStorageSettings) return;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            // Android 11+ → MANAGE_EXTERNAL_STORAGE
            if (!Environment.isExternalStorageManager()) {
                Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                intent.setData(Uri.parse("package:" + getPackageName()));
                // A singleInstance activity can receive RESULT_CANCELED immediately.
                // Settings does not return a useful result; check access on resume instead.
                awaitingStorageSettings = true;
                try {
                    startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                } catch (android.content.ActivityNotFoundException | SecurityException unavailable) {
                    try {
                        startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)
                                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                    } catch (android.content.ActivityNotFoundException | SecurityException failure) {
                        awaitingStorageSettings = false;
                        showStorageAccessFailure();
                    }
                }
            } else {
                beginSetupOrChooseDataRoot();
            }
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            // Android 6–10 → request READ/WRITE at runtime
            ActivityCompat.requestPermissions(this,
                    new String[]{
                            Manifest.permission.READ_EXTERNAL_STORAGE,
                            Manifest.permission.WRITE_EXTERNAL_STORAGE
                    },
                    STORAGE_PERMISSION_REQUEST_CODE);
        } else {
            // Below Android 6 → permissions granted at install time
            beginSetupOrChooseDataRoot();
        }
    }

    private void beginSetupIfStorageReady() {
        updateCurrentDataRootPath();
        File targetRootFolder = getTargetRootFolder();
        Log.i("setupFiles", "Beginning setup for data root: " + targetRootFolder.getAbsolutePath());
        if (!ensureTargetRootFolderReady(targetRootFolder)) {
            showStorageAccessFailure();
            return;
        }

        doVersionCheck();
        checkAndSetupFiles();
    }

    private boolean ensureTargetRootFolderReady(File targetRootFolder) {
        if (!isExternalStorageWritable() || !hasStoragePermission()) {
            return false;
        }

        if (!targetRootFolder.exists() && !targetRootFolder.mkdirs()) {
            Log.e("setupFiles", "Failed to create root folder: " + targetRootFolder.getAbsolutePath());
            return false;
        }

        if (!targetRootFolder.isDirectory() || !targetRootFolder.canWrite()) {
            Log.e("setupFiles", "Root folder is not writable: " + targetRootFolder.getAbsolutePath());
            return false;
        }

        File probeFile = new File(targetRootFolder, ".write_test");
        try (OutputStream out = new FileOutputStream(probeFile)) {
            out.write(0);
        } catch (IOException e) {
            Log.e("setupFiles", "Write probe failed for: " + targetRootFolder.getAbsolutePath(), e);
            return false;
        }

        if (probeFile.exists() && !probeFile.delete()) {
            Log.w("setupFiles", "Failed to delete write probe: " + probeFile.getAbsolutePath());
        }

        return true;
    }

    private BundledMlAssets.Manifest getBundledMlManifest() {
        try {
            return new BundledMlAssets.Manifest(getAssets().open(BundledMlAssets.MANIFEST));
        } catch (IOException e) {
            Log.e("setupFiles", "Missing or invalid bundled ML support", e);
            return null;
        }
    }

    public void checkAndSetupFiles() {
        File targetRootFolder = getTargetRootFolder();
        setupDiagnostics = new SetupDiagnostics(targetRootFolder, getFilesDir());
        setupDiagnostics.add("App: " + BuildConfig.VERSION_NAME + " (" + BuildConfig.VERSION_CODE + ")");
        setupDiagnostics.add("Android: " + Build.VERSION.RELEASE + " / API " + Build.VERSION.SDK_INT);
        setupDiagnostics.add("Device: " + Build.MANUFACTURER + " " + Build.MODEL);
        setupDiagnostics.add("Storage: " + (targetRootFolder.getAbsolutePath().startsWith(
                Environment.getExternalStorageDirectory().getAbsolutePath()) ? "internal/shared" : "other volume"));
        setupDiagnostics.add("Available bytes: " + targetRootFolder.getUsableSpace());
        long setupStarted = android.os.SystemClock.elapsedRealtime();
        File sohOtrFile = new File(targetRootFolder, "soh.o2r");

        BundledMlAssets.Manifest mlManifest = getBundledMlManifest();
        if (mlManifest == null) {
            showSetupFailure("Bundled game support is missing. Please install a complete Unboundr build.");
            return;
        }
        boolean isMissingSohOtr = !sohOtrFile.isFile() || sohOtrFile.length() == 0;

        if ((BuildConfig.DEBUG && getIntent().getBooleanExtra("soh_setup_failure", false)) ||
                !targetRootFolder.exists() || isMissingSohOtr || !isSupportFilesMarkerCurrent()
                || !BundledMlAssets.isCurrent(targetRootFolder, mlManifest)) {
            showSetupProgressDialog("Preparing Data Folder",
                    "Copying required support files. Please keep Unboundr open; SD cards may take a few minutes.");
            Executors.newSingleThreadExecutor().execute(() -> setupFilesInBackground(targetRootFolder, setupStarted));
        } else {
            logSetupTime("Data folder ready (existing)", setupStarted);
            activitySetupGate.succeed();
        }
    }

    private String getBundledExtractorVersion() {
        try (InputStream input = getAssets().open("extractor.version")) {
            byte[] bytes = new byte[128];
            int count = input.read(bytes);
            String revision = count > 0 ? new String(bytes, 0, count, java.nio.charset.StandardCharsets.UTF_8).trim() : "";
            return revision.matches("[0-9a-f]{64}") ? revision : null;
        } catch (IOException e) {
            Log.e("setupFiles", "Missing bundled extractor revision", e);
            return null;
        }
    }

    private void logSetupTime(String stage, long started) {
        recordSetupDuration(stage, android.os.SystemClock.elapsedRealtime() - started);
    }

    public synchronized void recordSetupDuration(String stage, long milliseconds) {
        String line = stage + ": " + milliseconds + " ms";
        Log.i("UnboundSetup", line);
        if (setupDiagnostics != null) {
            setupDiagnostics.add(line);
            saveSetupDiagnostics();
        }
    }

    // Called by the native extraction worker after ROM validation.
    public synchronized String prepareRomDefinitions(String variant) {
        long started = android.os.SystemClock.elapsedRealtime();
        try {
            String revision = getBundledExtractorVersion();
            if (revision == null || !variant.matches("[a-z0-9_-]+")) throw new IOException("Invalid extractor revision or ROM");
            File cache = new File(getFilesDir(), "extractor/" + variant);
            File ready = new File(cache, revision);
            if (!new File(ready, "config.yml").isFile()) {
                File stage = new File(cache, "preparing");
                if (stage.exists()) deleteRecursiveIfExists(stage);
                if (!stage.mkdirs()) throw new IOException("Could not create extractor folder");
                try (java.util.zip.ZipInputStream zip = new java.util.zip.ZipInputStream(
                        new java.io.BufferedInputStream(getAssets().open("extractor/" + variant + ".zip")))) {
                    java.util.zip.ZipEntry entry;
                    byte[] buffer = new byte[COPY_BUFFER_SIZE];
                    while ((entry = zip.getNextEntry()) != null) {
                        File file = new File(stage, entry.getName());
                        if (!file.getCanonicalPath().startsWith(stage.getCanonicalPath() + File.separator))
                            throw new IOException("Invalid definition path");
                        if (entry.isDirectory()) continue;
                        File parent = file.getParentFile();
                        if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("Cannot create definition directory");
                        try (FileOutputStream output = new FileOutputStream(file)) {
                            int count;
                            while ((count = zip.read(buffer)) != -1) output.write(buffer, 0, count);
                        }
                    }
                }
                if (!new File(stage, "config.yml").isFile() || !new File(stage, variant).isDirectory() || !stage.renameTo(ready))
                    throw new IOException("Incomplete extractor definitions");
                File[] previous = cache.listFiles();
                if (previous != null) for (File dir : previous) if (!dir.equals(ready)) deleteRecursiveIfExists(dir);
            }
            logSetupTime("Prepare definitions " + variant, started);
            return ready.getAbsolutePath();
        } catch (IOException | SecurityException error) {
            Log.e("UnboundSetup", "Could not prepare ROM definitions", error);
            return null;
        }
    }

    private void setupFilesInBackground(File targetRootFolder, long setupStarted) {
        try {
            setupDiagnostics.step("Check data-folder access");
            if (!ensureTargetRootFolderReady(targetRootFolder))
                throw new IOException("The Unbound folder is not writable. Check file access and storage availability.");

            if (BuildConfig.DEBUG && getIntent().getBooleanExtra("soh_setup_failure", false)) {
                setupDiagnostics.step("Copy extractor support files");
                throw new IOException("Diagnostic test: cannot write " +
                        new File(targetRootFolder, "assets/diagnostic-test.yaml"));
            }

            if (!isSupportFilesMarkerCurrent()) {
                setupDiagnostics.step("Refresh bundled support archive");
                refreshBundledSupportFiles();
            }

            setupDiagnostics.step("Check legacy data");
            migrateLegacyAppDataIfNeeded(targetRootFolder);
            setupDiagnostics.step("Create mods folder");
            File targetModsDir = new File(targetRootFolder, "mods");
            if (!targetModsDir.isDirectory() && !targetModsDir.mkdirs())
                throw new IOException("Cannot create " + targetModsDir);

            setupDiagnostics.step("Prepare bundled game compatibility support");
            BundledMlAssets.Manifest mlManifest = getBundledMlManifest();
            if (mlManifest == null) throw new IOException("Missing bundled game support");
            BundledMlAssets.install(targetRootFolder, mlManifest, path -> getAssets().open(path));
            Log.i("setupFiles", "Bundled game support verified and prepared");

            File supportArchive = new File(targetRootFolder, "soh.o2r");
            if (!isSupportFilesMarkerCurrent() || !supportArchive.isFile() || supportArchive.length() == 0) {
                setupDiagnostics.step("Copy bundled soh.o2r");
                try (InputStream in = getAssets().open("soh.o2r");
                     OutputStream out = new FileOutputStream(supportArchive)) {
                    byte[] buffer = new byte[COPY_BUFFER_SIZE];
                    int read;
                    while ((read = in.read(buffer)) != -1) out.write(buffer, 0, read);
                }
            }
            setupDiagnostics.step("Write support completion marker");
            writeSupportFilesMarker(targetRootFolder);
            logSetupTime("Data folder ready (prepared)", setupStarted);
            setupDiagnostics.add("Result: success");
            saveSetupDiagnostics();
            dismissSetupProgressDialog();
            activitySetupGate.succeed();
        } catch (IOException | SecurityException e) {
            setupDiagnostics.add("Available bytes at failure: " + targetRootFolder.getUsableSpace());
            showSetupFailure(setupDiagnostics.failure(e));
        }
    }

    private void migrateLegacyAppDataIfNeeded(File targetRootFolder) {
        if (preferences.getBoolean(PREF_LEGACY_DATA_MIGRATION_COMPLETE, false)) {
            return;
        }

        File sourceOldRoot = getExternalFilesDir(null);
        File sourceSavesDir = sourceOldRoot == null ? null : new File(sourceOldRoot, "Save");
        if (sourceOldRoot == null || sourceSavesDir == null || !sourceSavesDir.isDirectory()) {
            preferences.edit().putBoolean(PREF_LEGACY_DATA_MIGRATION_COMPLETE, true).apply();
            return;
        }

        Log.i("setupFiles", "Migrating old data without overwriting current files: " + sourceOldRoot.getAbsolutePath());

        File[] sourceFiles = sourceOldRoot.listFiles();
        if (sourceFiles != null) {
            for (File file : sourceFiles) {
                String name = file.getName();
                if (name.equals("assets") || name.equals("soh.otr") || name.equals("oot-mq.otr") ||
                        name.equals("oot.otr") || name.equals("soh.o2r") || name.equals("oot-mq.o2r") ||
                        name.equals("oot.o2r")) {
                    continue;
                }

                File dest = new File(targetRootFolder, name);
                try {
                    if (file.isDirectory()) {
                        AssetCopyUtil.copyDirectoryNoOverwrite(file, dest);
                    } else {
                        AssetCopyUtil.copyFileNoOverwrite(file, dest);
                    }
                    Log.i("setupFiles", "Migrated missing legacy data: " + name);
                } catch (IOException e) {
                    Log.e("setupFiles", "Failed to migrate legacy data: " + name, e);
                }
            }
        }

        preferences.edit().putBoolean(PREF_LEGACY_DATA_MIGRATION_COMPLETE, true).apply();
        runOnUiThread(() -> Toast.makeText(this, "Existing save data checked", Toast.LENGTH_SHORT).show());
    }

    private void saveSetupDiagnostics() {
        if (setupDiagnostics == null) return;
        try {
            setupDiagnostics.write(new File(getFilesDir(), "setup-diagnostics.log"));
        } catch (IOException | SecurityException e) {
            Log.w("setupFiles", "Could not save private setup report", e);
        }
        try {
            setupDiagnostics.write(new File(getTargetRootFolder(), "setup-diagnostics.log"));
        } catch (IOException | SecurityException e) {
            Log.w("setupFiles", "Could not save report in Unboundr folder");
        }
    }

    private void showSetupFailure(String message) {
        boolean beforeStartup = !activitySetupGate.isReady();
        activitySetupGate.fail();
        dismissSetupProgressDialog();
        if (setupDiagnostics == null) {
            setupDiagnostics = new SetupDiagnostics(getTargetRootFolder(), getFilesDir());
            setupDiagnostics.add(message);
        }
        saveSetupDiagnostics();
        runOnUiThread(() -> {
            AlertDialog dialog = new AlertDialog.Builder(this)
                    .setTitle("Setup Failed")
                    .setMessage(message + (beforeStartup ? "\n\nROM extraction has not started. " : "\n\n") +
                            "Your saves and mods have not been removed. " +
                            "Use Share details or Copy details to send the setup report.")
                    .setCancelable(false)
                    .setPositiveButton("Close", (d, which) -> {
                        activitySetupGate.close();
                        finish();
                    })
                    .setNegativeButton("Share details", null)
                    .setNeutralButton("Copy details", null)
                    .create();
            dialog.setOnShowListener(d -> {
                dialog.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener(v -> {
                    Intent share = new Intent(Intent.ACTION_SEND);
                    share.setType("text/plain");
                    share.putExtra(Intent.EXTRA_SUBJECT, "SOH setup diagnostic");
                    share.putExtra(Intent.EXTRA_TEXT, setupDiagnostics.text());
                    try {
                        startActivity(Intent.createChooser(share, "Share setup report"));
                    } catch (android.content.ActivityNotFoundException e) {
                        Toast.makeText(this, "No sharing app available. Use Copy details.", Toast.LENGTH_LONG).show();
                    }
                });
                dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(v -> {
                    android.content.ClipboardManager clipboard =
                            (android.content.ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
                    clipboard.setPrimaryClip(android.content.ClipData.newPlainText(
                            "SOH setup diagnostic", setupDiagnostics.text()));
                    Toast.makeText(this, "Setup details copied", Toast.LENGTH_SHORT).show();
                });
            });
            dialog.show();
        });
    }

    private native void nativeHandleSelectedFile(String filePath);
    private native void nativeModFileSelected(String filePath);
    private native void nativeDialogResult(int result);

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);

        if (requestCode == MOD_FILE_PICKER_REQUEST_CODE) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                nativeModFileSelected(null);
                return;
            }
            final Uri selected = data.getData();
            // Large ROM copies must not block the Android UI thread.
            new Thread(() -> {
                File staged = null;
                try {
                    File directory = new File(getCacheDir(), "mod-file-picker");
                    if (!directory.isDirectory() && !directory.mkdirs()) {
                        throw new IOException("Could not prepare file-picker cache");
                    }
                    String suffix = ".bin";
                    try (android.database.Cursor cursor = getContentResolver().query(
                            selected, new String[]{android.provider.OpenableColumns.DISPLAY_NAME}, null, null, null)) {
                        if (cursor != null && cursor.moveToFirst()) {
                            String name = cursor.getString(0);
                            int dot = name == null ? -1 : name.lastIndexOf('.');
                            if (dot >= 0 && name.substring(dot).matches("\\.[A-Za-z0-9]{1,8}")) {
                                suffix = name.substring(dot);
                            }
                        }
                    }
                    staged = File.createTempFile("selected-", suffix, directory);
                    try (InputStream in = getContentResolver().openInputStream(selected);
                         OutputStream out = new FileOutputStream(staged)) {
                        if (in == null) throw new IOException("No file content");
                        byte[] buffer = new byte[COPY_BUFFER_SIZE];
                        long total = 0;
                        int count;
                        while ((count = in.read(buffer)) != -1) {
                            total += count;
                            if (total > (1L << 30)) throw new IOException("The selected file exceeds 1 GB");
                            out.write(buffer, 0, count);
                        }
                    }
                    nativeModFileSelected(staged.getAbsolutePath());
                } catch (Exception error) {
                    if (staged != null) staged.delete();
                    Log.e("Unbound", "Could not read the selected mod file", error);
                    nativeModFileSelected(null);
                }
            }, "mod-file-picker").start();
            return;
        }

        if (requestCode == FILE_PICKER_REQUEST_CODE && resultCode == RESULT_OK && data != null) {
            // Handle file selection
            Uri selectedFileUri = data.getData();
            String fileName = "OOT.z64";

            File destinationDirectory = getTargetRootFolder();
            File destinationFile = new File(destinationDirectory, fileName);

            long importStarted = android.os.SystemClock.elapsedRealtime();
            if (selectedFileUri != null && ensureTargetRootFolderReady(destinationDirectory)) {
                destinationFile.delete();
                try (InputStream in = getContentResolver().openInputStream(selectedFileUri);
                     OutputStream out = new FileOutputStream(destinationFile)) {
                    byte[] buffer = new byte[COPY_BUFFER_SIZE];
                    int bytesRead;
                    while ((bytesRead = in.read(buffer)) != -1) {
                        out.write(buffer, 0, bytesRead);
                    }
                } catch (IOException e) {
                    e.printStackTrace();
                    nativeHandleSelectedFile(null);
                    showSetupFailure("The selected file could not be copied into the Unboundr folder.");
                    return;
                }
            } else {
                showStorageAccessFailure();
                return;
            }

            if (destinationFile.exists() && destinationFile.length() > 0) {
                logSetupTime("ROM import", importStarted);
                nativeHandleSelectedFile(destinationFile.getPath());
            } else {
                runOnUiThread(() -> Toast.makeText(this, "Failed to copy ROM file", Toast.LENGTH_LONG).show());
                nativeHandleSelectedFile(null);
            }

        } else if (requestCode == FILE_PICKER_REQUEST_CODE) {
            nativeHandleSelectedFile(null);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);

        if (requestCode == MIC_PERMISSION_REQUEST_CODE) {
            micPermissionDenied = !hasMicPermission();
        } else if (requestCode == STORAGE_PERMISSION_REQUEST_CODE) {
            if (hasStoragePermission()) {
                beginSetupOrChooseDataRoot();
            } else {
                showStorageAccessFailure();
            }
        }
    }

    public void showAlertDialog(String title, String message, String btn1, String btn2) {
        runOnUiThread(() -> {
            AlertDialog.Builder builder = new AlertDialog.Builder(this)
                    .setTitle(title)
                    .setMessage(message)
                    .setCancelable(false)
                    .setPositiveButton(btn1, (dialog, which) -> nativeDialogResult(0));
            if (btn2 != null && !btn2.isEmpty()) {
                builder.setNegativeButton(btn2, (dialog, which) -> nativeDialogResult(1));
            }
            AlertDialog dialog = builder.create();
            // FLAG_NOT_FOCUSABLE prevents stealing SDL window focus so onWindowFocusChanged
            // is never called — SDL never fires FOCUS_LOST, ImGui keeps gamepad state intact,
            // SELECT/BACK menu toggle continues to work after dialog dismissal.
            dialog.getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
            dialog.show();
        });
    }

    public void openModFilePicker(String title) {
        runOnUiThread(() -> {
            try {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                intent.putExtra(Intent.EXTRA_TITLE, title);
                startActivityForResult(intent, MOD_FILE_PICKER_REQUEST_CODE);
            } catch (Exception error) {
                Log.e("Unbound", "Could not open the file picker", error);
                nativeModFileSelected(null);
            }
        });
    }

    public void openFilePicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.setType("*/*");
        runOnUiThread(() -> startActivityForResult(intent, 0));
    }

    public void changeDataFolderFromNative() {
        showDataRootChooser(true);
    }

    public String getAndroidVersionFromNative() {
        String release = Build.VERSION.RELEASE;
        if (release == null || release.isEmpty()) {
            return "Android API " + Build.VERSION.SDK_INT;
        }

        return "Android " + release + " (API " + Build.VERSION.SDK_INT + ")";
    }

    // Check if external storage is available and writable
    private boolean isExternalStorageWritable() {
        String state = Environment.getExternalStorageState();
        return Environment.MEDIA_MOUNTED.equals(state);
    }

    private void showStorageAccessFailure() {
        runOnUiThread(() -> new AlertDialog.Builder(this)
                .setTitle("Storage Permission Required")
                .setMessage("The app needs file access to create and update the Unboundr folder. Please grant storage access and try again.")
                .setCancelable(false)
                .setPositiveButton("Open Settings", (dialog, which) -> requestStoragePermission())
                .setNegativeButton("Close", (dialog, which) -> finish())
                .show());
    }

    public native void attachController();
    public native void detachController();
    // Native method for setting button state
    public native void setButton(int button, boolean value);
    public native void setCameraState(int axis, float value);
    public native void setCameraTouchActive(boolean active);
    private native void setItemButtonPulse();
    private native void setItemButtonHeld(boolean held);

    // Native method for setting joystick axis value
    public native void setAxis(int axis, short value);

    // Signals C++ that the gamepad BACK/SELECT button was pressed, bypassing SDL.
    public native void nativeGamepadBackPressed();
    // Injects a directional menu nav key: dir 0=up 1=down 2=left 3=right.
    public native void nativeMenuNavKey(int dir, boolean pressed);

    public void SetFirstPersonAimingActive(boolean active) {
        mIsAiming = active;
    }

    @Override
    protected void onDestroy() {
        if (dualScreen != null) dualScreen.pause();
        activitySetupGate.close();
        super.onDestroy();
    }

    @Override
    protected void onPause() {
        if (dualScreen != null) dualScreen.pause();
        if (controllerMotion != null) controllerMotion.pause();
        if (integratedTouchView != null) integratedTouchView.suspend();
        super.onPause();
        setItemButtonHeld(false);
        mIsAiming = false;
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (controllerMotion == null) controllerMotion = new ControllerMotion(this);
        controllerMotion.resume();
        if (integratedTouchView != null) integratedTouchView.resume();
        applyTouchControlsVisibility();
        if (dualScreen != null) dualScreen.resume();
        if (awaitingStorageSettings) {
            awaitingStorageSettings = false;
            if (hasStoragePermission()) beginSetupOrChooseDataRoot();
            else showStorageAccessFailure();
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus && integratedTouchView != null) {
            Log.i("SoH", "onWindowFocusChanged(true): invalidate touch view");
            integratedTouchView.invalidate();
        }
    }

    @Override
    public void onBackPressed() {
        if (integratedTouchView != null && integratedTouchView.cancelEditing()) return;
        // A menu context (pause/journal/save prompt) consumes Back; otherwise the
        // old path forwards it to SDL, which opens the SoH menu.
        try {
            if (integratedBackPressed()) return;
        } catch (UnsatisfiedLinkError notYetImplemented) { }
        super.onBackPressed();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (dualScreen != null && dualScreen.key(event)) {
            // SDL must receive releases for buttons held before entering the lower panel.
            if (event.getAction() == KeyEvent.ACTION_UP) super.dispatchKeyEvent(event);
            return true;
        }
        if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
            int keyCode = event.getKeyCode();
            // SDL loses controller tracking after activity transitions; catch BACK at the activity level.
            boolean isGamepad = (event.getSource() & android.view.InputDevice.SOURCE_GAMEPAD) != 0
                             || (event.getSource() & android.view.InputDevice.SOURCE_JOYSTICK) != 0;
            if (keyCode == KeyEvent.KEYCODE_BUTTON_SELECT ||
                    (keyCode == KeyEvent.KEYCODE_BACK && isGamepad)) {
                nativeGamepadBackPressed();
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (dualScreen != null && dualScreen.motion(event)) {
            // Keep SDL's physical stick/hat state current; native gameplay input is gated while assigning.
            super.dispatchGenericMotionEvent(event);
            return true;
        }
        return super.dispatchGenericMotionEvent(event);
    }

    private Button button1, button2, button3, button4;
    private Button buttonA, buttonB, buttonX, buttonY;
    private Button buttonDpadUp, buttonDpadDown, buttonDpadLeft, buttonDpadRight;
    private Button buttonLB, buttonRB, buttonZL, buttonZR, buttonStart, buttonBack;
    private Button buttonToggle;
    private FrameLayout leftJoystick;
    private ImageView leftJoystickKnob;
    private View overlayView;
    private ViewGroup buttonGroup;
    private int leftStickPointerId = MotionEvent.INVALID_POINTER_ID;
    private int rightStickPointerId = MotionEvent.INVALID_POINTER_ID;
    private float leftStickStartX;
    private float leftStickStartY;
    private float rightStickStartX;
    private float rightStickStartY;
    private boolean touchControlsMenuVisible = false;
    private volatile boolean extractionActive;

    public void setExtractionActive(boolean active) {
        extractionActive = active;
        startupComplete = !active;
        runOnUiThread(this::applyTouchControlsVisibility);
    }
    boolean isExtractionActive() { return extractionActive || !startupComplete; }
    native void setRegularHudVisible(boolean visible);
    private IntegratedTouchView integratedTouchView;
    private boolean integratedLookHeld;
    native int integratedTouchState();
    native int[] integratedTouchRing();
    native void integratedRingSelect(int index);
    native void integratedRingUse();
    native void integratedQuickSelectSize(int percent, boolean commit);
    native int[] integratedTouchBindings(int mode);
    native void integratedTouchButton(int mask, boolean down);
    native void integratedTouchStick(int x, int y);
    native void integratedTouchReset();
    native void integratedTouchLayout(float[] anchors, boolean active, boolean naviUtilityIcon);
    // Native-touch menu: normalized pointer (phase 0 down, 1 move, 2 up, 3 cancel),
    // chrome action (1 Back, 2 OK), and system Back routing (true = menu handled it).
    native void integratedTouchPointer(float x, float y, int phase, int pointerId);
    native void integratedTouchMenuAction(int action);
    native float[] integratedSongsTouch();
    native boolean integratedBackPressed();

    public void setIntegratedTouchFromNative(int mode, float scale, float opacity, boolean transparentSticks, boolean floatingRight) {
        preferences.edit().putInt("integratedTouchMode", Math.max(0, Math.min(4, mode)))
                .putFloat("integratedTouchScale", scale).putFloat("integratedTouchOpacity", opacity)
                .putBoolean("touchTransparentSticks", transparentSticks)
                .putBoolean("touchRightStickFloating", floatingRight).apply();
        runOnUiThread(this::applyTouchControlsVisibility);
    }
    public void editIntegratedTouchFromNative() {
        runOnUiThread(() -> {
            if (preferences.getInt("integratedTouchMode", 3) == 0 ||
                    preferences.getBoolean(PREF_TOUCH_CONTROLS_DISABLED, false)) {
                Toast.makeText(this, "Select an integrated touch preset and enable touch controls first.", Toast.LENGTH_LONG).show();
            } else if (integratedTouchView != null) integratedTouchView.startEditing();
        });
    }
    void integratedMenuButton(int mask, boolean down) {
        int direction = mask == 0x800 ? 0 : mask == 0x400 ? 1 : mask == 0x200 ? 2 :
                mask == 0x100 ? 3 : mask == 0x8000 ? 4 : mask == 0x4000 ? 5 : -1;
        if (direction >= 0) nativeMenuNavKey(direction, down);
    }
    native void setRegularHudVisible(boolean visible);
    native boolean integratedRightStick(int x, int y);
    void integratedLook(float x, float y, boolean active) {
        if (integratedRightStick(active ? Math.round(x*85) : 0, active ? Math.round(-y*85) : 0)) {
            resetRightTouch(); integratedLookHeld = false; return;
        }
        if (!active) { integratedLookHeld = false; resetRightTouch(); return; }
        if (mIsAiming) {
            if (!integratedLookHeld) { setItemButtonPulse(); setItemButtonHeld(true); }
            setAxis(ControllerButtons.AXIS_RX, (short) 0);
            setAxis(ControllerButtons.AXIS_RY, (short) 0);
            setCameraTouchActive(true);
            setCameraState(0, x * 170); setCameraState(1, y * 170);
        } else {
            setCameraTouchActive(false); setCameraState(0, 0); setCameraState(1, 0);
            setAxis(ControllerButtons.AXIS_RX, (short)(x * Short.MAX_VALUE));
            setAxis(ControllerButtons.AXIS_RY, (short)(y * Short.MAX_VALUE));
        }
        integratedLookHeld = true;
    }

    // Function to set up the controller overlay (inflate layout and initialize buttons)
    private void setupControllerOverlay() {
        // Inflate the touchcontrol_overlay layout
        LayoutInflater inflater = (LayoutInflater) getSystemService(LAYOUT_INFLATER_SERVICE);
        overlayView = inflater.inflate(R.layout.touchcontrol_overlay, null);

        // Set layout params for overlayView to control positioning and sizing
        FrameLayout.LayoutParams layoutParams = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT
        );
        overlayView.setLayoutParams(layoutParams);
        // Add overlay view to the main layout (you may need to add it to a container like FrameLayout)
        ViewGroup view = (ViewGroup) findViewById(android.R.id.content);
        view.addView(overlayView);
        view.setKeepScreenOn(true);

        buttonGroup = overlayView.findViewById(R.id.button_group);

        buttonA = overlayView.findViewById(R.id.buttonA);
        buttonB = overlayView.findViewById(R.id.buttonB);
        buttonX = overlayView.findViewById(R.id.buttonX);
        buttonY = overlayView.findViewById(R.id.buttonY);
        applyTouchFaceButtonLayout(preferences.getInt(
                PREF_TOUCH_FACE_BUTTON_LAYOUT, TOUCH_FACE_BUTTON_LAYOUT_ABXY));

        buttonDpadUp = overlayView.findViewById(R.id.buttonDpadUp);
        buttonDpadDown = overlayView.findViewById(R.id.buttonDpadDown);
        buttonDpadLeft = overlayView.findViewById(R.id.buttonDpadLeft);
        buttonDpadRight = overlayView.findViewById(R.id.buttonDpadRight);

        buttonLB = overlayView.findViewById(R.id.buttonLB);
        buttonRB = overlayView.findViewById(R.id.buttonRB);
        buttonZL = overlayView.findViewById(R.id.buttonZL);
        buttonZR = overlayView.findViewById(R.id.buttonZR);

        buttonStart = overlayView.findViewById(R.id.buttonStart);
        buttonBack = overlayView.findViewById(R.id.buttonBack);

        buttonToggle = overlayView.findViewById(R.id.buttonToggle);

        // Initialize joysticks and joystick knobs from the inflated layout
        leftJoystick = overlayView.findViewById(R.id.left_joystick);
        leftJoystickKnob = overlayView.findViewById(R.id.left_joystick_knob);

        FrameLayout leftScreenArea = overlayView.findViewById(R.id.left_screen_area);
        FrameLayout rightScreenArea = overlayView.findViewById(R.id.right_screen_area);

        setupCButtons(buttonDpadUp, ControllerButtons.BUTTON_DPAD_UP);
        setupCButtons(buttonDpadDown, ControllerButtons.BUTTON_DPAD_DOWN);
        setupCButtons(buttonDpadLeft, ControllerButtons.BUTTON_DPAD_LEFT);
        setupCButtons(buttonDpadRight, ControllerButtons.BUTTON_DPAD_RIGHT);

        addTouchListener(buttonLB, ControllerButtons.BUTTON_LB);
        addTouchListener(buttonRB, ControllerButtons.BUTTON_RB);
        addTouchListener(buttonZL, ControllerButtons.AXIS_LT);
        addTouchListener(buttonZR, ControllerButtons.AXIS_RT);

        addTouchListener(buttonStart, ControllerButtons.BUTTON_START);
        // BACK uses nativeGamepadBackPressed directly; setButton(BUTTON_BACK) feeds ImGuiKey_GamepadBack, unreliable when SDL Gamepads list is empty.
        buttonBack.setOnTouchListener((v, event) -> {
            if (event.getAction() == MotionEvent.ACTION_DOWN) {
                nativeGamepadBackPressed();
            }
            return true;
        });


        setupFloatingJoystick(leftScreenArea);
        setupLookAround(rightScreenArea);

        setupToggleButton(buttonToggle,buttonGroup);
        integratedTouchView = new IntegratedTouchView(this);
        view.addView(integratedTouchView, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        applyTouchLeftStickMode();
        applyTouchControlsVisibility();

        // Exclude Back/Start from gesture nav zones (they sit at screen edges in landscape).
        // Must be called on each button in its own local coordinates.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            ViewTreeObserver.OnGlobalLayoutListener gestureListener = new ViewTreeObserver.OnGlobalLayoutListener() {
                @Override
                public void onGlobalLayout() {
                    overlayView.getViewTreeObserver().removeOnGlobalLayoutListener(this);
                    Rect selfRect = new Rect(0, 0, buttonBack.getWidth(), buttonBack.getHeight());
                    buttonBack.setSystemGestureExclusionRects(Arrays.asList(selfRect));
                    selfRect = new Rect(0, 0, buttonStart.getWidth(), buttonStart.getHeight());
                    buttonStart.setSystemGestureExclusionRects(Arrays.asList(selfRect));
                }
            };
            overlayView.getViewTreeObserver().addOnGlobalLayoutListener(gestureListener);
        }

    }

    public void setTouchControlsDisabledFromNative(boolean disabled) {
        preferences.edit().putBoolean(PREF_TOUCH_CONTROLS_DISABLED, disabled).apply();
        runOnUiThread(this::applyTouchControlsVisibility);
    }

    public void setTouchFaceButtonLayoutFromNative(int layout) {
        int normalizedLayout = layout >= TOUCH_FACE_BUTTON_LAYOUT_ABXY &&
                layout <= TOUCH_FACE_BUTTON_LAYOUT_GAMECUBE
                ? layout : TOUCH_FACE_BUTTON_LAYOUT_ABXY;
        preferences.edit().putInt(PREF_TOUCH_FACE_BUTTON_LAYOUT, normalizedLayout).apply();
        runOnUiThread(() -> applyTouchFaceButtonLayout(normalizedLayout));
    }

    public void setTouchLeftStickFloatingFromNative(boolean floating) {
        preferences.edit().putBoolean(PREF_TOUCH_LEFT_STICK_FLOATING, floating).apply();
        runOnUiThread(() -> { applyTouchLeftStickMode(); applyTouchControlsVisibility(); });
    }

    public void setTouchControlsMenuVisibleFromNative(boolean visible) {
        runOnUiThread(() -> {
            if (touchControlsMenuVisible == visible) return;
            if (visible && overlayView != null) {
                MotionEvent cancel = MotionEvent.obtain(0, android.os.SystemClock.uptimeMillis(),
                        MotionEvent.ACTION_CANCEL, 0, 0, 0);
                overlayView.dispatchTouchEvent(cancel);
                cancel.recycle();
            }
            touchControlsMenuVisible = visible;
            applyTouchControlsVisibility();
        });
    }

    private void applyTouchLeftStickMode() {
        if (leftJoystick == null) {
            return;
        }
        boolean floating = preferences.getBoolean(PREF_TOUCH_LEFT_STICK_FLOATING, true);
        if (!floating) {
            // ConstraintLayout owns the fixed bottom-left anchor, even after resizing.
            leftJoystick.setTranslationX(0);
            leftJoystick.setTranslationY(0);
            leftJoystickKnob.setTranslationX(0);
            leftJoystickKnob.setTranslationY(0);
        }
        leftJoystick.setVisibility(floating ? View.INVISIBLE : View.VISIBLE);
    }

    private void applyTouchFaceButtonLayout(int layout) {
        if (buttonA == null || buttonB == null || buttonX == null || buttonY == null) {
            return;
        }

        FrameLayout actionButtonCluster = overlayView.findViewById(R.id.action_button_cluster);
        if (layout == TOUCH_FACE_BUTTON_LAYOUT_GAMECUBE) {
            setViewSize(actionButtonCluster, 200, 170);
            configureFaceButton(buttonA, 70, 70, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL, 20, 0, 0, 20);
            configureFaceButton(buttonB, 46, 46, Gravity.BOTTOM | Gravity.START, 30, 0, 0, 20);
            configureFaceButton(buttonX, 46, 46, Gravity.TOP | Gravity.END, 0, 37, 0, 0);
            configureFaceButton(buttonY, 46, 46, Gravity.TOP | Gravity.CENTER_HORIZONTAL, 0, 15, 0, 0);
        } else if (layout == TOUCH_FACE_BUTTON_LAYOUT_BAYX) {
            setViewSize(actionButtonCluster, 132, 132);
            configureFaceButton(buttonA, 44, 44, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL, 0, 0, 0, 0);
            configureFaceButton(buttonB, 44, 44, Gravity.CENTER_VERTICAL | Gravity.END, 0, 0, 0, 0);
            configureFaceButton(buttonX, 44, 44, Gravity.CENTER_VERTICAL | Gravity.START, 0, 0, 0, 0);
            configureFaceButton(buttonY, 44, 44, Gravity.TOP | Gravity.CENTER_HORIZONTAL, 0, 0, 0, 0);
        } else {
            setViewSize(actionButtonCluster, 132, 132);
            configureFaceButton(buttonB, 44, 44, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL, 0, 0, 0, 0);
            configureFaceButton(buttonA, 44, 44, Gravity.CENTER_VERTICAL | Gravity.END, 0, 0, 0, 0);
            configureFaceButton(buttonY, 44, 44, Gravity.CENTER_VERTICAL | Gravity.START, 0, 0, 0, 0);
            configureFaceButton(buttonX, 44, 44, Gravity.TOP | Gravity.CENTER_HORIZONTAL, 0, 0, 0, 0);
        }

        // Layout selection only moves the buttons. A button displaying a letter must
        // always emit that same logical SDL button, regardless of its screen position.
        addTouchListener(buttonA, ControllerButtons.BUTTON_A);
        addTouchListener(buttonB, ControllerButtons.BUTTON_B);
        addTouchListener(buttonX, ControllerButtons.BUTTON_X);
        addTouchListener(buttonY, ControllerButtons.BUTTON_Y);
    }

    private void configureFaceButton(Button button, int widthDp, int heightDp, int gravity,
                                     int marginStartDp, int marginTopDp,
                                     int marginEndDp, int marginBottomDp) {
        FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) button.getLayoutParams();
        params.width = dpToPixels(widthDp);
        params.height = dpToPixels(heightDp);
        params.gravity = gravity;
        int marginStart = dpToPixels(marginStartDp);
        int marginEnd = dpToPixels(marginEndDp);
        params.setMargins(marginStart, dpToPixels(marginTopDp), marginEnd, dpToPixels(marginBottomDp));
        params.setMarginStart(marginStart);
        params.setMarginEnd(marginEnd);
        button.setLayoutParams(params);
    }

    private void setViewSize(View view, int widthDp, int heightDp) {
        ViewGroup.LayoutParams params = view.getLayoutParams();
        params.width = dpToPixels(widthDp);
        params.height = dpToPixels(heightDp);
        view.setLayoutParams(params);
    }

    private int dpToPixels(float dp) {
        return Math.round(dp * getResources().getDisplayMetrics().density);
    }

    private void setTouchButtonPressed(Button button, boolean pressed) {
        button.setPressed(pressed);
        float scale = pressed ? 0.92f : 1.0f;
        button.animate().scaleX(scale).scaleY(scale).setDuration(60).start();
    }

    private void applyTouchControlsVisibility() {
        if (overlayView == null) {
            return;
        }
        // Native extraction runs before gameplay can publish touch/menu state.
        if (!startupComplete) {
            overlayView.setVisibility(View.GONE);
            overlayView.setOnTouchListener(null);
            DisableTouchArea();
            if (integratedTouchView != null) integratedTouchView.setVisibility(View.GONE);
            return;
        }

        boolean touchControlsDisabled = extractionActive || dualScreenOverlayHidden || preferences.getBoolean(PREF_TOUCH_CONTROLS_DISABLED, false);
        boolean transparentSticks = preferences.getBoolean("touchTransparentSticks", false);
        if (leftJoystick != null && leftJoystick.getBackground() != null) {
            leftJoystick.getBackground().mutate().setAlpha(
                    transparentSticks || preferences.getBoolean(PREF_TOUCH_LEFT_STICK_FLOATING, true) ? 0 : 255);
        }
        int integratedMode = preferences.getInt("integratedTouchMode", 3);
        if (integratedTouchView != null) {
            integratedTouchView.configure(integratedMode, !touchControlsDisabled,
                    preferences.getBoolean(PREF_TOUCH_LEFT_STICK_FLOATING, true),
                    preferences.getBoolean("touchRightStickFloating", true),
                    preferences.getFloat("integratedTouchScale", 1),
                    preferences.getFloat("integratedTouchOpacity", .55f), transparentSticks);
            if (integratedMode != 0) {
                overlayView.setVisibility(View.GONE);
                DisableTouchArea();
                return;
            }
        }
        setRegularHudVisible(!touchControlsDisabled && preferences.getBoolean(PREF_TOUCH_CONTROLS_HIDDEN, false));
        overlayView.setVisibility(touchControlsDisabled || touchControlsMenuVisible ? View.GONE : View.VISIBLE);

        if (buttonGroup != null) {
            boolean controlsHidden = preferences.getBoolean(PREF_TOUCH_CONTROLS_HIDDEN, false);
            buttonGroup.setVisibility(controlsHidden ? View.INVISIBLE : View.VISIBLE);
            if (controlsHidden || touchControlsDisabled || touchControlsMenuVisible) {
                DisableTouchArea();
                overlayView.setOnTouchListener(null);
            } else {
                EnableTouchArea();
                overlayView.setOnTouchListener((view, e) -> true);
            }
        }

        if (buttonToggle != null) {
            boolean toggleVisible = preferences.getBoolean("toggleButtonVisible", true);
            buttonToggle.setVisibility(!touchControlsDisabled && toggleVisible ? View.VISIBLE : View.GONE);
        }
    }

    private void setupToggleButton(Button button, ViewGroup uiGroup){
        button.setOnClickListener(v -> {
            boolean currentlyHidden = uiGroup.getVisibility() != View.VISIBLE;
            preferences.edit().putBoolean(PREF_TOUCH_CONTROLS_HIDDEN, !currentlyHidden).apply();
            applyTouchControlsVisibility();
        });
    }

    // Function to set a touch listener for each button
    private void addTouchListener(Button button, int buttonNum) {
        // dir>=4: face button nav keys (4=A/select, 5=B/back). -1 = no nav injection.
        int navDir = (buttonNum == ControllerButtons.BUTTON_A) ? 4
                   : (buttonNum == ControllerButtons.BUTTON_B) ? 5 : -1;
        button.setOnTouchListener(new View.OnTouchListener() {
            @Override
            public boolean onTouch(View v, MotionEvent event) {
                switch (event.getAction()) {
                    case MotionEvent.ACTION_DOWN:
                        setButton(buttonNum, true);
                        if (navDir >= 0) nativeMenuNavKey(navDir, true);
                        setTouchButtonPressed(button, true);
                        return true;
                    case MotionEvent.ACTION_UP:
                        setButton(buttonNum, false);
                        if (navDir >= 0) nativeMenuNavKey(navDir, false);
                        setTouchButtonPressed(button, false);
                        return true;
                    case MotionEvent.ACTION_CANCEL:
                        setButton(buttonNum, false);
                        if (navDir >= 0) nativeMenuNavKey(navDir, false);
                        setTouchButtonPressed(button, false);
                        return true;
                }
                return false;
            }
        });
    }

    private void setupCButtons(Button button, int dpadButton) {
        button.setOnTouchListener(new View.OnTouchListener() {
            @Override
            public boolean onTouch(View v, MotionEvent event) {
                switch (event.getAction()) {
                    case MotionEvent.ACTION_DOWN:
                        setButton(dpadButton, true);
                        nativeMenuNavKey(dpadButton - ControllerButtons.BUTTON_DPAD_UP, true);
                        setTouchButtonPressed(button, true);
                        return true;
                    case MotionEvent.ACTION_UP:
                        setButton(dpadButton, false);
                        nativeMenuNavKey(dpadButton - ControllerButtons.BUTTON_DPAD_UP, false);
                        setTouchButtonPressed(button, false);
                        return true;
                    case MotionEvent.ACTION_CANCEL:
                        setButton(dpadButton, false);
                        nativeMenuNavKey(dpadButton - ControllerButtons.BUTTON_DPAD_UP, false);
                        setTouchButtonPressed(button, false);
                        return true;
                }
                return false;
            }
        });
    }

    boolean TouchAreaEnabled = true;

    void DisableTouchArea(){
        TouchAreaEnabled = false;
        resetLeftStick();
        resetRightTouch();
    }
    void EnableTouchArea(){
        TouchAreaEnabled = true;
        applyTouchLeftStickMode();
    }

    void SetToggleButtonVisible(boolean visible) {
        runOnUiThread(() -> {
            preferences.edit().putBoolean("toggleButtonVisible", visible).apply();
            applyTouchControlsVisibility();
        });
    }

    private void setupFloatingJoystick(FrameLayout touchArea) {
        final float maxRadius = dpToPixels(51);
        leftJoystick.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
            if (l == oldL && t == oldT && r == oldR && b == oldB) return;
            resetLeftStick();
            applyTouchLeftStickMode();
        });
        touchArea.setOnTouchListener((view, event) -> {
            if (!TouchAreaEnabled) {
                return false;
            }
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    leftStickPointerId = event.getPointerId(event.getActionIndex());
                    boolean floating = preferences.getBoolean(PREF_TOUCH_LEFT_STICK_FLOATING, true);
                    if (floating) {
                        leftStickStartX = event.getX();
                        leftStickStartY = event.getY();
                        leftJoystick.setX(leftStickStartX - leftJoystick.getWidth() / 2.0f);
                        leftJoystick.setY(leftStickStartY - leftJoystick.getHeight() / 2.0f);
                    } else {
                        leftStickStartX = leftJoystick.getX() + leftJoystick.getWidth() / 2.0f;
                        leftStickStartY = leftJoystick.getY() + leftJoystick.getHeight() / 2.0f;
                    }
                    leftJoystickKnob.setX(leftJoystick.getWidth() / 2.0f - leftJoystickKnob.getWidth() / 2.0f);
                    leftJoystickKnob.setY(leftJoystick.getHeight() / 2.0f - leftJoystickKnob.getHeight() / 2.0f);
                    leftJoystick.setVisibility(View.VISIBLE);
                    return true;
                case MotionEvent.ACTION_MOVE:
                    int index = event.findPointerIndex(leftStickPointerId);
                    if (index < 0) { resetLeftStick(); return true; }
                    float deltaX = event.getX(index) - leftStickStartX;
                    float deltaY = event.getY(index) - leftStickStartY;
                    float distance = (float) Math.sqrt(deltaX * deltaX + deltaY * deltaY);
                    if (distance > maxRadius && distance > 0.0f) {
                        float scale = maxRadius / distance;
                        deltaX *= scale;
                        deltaY *= scale;
                    }
                    leftJoystickKnob.setX(leftJoystick.getWidth() / 2.0f + deltaX -
                            leftJoystickKnob.getWidth() / 2.0f);
                    leftJoystickKnob.setY(leftJoystick.getHeight() / 2.0f + deltaY -
                            leftJoystickKnob.getHeight() / 2.0f);
                    setAxis(ControllerButtons.AXIS_LX, (short) (deltaX / maxRadius * Short.MAX_VALUE));
                    setAxis(ControllerButtons.AXIS_LY, (short) (deltaY / maxRadius * Short.MAX_VALUE));
                    return true;
                case MotionEvent.ACTION_POINTER_UP:
                    if (event.getPointerId(event.getActionIndex()) != leftStickPointerId) return true;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    resetLeftStick();
                    return true;
                default:
                    return true;
            }
        });
    }

    private void resetLeftStick() {
        leftStickPointerId = MotionEvent.INVALID_POINTER_ID;
        setAxis(ControllerButtons.AXIS_LX, (short) 0);
        setAxis(ControllerButtons.AXIS_LY, (short) 0);
        if (leftJoystick != null) {
            leftJoystickKnob.setTranslationX(0);
            leftJoystickKnob.setTranslationY(0);
            boolean floating = preferences.getBoolean(PREF_TOUCH_LEFT_STICK_FLOATING, true);
            if (!floating) {
                leftJoystick.setTranslationX(0);
                leftJoystick.setTranslationY(0);
            }
            leftJoystick.setVisibility(floating ? View.INVISIBLE : View.VISIBLE);
        }
    }

    private void resetRightTouch() {
        rightStickPointerId = MotionEvent.INVALID_POINTER_ID;
        setAxis(ControllerButtons.AXIS_RX, (short) 0);
        setAxis(ControllerButtons.AXIS_RY, (short) 0);
        setCameraTouchActive(false);
        setCameraState(0, 0.0f);
        setCameraState(1, 0.0f);
        if (mIsAiming) {
            setItemButtonHeld(false);
        }
    }

    private void setupLookAround(FrameLayout rightScreenArea) {
        rightScreenArea.setOnTouchListener(new View.OnTouchListener() {
            @Override
            public boolean onTouch(View v, MotionEvent event) {
                if (!TouchAreaEnabled) {
                    return false;
                }

                switch (event.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                    case MotionEvent.ACTION_POINTER_DOWN: {
                        if (rightStickPointerId == MotionEvent.INVALID_POINTER_ID) {
                            int pointerIndex = event.getActionIndex();
                            rightStickPointerId = event.getPointerId(pointerIndex);
                            boolean floating = preferences.getBoolean("touchRightStickFloating", true);
                            rightStickStartX = floating ? event.getX(pointerIndex) : v.getWidth() / 2.0f;
                            rightStickStartY = floating ? event.getY(pointerIndex) : v.getHeight() * .7f;
                        }
                        if (mIsAiming) {
                            setCameraTouchActive(true);
                            setItemButtonPulse();
                            setItemButtonHeld(true);
                        }
                        return true;
                    }

                    case MotionEvent.ACTION_MOVE: {
                        int pointerIndex = event.findPointerIndex(rightStickPointerId);
                        if (pointerIndex >= 0) {
                            float deltaX = event.getX(pointerIndex) - rightStickStartX;
                            float deltaY = event.getY(pointerIndex) - rightStickStartY;
                            float maxRadius = dpToPixels(51);
                            float distance = (float) Math.sqrt(deltaX * deltaX + deltaY * deltaY);
                            if (distance > maxRadius && distance > 0.0f) {
                                float scale = maxRadius / distance;
                                deltaX *= scale;
                                deltaY *= scale;
                            }

                            if (mIsAiming) {
                                // SOH's item-aiming path also handles the touch-to-fire gesture.
                                setAxis(ControllerButtons.AXIS_RX, (short) 0);
                                setAxis(ControllerButtons.AXIS_RY, (short) 0);
                                setCameraTouchActive(true);
                                setCameraState(0, deltaX / maxRadius * 170.0f);
                                setCameraState(1, deltaY / maxRadius * 170.0f);
                            } else {
                                // Match 2Ship: use the real virtual right-stick axes so
                                // controller deadzone, sensitivity, and inversion are shared.
                                setCameraTouchActive(false);
                                setCameraState(0, 0.0f);
                                setCameraState(1, 0.0f);
                                setAxis(ControllerButtons.AXIS_RX,
                                        (short) (deltaX / maxRadius * Short.MAX_VALUE));
                                setAxis(ControllerButtons.AXIS_RY,
                                        (short) (deltaY / maxRadius * Short.MAX_VALUE));
                            }
                        }
                        return true;
                    }

                    case MotionEvent.ACTION_POINTER_UP:
                    case MotionEvent.ACTION_UP:
                        if (event.getPointerId(event.getActionIndex()) == rightStickPointerId) {
                            resetRightTouch();
                        }
                        return true;
                    case MotionEvent.ACTION_CANCEL:
                        resetRightTouch();
                        return true;
                    default:
                        return true;
                }
            }
        });
    }





    // Function to set joystick movement with reset to center when not touched
    private void setupJoystick(FrameLayout joystickLayout, ImageView joystickKnob, boolean isLeft) {
        joystickLayout.post(() -> {
            // Calculate the joystick center once, before any events
            final float joystickCenterX = joystickLayout.getWidth() / 2f;
            final float joystickCenterY = joystickLayout.getHeight() / 2f;

            joystickLayout.setOnTouchListener(new View.OnTouchListener() {
                @Override
                public boolean onTouch(View v, MotionEvent event) {
                    switch (event.getAction()) {
                        case MotionEvent.ACTION_DOWN:
                        case MotionEvent.ACTION_MOVE:
                            // Calculate the joystick movement and move the knob
                            float deltaX = event.getX() - joystickCenterX;
                            float deltaY = event.getY() - joystickCenterY;

                            // Clamp the joystick movement to prevent it from going outside the area
                            float maxRadius = joystickLayout.getWidth() / 2f - joystickKnob.getWidth() / 2f;
                            float distance = (float) Math.sqrt(deltaX * deltaX + deltaY * deltaY);
                            if (distance > maxRadius) {
                                float scale = maxRadius / distance;
                                deltaX *= scale;
                                deltaY *= scale;
                            }

                            joystickKnob.setX(joystickCenterX + deltaX - joystickKnob.getWidth() / 2f);
                            joystickKnob.setY(joystickCenterY + deltaY - joystickKnob.getHeight() / 2f);

                            // Send joystick values to native C code
                            short x = (short) (deltaX / maxRadius * Short.MAX_VALUE);
                            short y = (short) (deltaY / maxRadius * Short.MAX_VALUE);

                            // Send X-axis and Y-axis values
                            setAxis(isLeft ? ControllerButtons.AXIS_LX : ControllerButtons.AXIS_RX, x); // X-axis
                            setAxis(isLeft ? ControllerButtons.AXIS_LY : ControllerButtons.AXIS_RY, y); // Y-axis
                            break;

                        case MotionEvent.ACTION_UP:
                        case MotionEvent.ACTION_CANCEL:
                            // Reset joystick knob to the center position (ensure it's placed correctly)
                            joystickKnob.setX(joystickCenterX - joystickKnob.getWidth() / 2f);
                            joystickKnob.setY(joystickCenterY - joystickKnob.getHeight() / 2f);

                            // Reset joystick values to 0 when released or canceled
                            setAxis(isLeft ? ControllerButtons.AXIS_LX : ControllerButtons.AXIS_RX, (short) 0); // X-axis
                            setAxis(isLeft ? ControllerButtons.AXIS_LY : ControllerButtons.AXIS_RY, (short) 0); // Y-axis
                            break;
                    }
                    return true;
                }
            });
        });


    }

    public void startRumble(int lowIntensity, int highIntensity) {
        int amplitude = Math.max(lowIntensity, highIntensity);
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice device = InputDevice.getDevice(id);
            if (device == null) continue;
            int sources = device.getSources();
            if ((sources & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD &&
                (sources & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK) continue;
            Vibrator dv = device.getVibrator();
            if (dv != null && dv.hasVibrator()) {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    dv.vibrate(VibrationEffect.createOneShot(RUMBLE_MAX_DURATION_MS, amplitude > 0 ? amplitude : VibrationEffect.DEFAULT_AMPLITUDE));
                } else {
                    dv.vibrate(RUMBLE_MAX_DURATION_MS);
                }
                return;
            }
        }
        Vibrator sv = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (sv != null && sv.hasVibrator()) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                sv.vibrate(VibrationEffect.createOneShot(RUMBLE_MAX_DURATION_MS, amplitude > 0 ? amplitude : VibrationEffect.DEFAULT_AMPLITUDE));
            } else {
                sv.vibrate(RUMBLE_MAX_DURATION_MS);
            }
        }
    }

    public void stopRumble() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice device = InputDevice.getDevice(id);
            if (device == null) continue;
            int sources = device.getSources();
            if ((sources & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD &&
                (sources & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK) continue;
            Vibrator dv = device.getVibrator();
            if (dv != null && dv.hasVibrator()) dv.cancel();
        }
        Vibrator sv = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (sv != null) sv.cancel();
    }

}
