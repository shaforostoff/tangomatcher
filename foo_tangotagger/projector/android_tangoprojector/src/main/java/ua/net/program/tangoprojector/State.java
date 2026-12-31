package ua.net.program.tangoprojector;

import android.os.SystemClock;

import org.json.JSONException;
import org.json.JSONObject;

/** What to show; see ../core/state.h. */
final class State {
    final String orchestra, cantor, tandas, lyrics;
    String picture;   // emptied when it could not be had
    final double length;
    final boolean playing, textOnTop;
    private final double position;
    private final long received = SystemClock.elapsedRealtime();   // when `position` was right

    State(String json) throws JSONException {
        JSONObject o = new JSONObject(json);
        orchestra = o.optString("orchestra");
        cantor = o.optString("cantor");
        tandas = o.optString("tandas");
        picture = o.optString("picture");
        lyrics = o.optString("lyrics");
        position = o.optDouble("position", 0);
        length = o.optDouble("length", 0);
        playing = o.optBoolean("playing");
        textOnTop = o.optBoolean("text_on_top");
    }

    /** Where the track is now, in seconds. */
    double positionNow() {
        return position + (playing ? (SystemClock.elapsedRealtime() - received) / 1000.0 : 0);
    }

    /** Looks the same, apart from where the track is. */
    boolean sameScene(State o) {
        return orchestra.equals(o.orchestra) && cantor.equals(o.cantor) && tandas.equals(o.tandas)
                && picture.equals(o.picture) && lyrics.equals(o.lyrics)
                && textOnTop == o.textOnTop;
    }
}
