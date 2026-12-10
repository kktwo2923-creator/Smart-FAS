package smartfas.notify;

import android.app.ITransientNotificationCallback;
import android.os.IBinder;

/** Tests method selection and arguments on fake local methods, no Binder/device calls. */
public final class SignatureTest {
    public static class Legacy {
        int calls;
        public void enqueueTextToast(String pkg, IBinder token, CharSequence text, int duration,
                int display, ITransientNotificationCallback callback) {
            check(pkg, text, duration, false, display);
            ++calls;
        }
        public void cancelToast(String pkg, IBinder token) { throw new AssertionError(); }
    }

    public static class UiVoid extends Legacy {
        public void enqueueTextToast(String pkg, IBinder token, CharSequence text, int duration,
                boolean ui, int display, ITransientNotificationCallback callback) {
            check(pkg, text, duration, ui, display);
            ++calls;
        }
    }

    public static class UiBool extends Legacy {
        boolean accepted;
        public boolean enqueueTextToast(String pkg, IBinder token, CharSequence text, int duration,
                boolean ui, int display, ITransientNotificationCallback callback) {
            check(pkg, text, duration, ui, display);
            ++calls;
            return accepted;
        }
    }

    public static class Bad extends Legacy {
        public int enqueueTextToast(String pkg, IBinder token, CharSequence text, int duration,
                boolean ui, int display, ITransientNotificationCallback callback) {
            throw new AssertionError();
        }
    }

    static void check(String pkg, CharSequence text, int duration, boolean ui, int display) {
        if (!"root".equals(pkg) || !"FAS 已生效".contentEquals(text) || duration != 0 || ui || display != 0) {
            throw new AssertionError("Unexpected Toast arguments");
        }
    }

    static RootToast.Api open(Legacy s, String expected) throws ReflectiveOperationException {
        RootToast.Api api = new RootToast.Api(s, s.getClass(), ITransientNotificationCallback.class);
        if (!expected.equals(api.signature()) || s.calls != 0) throw new AssertionError("Probe posted");
        return api;
    }

    public static void main(String[] args) throws ReflectiveOperationException {
        Legacy legacy = new Legacy();
        if (!open(legacy, "legacy_void").post(null, null) || legacy.calls != 1) throw new AssertionError();
        UiVoid voidService = new UiVoid();
        if (!open(voidService, "ui_void").post(null, null) || voidService.calls != 1) throw new AssertionError();
        UiBool boolService = new UiBool();
        RootToast.Api api = open(boolService, "ui_bool");
        if (api.post(null, null) || boolService.calls != 1) throw new AssertionError();
        boolService.accepted = true;
        if (!api.post(null, null) || boolService.calls != 2) throw new AssertionError();
        try {
            open(new Bad(), "none");
            throw new AssertionError("Unexpected signature accepted");
        } catch (NoSuchMethodException expected) {
            // Fail closed before calling a mismatched signature.
        }
        System.out.println("PASS: Android 11–17 signatures, root-only arguments, boolean reject, no probe enqueue");
    }
}
