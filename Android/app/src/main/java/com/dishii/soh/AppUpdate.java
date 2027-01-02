package com.dishii.soh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.widget.ProgressBar;
import androidx.core.content.FileProvider;

import java.io.File;
import java.io.IOException;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicBoolean;

/** One non-blocking check per launch. Only install after an explicit choice in the foreground. */
final class AppUpdate {
    private static final AtomicBoolean checked = new AtomicBoolean();
    private static final String APK_TYPE = "application/vnd.android.package-archive";
    private final Activity activity;
    private final UpdateTransfer transfer = new UpdateTransfer();
    private volatile boolean closed;
    private boolean resumed;
    private boolean awaitingPermission;
    private Runnable pending;
    private AlertDialog dialog;
    private File verified;

    private static native String[] selectRelease(byte[] metadata);

    AppUpdate(Activity activity) {
        this.activity = activity;
    }

    void check() {
        // Published beta APKs also carry the debug suffix. Verify the installed ID
        // and signer against the actual archive, not a hard-coded Gradle variant.
        if (!checked.compareAndSet(false, true)) return;
        new Thread(() -> {
            try {
                File directory = new File(activity.getCacheDir(), "app-update");
                File[] old = directory.listFiles();
                if (old != null) {
                    for (File file : old) if (file.getName().endsWith(".apk")) file.delete();
                }
                String[] release = selectRelease(transfer.releases());
                if (release != null) post(() -> offer(release, directory));
            } catch (IOException | RuntimeException | UnsatisfiedLinkError ignored) {
                // Offline launches and unavailable catalogs are normal.
            }
        }, "UnboundUpdateCheck").start();
    }

    void resume() {
        resumed = true;
        if (awaitingPermission) {
            awaitingPermission = false;
            pending = () -> {
                if (Build.VERSION.SDK_INT >= 26 && activity.getPackageManager().canRequestPackageInstalls()) {
                    install();
                } else {
                    showError("Installation permission was not granted. Unbound has not been changed.");
                }
            };
        }
        showPending();
    }

    void pause() { resumed = false; }

    void close() {
        closed = true;
        transfer.cancel();
        pending = null;
        if (dialog != null) dialog.dismiss();
    }

    private void post(Runnable action) {
        activity.runOnUiThread(() -> {
            if (closed) return;
            pending = action;
            showPending();
        });
    }

    void showPending() {
        if (pending == null || closed || !resumed || activity.isFinishing() || activity.isDestroyed()) return;
        if (!activity.hasWindowFocus() && (dialog == null || !dialog.isShowing())) return;
        Runnable action = pending;
        pending = null;
        action.run();
    }

    private void offer(String[] release, File directory) {
        long size = Long.parseLong(release[3]);
        dialog = new AlertDialog.Builder(activity)
                .setTitle("Unbound update available")
                .setMessage("Unbound " + release[0] + " is available. Download the Android update ("
                        + ((size + 999999) / 1000000) + " MB)? Android will ask before installing.")
                .setNegativeButton("Not now", null)
                .setPositiveButton("Download", (d, which) -> download(release, size, directory))
                .show();
    }

    private void download(String[] release, long size, File directory) {
        ProgressBar bar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(100);
        AtomicBoolean cancelled = new AtomicBoolean();
        Runnable cancel = () -> {
            cancelled.set(true);
            transfer.cancel();
        };
        dialog = new AlertDialog.Builder(activity)
                .setTitle("Downloading Unbound " + release[0])
                .setView(bar)
                .setNegativeButton("Cancel", (d, which) -> cancel.run())
                .setOnCancelListener(d -> cancel.run()).show();
        new Thread(() -> {
            File apk = null;
            try {
                if (!directory.isDirectory() && !directory.mkdirs()) throw new IOException();
                apk = File.createTempFile("unbound-", ".apk", directory);
                transfer.download(release[1], apk, size, release[2], percent -> bar.post(() -> bar.setProgress(percent)));
                verifyPackage(apk, release[0]);
                File ready = apk;
                post(() -> {
                    if (cancelled.get()) {
                        ready.delete();
                        return;
                    }
                    dialog.dismiss();
                    verified = ready;
                    dialog = new AlertDialog.Builder(activity)
                            .setTitle("Ready to install " + release[0])
                            .setMessage("Save your game first. Android will close Unbound to finish the update.")
                            .setNegativeButton("Not now", null)
                            .setPositiveButton("Install", (d, which) -> install()).show();
                });
            } catch (Exception failure) {
                if (apk != null) apk.delete();
                post(() -> {
                    if (!cancelled.get()) {
                        dialog.dismiss();
                        showError(failure instanceof SecurityException
                                ? "The update doesn’t match this installation. Check the app version and signing key."
                                : "The download could not be verified. Check your connection and free space, then reopen Unbound to retry.");
                    }
                });
            }
        }, "UnboundApkDownload").start();
    }

    @SuppressWarnings("deprecation")
    private static Signature[] signers(PackageInfo info) {
        if (Build.VERSION.SDK_INT >= 28) {
            return info.signingInfo == null ? null : info.signingInfo.getApkContentsSigners();
        }
        return info.signatures;
    }

    @SuppressWarnings("deprecation")
    private void verifyPackage(File apk, String tag) throws PackageManager.NameNotFoundException {
        PackageManager pm = activity.getPackageManager();
        int flags = Build.VERSION.SDK_INT >= 28 ? PackageManager.GET_SIGNING_CERTIFICATES : PackageManager.GET_SIGNATURES;
        PackageInfo installed = pm.getPackageInfo(activity.getPackageName(), flags);
        PackageInfo next = pm.getPackageArchiveInfo(apk.getAbsolutePath(), flags);
        if (next == null || !installed.packageName.equals(next.packageName)
                || !("unbound" + tag.substring(1)).equals(next.versionName)
                || androidx.core.content.pm.PackageInfoCompat.getLongVersionCode(next)
                   <= androidx.core.content.pm.PackageInfoCompat.getLongVersionCode(installed)) {
            throw new SecurityException();
        }
        Signature[] current = signers(installed);
        if (current == null || current.length == 0 || !Arrays.equals(current, signers(next))) {
            throw new SecurityException();
        }
    }

    private void install() {
        try {
            if (Build.VERSION.SDK_INT >= 26 && !activity.getPackageManager().canRequestPackageInstalls()) {
                // Returning from Settings must never reopen it in a loop.
                new AlertDialog.Builder(activity)
                        .setTitle("Allow updates from Unbound")
                        .setMessage("In Android settings, allow installs from this source, then return here to continue.")
                        .setNegativeButton("Cancel", null)
                        .setPositiveButton("Open settings", (dialog, which) -> openSettings()).show();
                return;
            }
            Uri uri = FileProvider.getUriForFile(activity, activity.getPackageName() + ".updates", verified);
            Intent installer = new Intent(Intent.ACTION_VIEW).setDataAndType(uri, APK_TYPE)
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
            activity.startActivity(installer);
        } catch (RuntimeException failure) {
            showError("Android couldn’t open the package installer. Check your device’s installation restrictions.");
        }
    }

    private void openSettings() {
        try {
            awaitingPermission = true;
            activity.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + activity.getPackageName())));
        } catch (RuntimeException failure) {
            awaitingPermission = false;
            showError("Open Android settings and allow Unbound to install unknown apps, then try again.");
        }
    }

    private void showError(String message) {
        dialog = new AlertDialog.Builder(activity).setTitle("Update unavailable").setMessage(message)
                .setPositiveButton("OK", null).show();
    }
}
