package studio.fixture.hello;

import android.app.Activity;
import android.os.Bundle;
import android.view.View;
import android.widget.TextView;

public final class MainActivity extends Activity implements View.OnClickListener {
    private static final String STATE_KEY = "tap_count";
    private int taps;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.main);
        findViewById(R.id.tap).setOnClickListener(this);
        if (state != null) {
            taps = state.getInt(STATE_KEY);
            updateMessage();
        }
    }

    @Override
    public void onClick(View view) {
        taps++;
        updateMessage();
    }

    private void updateMessage() {
        TextView message = findViewById(R.id.message);
        if (taps > 0) message.setText(getString(R.string.count, taps));
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        state.putInt(STATE_KEY, taps);
        super.onSaveInstanceState(state);
    }
}
