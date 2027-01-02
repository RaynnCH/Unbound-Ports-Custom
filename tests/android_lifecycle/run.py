"""Exercise the production destroy callback against Android/SDL lifecycle events."""
import argparse
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--scratch', type=Path, required=True)
args = parser.parse_args()
args.scratch.mkdir(parents=True, exist_ok=True)
root = Path(__file__).resolve().parents[2]
source = (root / 'Android/app/src/main/java/com/dishii/soh/MainActivity.java').read_text()
start = source.index('    protected void onDestroy() {')
end = source.index('\n    @Override', start)
callback = source[start:end]
harness = r'''
import java.util.ArrayList;
import java.util.List;
class Events {
    static final List<String> values = new ArrayList<>();
}
class android {
    static class os {
        static class Process {
            static int myPid() { return 42; }
            static void killProcess(int pid) {
                if (pid != 42 || !Events.values.contains("native-shutdown-complete"))
                    throw new AssertionError("Process ended before native shutdown");
                Events.values.add("exit-process");
            }
        }
    }
}
class NativeActivity {
    boolean finishing, changing, failShutdown;
    boolean isFinishing() { return finishing; }
    boolean isChangingConfigurations() { return changing; }
    protected void onDestroy() {
        Events.values.add("native-shutdown-start");
        if (failShutdown) throw new IllegalStateException("shutdown incomplete");
        Events.values.add("native-shutdown-complete");
    }
}
class Harness extends NativeActivity {
    final AutoCloseableUpdate appUpdate = new AutoCloseableUpdate();
    static class AutoCloseableUpdate {
        void close() { Events.values.add("close-update"); }
    }
    static class DualScreen {
        void pause() { Events.values.add("pause-display"); }
    }
    static class SetupGate {
        void close() { Events.values.add("close-setup"); }
    }
    DualScreen dualScreen = new DualScreen();
    SetupGate activitySetupGate = new SetupGate();
CALLBACK
    static void check(boolean finishing, boolean changing, boolean fail, boolean display,
                      String... expected) {
        Harness activity = new Harness();
        activity.finishing = finishing;
        activity.changing = changing;
        activity.failShutdown = fail;
        if (!display) activity.dualScreen = null;
        Events.values.clear();
        try { activity.onDestroy(); }
        catch (IllegalStateException e) { if (!fail) throw e; }
        if (!Events.values.equals(List.of(expected)))
            throw new AssertionError(Events.values.toString());
    }
    public static void main(String[] args) {
        check(true, false, false, true, "pause-display", "close-update", "close-setup",
              "native-shutdown-start", "native-shutdown-complete", "exit-process");
        check(true, false, false, false, "close-update", "close-setup", "native-shutdown-start",
              "native-shutdown-complete", "exit-process");
        check(false, false, false, true, "pause-display", "close-update", "close-setup",
              "native-shutdown-start", "native-shutdown-complete");
        check(true, true, false, true, "pause-display", "close-update", "close-setup",
              "native-shutdown-start", "native-shutdown-complete");
        check(false, true, false, true, "pause-display", "close-update", "close-setup",
              "native-shutdown-start", "native-shutdown-complete");
        check(true, false, true, true, "pause-display", "close-update", "close-setup", "native-shutdown-start");
        System.out.println("PASS: exit waits for native shutdown; recreation and background state preserved");
    }
}
'''.replace('CALLBACK', callback)
java = args.scratch / 'Harness.java'
java.write_text(harness)
subprocess.run(['javac', '-d', str(args.scratch), str(java)], check=True)
subprocess.run(['java', '-cp', str(args.scratch), 'Harness'], check=True)
