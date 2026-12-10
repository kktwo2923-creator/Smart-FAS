package android.app;

import android.os.Binder;
import android.os.IBinder;
import android.os.IInterface;
import android.os.RemoteException;

/** Compile-only type shape from AOSP ITransientNotificationCallback.aidl.
 * Excluded from the DEX: ART must load the real framework Stub. */
public interface ITransientNotificationCallback extends IInterface {
    void onToastShown() throws RemoteException;
    void onToastHidden() throws RemoteException;

    abstract class Stub extends Binder implements ITransientNotificationCallback {
        @Override public IBinder asBinder() { return this; }
    }
}
