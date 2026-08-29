// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

package io.github.hustuhao.psc;

import java.lang.reflect.Constructor;
import java.lang.reflect.Method;

/** Android 12 app_process entry point backed by SurfaceControl and AHardwareBuffer. */
public final class PersistentScreenCapture {
    private static final Method CAPTURE_DISPLAY;
    private static final Method GET_HARDWARE_BUFFER;
    private static final Object CAPTURE_ARGS;

    static {
        try {
            Class<?> surfaceControl = Class.forName("android.view.SurfaceControl");
            Method getDisplayToken =
                    surfaceControl.getDeclaredMethod("getInternalDisplayToken");
            Object displayToken = getDisplayToken.invoke(null);
            if (displayToken == null) {
                throw new IllegalStateException("SurfaceControl returned no display token");
            }

            Class<?> binderClass = Class.forName("android.os.IBinder");
            Class<?> captureArgsClass =
                    Class.forName("android.view.SurfaceControl$DisplayCaptureArgs");
            Class<?> builderClass =
                    Class.forName("android.view.SurfaceControl$DisplayCaptureArgs$Builder");
            Constructor<?> builderConstructor =
                    builderClass.getDeclaredConstructor(binderClass);
            Object builder = builderConstructor.newInstance(displayToken);
            CAPTURE_ARGS = builderClass.getDeclaredMethod("build").invoke(builder);
            CAPTURE_DISPLAY =
                    surfaceControl.getDeclaredMethod("captureDisplay", captureArgsClass);

            Class<?> screenshotClass =
                    Class.forName("android.view.SurfaceControl$ScreenshotHardwareBuffer");
            GET_HARDWARE_BUFFER = screenshotClass.getDeclaredMethod("getHardwareBuffer");
        } catch (ReflectiveOperationException exception) {
            throw new ExceptionInInitializerError(exception);
        }
    }

    private PersistentScreenCapture() {}

    private static Object captureHardwareBuffer() throws ReflectiveOperationException {
        Object screenshot = CAPTURE_DISPLAY.invoke(null, CAPTURE_ARGS);
        if (screenshot == null) {
            throw new IllegalStateException("SurfaceControl capture returned null");
        }
        Object buffer = GET_HARDWARE_BUFFER.invoke(screenshot);
        if (buffer == null) {
            throw new IllegalStateException("capture returned no HardwareBuffer");
        }
        return buffer;
    }

    private static native int nativeRun(String[] args);

    public static void main(String[] args) {
        String library = System.getenv("PSC_NATIVE_LIBRARY");
        if (library == null || library.isEmpty()) {
            throw new IllegalArgumentException("PSC_NATIVE_LIBRARY is required");
        }
        System.load(library);
        int status = nativeRun(args);
        if (status != 0) {
            System.exit(status);
        }
    }
}
