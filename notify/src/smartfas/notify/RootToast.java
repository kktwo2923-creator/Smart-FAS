package smartfas.notify;

import android.app.ITransientNotificationCallback;
import android.os.Binder;
import android.os.Build;
import android.os.IBinder;
import android.os.Process;
import android.os.SystemClock;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructPollfd;
import android.view.Display;
import android.widget.Toast;
import java.io.FileDescriptor;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

/** Standalone app_process main; no Activity, package impersonation or overlay code. */
public final class RootToast {
    private static final String ROOT_PKG = "root"; // AOSP NMS's UID 0 pseudo-package.
    private static final String TEXT = "FAS 已生效";
    private static final String INTERFACE = "android.app.INotificationManager";
    private static final long SHOW_WAIT_MS = 1_500;
    private static final long HIDE_WAIT_MS = 4_000;

    static final class Signal extends ITransientNotificationCallback.Stub {
        volatile boolean shown;
        volatile boolean hidden;
        @Override public void onToastShown() { shown = true; }
        @Override public void onToastHidden() { hidden = true; }
    }

    /** Stdin is an empty, read-only lifetime pipe. No bytes are expected. */
    private static final class Lease {
        private static final int POLL_MS = 25;
        private final StructPollfd fd = new StructPollfd();
        private final StructPollfd[] fds = {fd};

        Lease() throws ErrnoException, NoticeError {
            fd.fd = FileDescriptor.in;
            if (!OsConstants.S_ISFIFO(Os.fstat(fd.fd).st_mode)) {
                throw new NoticeError("stdin_not_pipe");
            }
            fd.events = (short) OsConstants.POLLIN;
        }

        void requireOpen(int timeoutMs) throws ErrnoException, NoticeError {
            fd.revents = 0;
            if (Os.poll(fds, timeoutMs) <= 0) return;
            int events = fd.revents;
            if ((events & OsConstants.POLLHUP) != 0) throw new NoticeError("lease_closed");
            // POLLIN means unexpected data; errors and invalid fds also fail closed.
            if (events != 0) throw new NoticeError("lease_invalid");
        }

        void await(Signal signal, boolean show, long timeoutMs) throws ErrnoException, NoticeError {
            long end = SystemClock.elapsedRealtime() + timeoutMs;
            while (!(show ? signal.shown : signal.hidden)) {
                long remaining = end - SystemClock.elapsedRealtime();
                if (remaining <= 0) {
                    throw new NoticeError(show ? "shown_callback_timeout" : "hidden_callback_timeout");
                }
                requireOpen((int) Math.min(remaining, POLL_MS));
            }
        }
    }

    static final class NoticeError extends Exception {
        private static final long serialVersionUID = 1L;
        NoticeError(String code) { super(code); }
    }

    static final class Api {
        final Object service;
        final Method enqueue, cancel;
        final boolean uiArg, resultArg;

        Api(Object service, Class<?> iface, Class<?> callback) throws ReflectiveOperationException {
            this.service = service;
            Method method;
            boolean ui = true;
            try {
                method = iface.getMethod("enqueueTextToast", String.class, IBinder.class,
                        CharSequence.class, int.class, boolean.class, int.class, callback);
            } catch (NoSuchMethodException noUiArg) {
                ui = false;
                method = iface.getMethod("enqueueTextToast", String.class, IBinder.class,
                        CharSequence.class, int.class, int.class, callback);
            }
            Class<?> ret = method.getReturnType();
            if (ret != boolean.class && ret != void.class) {
                throw new NoSuchMethodException("enqueueTextToast return type");
            }
            enqueue = method;
            uiArg = ui;
            resultArg = ret == boolean.class;
            cancel = iface.getMethod("cancelToast", String.class, IBinder.class);
        }

