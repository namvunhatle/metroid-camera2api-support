/*
 * Camera Aux Unlock - LSPlant callback.
 *
 * This class is compiled to a small dex in CI (javac + d8) and loaded with
 * InMemoryDexClassLoader in each app process. LSPlant invokes callback() for
 * android.hardware.camera2.CameraManager.getCameraIdList().
 *
 * The callback calls the original method through the backup Method that LSPlant
 * returned, then moves the logical multi-camera (the camera whose
 * getPhysicalCameraIds() has more than one entry) to the front. IDs are not
 * remapped or hidden, and the list is left untouched when no logical camera is
 * found.
 *
 * Only java.base APIs are used on purpose: the class is compiled without
 * android.jar and Android logging is reached through reflection.
 */
package dev.cameraaux;

import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.Set;

public final class CameraIdListHook {
    /** Set by native code after lsplant::Hook() returns the backup method. */
    public Method backup;

    private volatile Method physicalIds;
    private volatile String logicalId;
    private static volatile boolean warnedNoLogical;
    private static volatile boolean warnedNoPhysicalApi;
    private static volatile boolean loggedReorder;

    public Object callback(Object[] args) throws Throwable {
        Object self = args != null && args.length > 0 ? args[0] : null;
        Object result;
        try {
            // Method.invoke(Object, Object...) needs the receiver (or null for
            // a static target); getCameraIdList() takes no further arguments.
            result = backup.invoke(self);
        } catch (InvocationTargetException e) {
            // Preserve the original observable behaviour.
            throw e.getCause();
        }
        if (self == null) return result;

        if (!(result instanceof String[])) {
            return result;
        }
        String[] ids = (String[]) result;
        if (ids.length < 2) {
            return ids;
        }

        Object manager = self;
        Method physical = physicalIds;
        if (physical == null) {
            try {
                physical = manager.getClass().getMethod("getPhysicalCameraIds", String.class);
                physicalIds = physical;
            } catch (Throwable t) {
                if (!warnedNoPhysicalApi) {
                    warnedNoPhysicalApi = true;
                    log("getPhysicalCameraIds unavailable: " + t);
                }
                return ids;
            }
        }

        int logical = -1;
        String cached = logicalId;
        if (cached != null) {
            for (int i = 0; i < ids.length; i++) {
                if (cached.equals(ids[i])) {
                    logical = i;
                    break;
                }
            }
        }
        if (logical < 0) {
            for (int i = 0; i < ids.length; i++) {
                try {
                    Object value = physical.invoke(manager, ids[i]);
                    if (value instanceof Set && ((Set<?>) value).size() > 1) {
                        logical = i;
                        logicalId = ids[i];
                        break;
                    }
                } catch (Throwable ignored) {
                    // A single camera may reject the query; keep looking.
                }
            }
        }

        // Already first, or nothing looks like a logical multi-camera.
        if (logical <= 0) {
            if (logical < 0 && !warnedNoLogical) {
                warnedNoLogical = true;
                log("no logical multi-camera in " + join(ids));
            }
            return ids;
        }

        String[] reordered = new String[ids.length];
        reordered[0] = ids[logical];
        int out = 1;
        for (int i = 0; i < ids.length; i++) {
            if (i != logical) reordered[out++] = ids[i];
        }
        if (!loggedReorder) {
            loggedReorder = true;
            log("reordered camera list: " + join(reordered));
        }
        return reordered;
    }

    private static String join(String[] ids) {
        StringBuilder builder = new StringBuilder();
        for (int i = 0; i < ids.length; i++) {
            if (i != 0) builder.append(',');
            builder.append(ids[i]);
        }
        return builder.toString();
    }

    private static void log(String message) {
        try {
            Class<?> log = Class.forName("android.util.Log");
            Method i = log.getMethod("i", String.class, String.class);
            i.invoke(null, "CameraAuxUnlock", message);
        } catch (Throwable ignored) {
            // Logging must never break the camera call.
        }
    }
}
