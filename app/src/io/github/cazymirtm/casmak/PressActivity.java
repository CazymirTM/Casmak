package io.github.cazymirtm.casmak;

import android.app.Activity;
import android.os.Bundle;
import android.widget.Toast;
import java.io.IOException;
import org.json.JSONException;
import org.json.JSONObject;

/** A shortcut on the home screen: presses its row, says what came of it, and is gone. Nothing of it can be seen. */
public final class PressActivity extends Activity {
    static final String PATH = "path";
    static final String ROW = "row";
    static final String LABEL = "label";

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        String path = getIntent().getStringExtra(PATH);
        String row = getIntent().getStringExtra(ROW);
        String label = getIntent().getStringExtra(LABEL);
        if (saved != null || path == null || row == null) {
            finish(); /* it did its work before the phone was turned */
            return;
        }
        /* It stays until the answer is there, as Android stops an app that has nothing on the screen. */
        new Thread(() -> {
            String result = press(path, row, label);
            runOnUiThread(() -> {
                Toast.makeText(getApplicationContext(), result, Toast.LENGTH_SHORT).show();
                finish();
            });
        }).start();
    }

    private String press(String path, String row, String label) {
        try {
            String address = Ps5.find(this);
            return address == null ? getString(R.string.no_answer) : textFor(Ps5.press(address, path, row), label);
        } catch (IOException | JSONException e) {
            return getString(R.string.no_answer);
        }
    }

    private String textFor(JSONObject answer, String label) {
        String message = answer.optString("message");
        if (!message.isEmpty()) {
            return message;
        }
        JSONObject row = answer.optJSONObject("row");
        Object value = row == null ? null : row.opt("value");
        if (value instanceof Boolean) {
            return getString((Boolean) value ? R.string.state_on : R.string.state_off, label);
        }
        return getString(R.string.state_done, label);
    }
}