        static Api connect() throws ReflectiveOperationException, android.os.RemoteException,
                NoticeError {
            if (Process.myUid() != 0) throw new NoticeError("not_root");
            int sdk = Build.VERSION.SDK_INT;
            if (sdk < 30 || sdk > 37) throw new NoticeError("unsupported_sdk");
            Class<?> am = Class.forName("android.app.ActivityManager");
            if (!Integer.valueOf(0).equals(am.getMethod("getCurrentUser").invoke(null))) {
                throw new NoticeError("not_user_0");
            }
            Class<?> sm = Class.forName("android.os.ServiceManager");
            IBinder binder = (IBinder) sm.getMethod("getService", String.class)
                    .invoke(null, "notification");
            if (binder == null || !binder.pingBinder() || !INTERFACE.equals(binder.getInterfaceDescriptor())) {
                throw new NoticeError("notification_service_unavailable");
            }
            Class<?> iface = Class.forName(INTERFACE);
            Object service = Class.forName(INTERFACE + "$Stub").getMethod("asInterface", IBinder.class)
                    .invoke(null, binder);
            if (service == null || !iface.isInstance(service)) {
                throw new NoticeError("notification_interface_unavailable");
            }
            return new Api(service, iface, Class.forName("android.app.ITransientNotificationCallback"));
        }

        boolean post(IBinder token, Signal cb) throws ReflectiveOperationException {
            Object answer = uiArg
                    ? enqueue.invoke(service, ROOT_PKG, token, TEXT, Toast.LENGTH_SHORT,
                            false, Display.DEFAULT_DISPLAY, cb)
                    : enqueue.invoke(service, ROOT_PKG, token, TEXT, Toast.LENGTH_SHORT,
                            Display.DEFAULT_DISPLAY, cb);
            return !resultArg || Boolean.TRUE.equals(answer);
        }

        String signature() { return (uiArg ? "ui" : "legacy") + "_" + (resultArg ? "bool" : "void"); }
    }

    private static void line(String msg) {
        System.out.println(msg);
        System.out.flush();
    }

    private static void post(Api api, Signal cb, Lease lease)
            throws ReflectiveOperationException, ErrnoException, NoticeError {
        Binder token = new Binder();
        lease.requireOpen(0); // No request has been made yet.
        boolean possiblyQueued = true;
        try {
            if (!api.post(token, cb)) {
                possiblyQueued = false;
                throw new NoticeError("service_rejected");
            }
            line(api.resultArg ? "ACK queued" : "ACK submitted_legacy");
            lease.await(cb, true, SHOW_WAIT_MS);
            line("ACK shown_callback");
            lease.await(cb, false, HIDE_WAIT_MS);
            line("OK hidden_callback");
        } finally {
            if (possiblyQueued && !cb.hidden) {
                // This token belongs only to this request, including in-flight/EOF races.
                try {
                    api.cancel.invoke(api.service, ROOT_PKG, token);
                    line("ACK cancel_requested");
                } catch (ReflectiveOperationException | RuntimeException | LinkageError e) {
                    line("ACK cancel_unknown");
                }
            }
        }
    }

    static int run(String[] args) {
        if (args.length != 1 || (!"check".equals(args[0]) && !"post".equals(args[0]))) {
            line("ERR usage");
            return 2;
        }
        try {
            Api api = Api.connect();
            Signal signal = new Signal();  // Also verify linkage in check; no enqueue or cancel.
            if ("check".equals(args[0])) {
                line("OK ready sdk=" + Build.VERSION.SDK_INT + " signature=" + api.signature());
            } else {
                post(api, signal, new Lease());
            }
            return 0;
        } catch (NoticeError e) {
            line("ERR " + e.getMessage());
        } catch (InvocationTargetException e) {
            Throwable cause = e.getCause();
            line("ERR framework_call " + (cause == null ? "unknown" : cause.getClass().getSimpleName()));
        } catch (ErrnoException e) {
            line("ERR lease_io " + e.errno);
        } catch (ReflectiveOperationException | android.os.RemoteException | RuntimeException | LinkageError e) {
            line("ERR framework_unavailable " + e.getClass().getSimpleName());
        }
        return 1;
    }

    public static void main(String[] args) {
        System.exit(run(args));
    }
}
