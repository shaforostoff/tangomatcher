package ua.net.program.tangoprojector;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Bitmap;
import android.os.Build;
import android.os.Bundle;
import android.text.InputType;
import android.view.View;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.FrameLayout;

import java.util.ArrayList;
import java.util.List;

/** Tango Projector: shows what foobar2000 plays, full screen. */
public final class MainActivity extends Activity implements Client.Listener {
    private final Client client = new Client(this);
    private Stage stage;
    private boolean hasScene;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        stage = new Stage(this);
        stage.setKeepScreenOn(true);
        stage.setOnLongClickListener(v -> { chooseAddress(); return true; });
        if (Build.VERSION.SDK_INT >= 28) {
            // Also beside the camera; from Android 15 on it is so anyway.
            WindowManager.LayoutParams p = getWindow().getAttributes();
            p.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(p);
        }
        setContentView(stage);
    }

    @Override
    protected void onStart() {
        super.onStart();
        connect();
    }

    @Override
    protected void onStop() {
        client.stop();
        super.onStop();
    }

    /** The bars come back with every dialog. */
    @Override
    @SuppressWarnings("deprecation")   // its replacement needs Android 11
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) {
            stage.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }

    // --- the connection

    private void connect() {
        if (!hasScene) onSearching(false);
        client.start(address());
    }

    @Override
    public void onState(State state, Bitmap picture) {
        hasScene = true;
        stage.show(state, picture);
    }

    /** When the connection is lost the last scene stays: the dancers need not know. */
    @Override
    public void onSearching(boolean several) {
        if (hasScene) return;
        stage.show(several ? "Several computers play music here\nTouch and hold to choose one"
                : "Looking for foobar2000\u2026\nTouch and hold to enter its address");
    }

    private String address() { return getPreferences(MODE_PRIVATE).getString("address", ""); }

    private void setAddress(String address) {
        getPreferences(MODE_PRIVATE).edit().putString("address", address).apply();
        connect();
    }

    private void chooseAddress() {
        new Thread(() -> {
            List<Client.Endpoint> found = Client.discover(400);
            runOnUiThread(() -> { if (!isFinishing() && !isDestroyed()) chooseAddress(found); });
        }).start();
    }

    private void chooseAddress(List<Client.Endpoint> found) {
        String current = address();
        List<String> names = new ArrayList<>();
        names.add("Automatic");
        int checked = current.isEmpty() ? 0 : found.size() + 1;
        for (Client.Endpoint e : found) {
            if (e.address.equals(current)) checked = names.size();
            names.add(e.name + " (" + e.address + ")");
        }
        names.add(checked > found.size() ? "Address: " + current + "\u2026" : "Address\u2026");
        new AlertDialog.Builder(this)
                .setTitle("Connect to")
                .setSingleChoiceItems(names.toArray(new String[0]), checked, (dialog, i) -> {
                    dialog.dismiss();
                    if (i > found.size()) askAddress();
                    else setAddress(i == 0 ? "" : found.get(i - 1).address);
                })
                .show();
    }

    private void askAddress() {
        EditText field = new EditText(this);
        field.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        field.setText(address());
        field.setContentDescription("Address");
        FrameLayout frame = new FrameLayout(this);
        int margin = Math.round(20 * getResources().getDisplayMetrics().density);
        frame.setPadding(margin, 0, margin, 0);
        frame.addView(field);
        new AlertDialog.Builder(this)
                .setTitle("Address of the computer with foobar2000")
                .setMessage("As Connection info in foobar2000 shows it. Empty to find it automatically.")
                .setView(frame)
                .setPositiveButton(android.R.string.ok, (dialog, which) -> setAddress(field.getText().toString().trim()))
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }
}
