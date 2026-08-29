// Copyright 2026 hustuhao
// SPDX-License-Identifier: Apache-2.0

package io.github.hustuhao.psc;

import java.lang.reflect.Constructor;
import java.lang.reflect.Method;

/** Verifies the Android 12 app_process SurfaceControl capture entry points. */
public final class SurfaceCaptureProbe {
    private SurfaceCaptureProbe() {}

    public static void main(String[] args) throws Exception {
        Class<?> surfaceControl = Class.forName("android.view.SurfaceControl");
        Method getDisplayToken = surfaceControl.getDeclaredMethod("getInternalDisplayToken");
        Object displayToken = getDisplayToken.invoke(null);
        if (displayToken == null) {
            throw new IllegalStateException("SurfaceControl returned no internal display token");
        }

        Class<?> binderClass = Class.forName("android.os.IBinder");
        Class<?> captureArgsClass =
                Class.forName("android.view.SurfaceControl$DisplayCaptureArgs");
        Class<?> builderClass =
                Class.forName("android.view.SurfaceControl$DisplayCaptureArgs$Builder");
        Constructor<?> builderConstructor = builderClass.getDeclaredConstructor(binderClass);
        Object builder = builderConstructor.newInstance(displayToken);
        Object captureArgs = builderClass.getDeclaredMethod("build").invoke(builder);

        Method captureDisplay =
                surfaceControl.getDeclaredMethod("captureDisplay", captureArgsClass);
        Object screenshot = captureDisplay.invoke(null, captureArgs);
        if (screenshot == null) {
            throw new IllegalStateException("SurfaceControl capture returned null");
        }

        Object hardwareBuffer = screenshot.getClass()
                .getDeclaredMethod("getHardwareBuffer")
                .invoke(screenshot);
        if (hardwareBuffer == null) {
            throw new IllegalStateException("capture returned no HardwareBuffer");
        }

        Class<?> hardwareBufferClass = Class.forName("android.hardware.HardwareBuffer");
        int width = (Integer) hardwareBufferClass.getDeclaredMethod("getWidth")
                .invoke(hardwareBuffer);
        int height = (Integer) hardwareBufferClass.getDeclaredMethod("getHeight")
                .invoke(hardwareBuffer);
        int format = (Integer) hardwareBufferClass.getDeclaredMethod("getFormat")
                .invoke(hardwareBuffer);
        int layers = (Integer) hardwareBufferClass.getDeclaredMethod("getLayers")
                .invoke(hardwareBuffer);
        System.out.println("capture_ok width=" + width + " height=" + height
                + " format=" + format + " layers=" + layers);
        hardwareBufferClass.getDeclaredMethod("close").invoke(hardwareBuffer);
    }
}
