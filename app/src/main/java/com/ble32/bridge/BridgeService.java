package com.ble32.bridge;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;

import java.io.BufferedReader;
import java.io.File;
import java.io.InputStreamReader;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

public class BridgeService extends Service {
    public static final String ACTION_START = "com.ble32.bridge.START";
    public static final String ACTION_STOP = "com.ble32.bridge.STOP";
    public static final String ACTION_LOG = "com.ble32.bridge.LOG";
    public static final String ACTION_STATE = "com.ble32.bridge.STATE";
    public static final String EXTRA_LINE = "line";
    public static final String EXTRA_RUNNING = "running";

    private static final String CHANNEL_ID = "ble32_bridge_channel";
    private static final int NOTIF_ID = 1001;

    public static volatile boolean isRunning = false;
    private static final StringBuilder logBuffer = new StringBuilder();

    private Process suProcess;
    private Thread workerThread;

    public static synchronized String getLogHistory() {
        return logBuffer.toString();
    }

    public static synchronized void clearLogHistory() {
        logBuffer.setLength(0);
    }

    private void appendLog(String msg) {
        String time = new SimpleDateFormat("HH:mm:ss", Locale.getDefault()).format(new Date());
        String line = "[" + time + "] " + msg;
        synchronized (BridgeService.class) {
            if (logBuffer.length() > 16000) {
                logBuffer.delete(0, 8000);
            }
            logBuffer.append(line).append("\n");
        }
        Intent i = new Intent(ACTION_LOG);
        i.setPackage(getPackageName());
        i.putExtra(EXTRA_LINE, line);
        sendBroadcast(i);
    }

    private void broadcastState(boolean running) {
        isRunning = running;
        Intent i = new Intent(ACTION_STATE);
        i.setPackage(getPackageName());
        i.putExtra(EXTRA_RUNNING, running);
        sendBroadcast(i);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent != null ? intent.getAction() : ACTION_START;
        if (ACTION_STOP.equals(action)) {
            stopEngine();
            stopSelf();
            return START_NOT_STICKY;
        }

        startForegroundCompat();
        if (!isRunning) {
            startEngine();
        }
        return START_STICKY;
    }

    private void startForegroundCompat() {
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationChannel ch = new NotificationChannel(
                    CHANNEL_ID, "BLE-3-2 虚拟按键桥接", NotificationManager.IMPORTANCE_LOW);
            nm.createNotificationChannel(ch);
        }

        Intent openIntent = new Intent(this, MainActivity.class);
        PendingIntent pi = PendingIntent.getActivity(
                this, 0, openIntent, PendingIntent.FLAG_IMMUTABLE);

        Notification.Builder nb = Build.VERSION.SDK_INT >= Build.VERSION_CODES.O
                ? new Notification.Builder(this, CHANNEL_ID)
                : new Notification.Builder(this);

        Notification notif = nb
                .setContentTitle("BLE-3-2 按键桥接运行中")
                .setContentText("正在拦截触摸手势并转为标准虚拟按键 (BUTTON_1~5)")
                .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
                .setContentIntent(pi)
                .setOngoing(true)
                .build();

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            startForeground(NOTIF_ID, notif, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        } else {
            startForeground(NOTIF_ID, notif);
        }
    }

    private void startEngine() {
        broadcastState(true);
        workerThread = new Thread(() -> {
            String binPath = getApplicationInfo().nativeLibraryDir + "/libble32bridge.so";
            File bin = new File(binPath);
            if (!bin.exists()) {
                appendLog("[错误] 未找到原生引擎文件: " + binPath);
                broadcastState(false);
                stopSelf();
                return;
            }

            appendLog("正在申请 Root (Magisk) 授权并启动引擎...");
            try {
                // 先清理可能残留的旧进程
                Runtime.getRuntime().exec(new String[]{"su", "-c", "pkill -f libble32bridge.so"}).waitFor();
            } catch (Exception ignored) {
            }

            try {
                ProcessBuilder pb = new ProcessBuilder("su", "-c", "exec \"" + binPath + "\"");
                pb.redirectErrorStream(true);
                suProcess = pb.start();

                try (BufferedReader br = new BufferedReader(new InputStreamReader(suProcess.getInputStream()))) {
                    String line;
                    while ((line = br.readLine()) != null) {
                        appendLog(line);
                    }
                }
                int code = suProcess.waitFor();
                appendLog("引擎进程已退出 (code=" + code + ")");
            } catch (Exception e) {
                appendLog("[异常] 启动失败: " + e.getMessage());
            } finally {
                suProcess = null;
                broadcastState(false);
                stopForeground(true);
                stopSelf();
            }
        });
        workerThread.start();
    }

    private void stopEngine() {
        appendLog("正在停止接管并恢复遥控器默认功能...");
        try {
            Runtime.getRuntime().exec(new String[]{"su", "-c", "pkill -TERM -f libble32bridge.so"});
        } catch (Exception ignored) {
        }
        if (suProcess != null) {
            suProcess.destroy();
            suProcess = null;
        }
        broadcastState(false);
        stopForeground(true);
    }

    @Override
    public void onDestroy() {
        if (isRunning) {
            stopEngine();
        }
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
