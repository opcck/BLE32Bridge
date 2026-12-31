package com.ble32.bridge;

import android.Manifest;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.widget.Button;
import android.widget.ScrollView;
import android.widget.TextView;

import androidx.appcompat.app.AppCompatActivity;

public class MainActivity extends AppCompatActivity {
    private TextView tvStatus;
    private Button btnToggle;
    private TextView tvLog;
    private ScrollView svLog;

    private final BroadcastReceiver receiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            String act = intent.getAction();
            if (BridgeService.ACTION_LOG.equals(act)) {
                String line = intent.getStringExtra(BridgeService.EXTRA_LINE);
                if (line != null) {
                    tvLog.append(line + "\n");
                    svLog.post(() -> svLog.fullScroll(ScrollView.FOCUS_DOWN));
                }
            } else if (BridgeService.ACTION_STATE.equals(act)) {
                updateUi(intent.getBooleanExtra(BridgeService.EXTRA_RUNNING, false));
            }
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);

        tvStatus = findViewById(R.id.tvStatus);
        btnToggle = findViewById(R.id.btnToggle);
        tvLog = findViewById(R.id.tvLog);
        svLog = findViewById(R.id.svLog);
        Button btnClear = findViewById(R.id.btnClear);

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            if (checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 100);
            }
        }

        btnToggle.setOnClickListener(v -> {
            Intent svc = new Intent(this, BridgeService.class);
            if (BridgeService.isRunning) {
                svc.setAction(BridgeService.ACTION_STOP);
                startService(svc);
            } else {
                svc.setAction(BridgeService.ACTION_START);
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    startForegroundService(svc);
                } else {
                    startService(svc);
                }
            }
        });

        btnClear.setOnClickListener(v -> {
            BridgeService.clearLogHistory();
            tvLog.setText("");
        });

        tvLog.setText(BridgeService.getLogHistory());
        updateUi(BridgeService.isRunning);
    }

    @Override
    protected void onResume() {
        super.onResume();
        IntentFilter filter = new IntentFilter();
        filter.addAction(BridgeService.ACTION_LOG);
        filter.addAction(BridgeService.ACTION_STATE);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(receiver, filter);
        }
        tvLog.setText(BridgeService.getLogHistory());
        updateUi(BridgeService.isRunning);
    }

    @Override
    protected void onPause() {
        super.onPause();
        unregisterReceiver(receiver);
    }

    private void updateUi(boolean running) {
        if (running) {
            tvStatus.setText("状态：运行中（已接管 BLE-3-2 触摸手势）");
            tvStatus.setTextColor(0xFF1B8A5A);
            btnToggle.setText("停止接管");
            btnToggle.setBackgroundColor(0xFFD93025);
        } else {
            tvStatus.setText("状态：已停止（遥控器保持出厂默认）");
            tvStatus.setTextColor(0xFF5F6368);
            btnToggle.setText("开启接管（申请 Root 授权）");
            btnToggle.setBackgroundColor(0xFF1A73E8);
        }
    }
}
