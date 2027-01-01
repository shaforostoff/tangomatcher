package ua.net.program.tangoprojector;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Typeface;
import android.text.Layout;
import android.text.Spannable;
import android.text.SpannableString;
import android.text.TextUtils;
import android.text.style.ForegroundColorSpan;
import android.text.style.StyleSpan;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.util.Arrays;
import java.util.List;

/** Shows the scene: the picture or the lyrics, then the orchestra, the cantor and
 *  the tandas under it, with the proportions of ../web/index.html. On a screen
 *  wider than high they are beside it: right, or left with "Text on top". */
final class Stage extends FrameLayout {
    private static final int BRIGHT = 0xffffffff, SOFT = 0xffd8d0c0, DIM = 0xff8a8478, ACCENT = 0xffffc850;
    private static final int WRAP = LayoutParams.WRAP_CONTENT, FILL = LayoutParams.MATCH_PARENT;

    private State state;
    private Bitmap picture;
    private String message;      // instead of a scene, while there is none
    private Scroller scroller;   // the lyrics, when they scroll
    private float unit;

    Stage(Context context) {
        super(context);
        setBackgroundColor(Color.BLACK);
    }

    // --- what to show

    void show(State s, Bitmap p) {
        boolean same = message == null && state != null && state.sameScene(s);
        state = s;
        if (same) {   // paused, resumed or sought
            if (scroller != null) scroller.follow(s);
            return;
        }
        message = null;
        picture = p;
        rebuild(true);
    }

    void show(String text) {
        if (text.equals(message)) return;
        message = text;
        rebuild(true);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        super.onSizeChanged(w, h, oldW, oldH);
        post(() -> rebuild(false));   // not in the middle of a layout
    }

    // --- building the scene

    private void rebuild(boolean fade) {
        if (getWidth() == 0 || getHeight() == 0 || message == null && state == null) return;
        unit = Math.min(getWidth(), getHeight()) / 100f;
        scroller = null;
        View scene = message != null ? line(message, 4, DIM, Typeface.SERIF, getWidth(), false) : scene();
        scene.setBackgroundColor(Color.BLACK);
        addView(scene, new LayoutParams(FILL, FILL));
        Runnable removeOlder = () -> { while (getChildCount() > 1 && getChildAt(0) != scene) removeViewAt(0); };
        if (fade) {
            scene.setAlpha(0);
            scene.animate().alpha(1).setDuration(700).withEndAction(removeOlder);
        } else {
            removeOlder.run();
        }
    }

    private View scene() {
        State s = state;
        boolean lyrics = !s.lyrics.isEmpty(), beside = getWidth() > getHeight();
        int edge = px(3), width = getWidth() - 2 * edge, height = getHeight() - 2 * edge;
        int textWidth = beside ? Math.round(width * (lyrics ? 0.32f : 0.4f)) : width;
        LinearLayout text = new LinearLayout(getContext());
        text.setOrientation(LinearLayout.VERTICAL);
        text.setGravity(Gravity.CENTER_VERTICAL);
        if (lyrics && !beside) {
            // One line for the names, to leave the room to the lyrics.
            add(text, line(s.cantor.isEmpty() ? s.orchestra : s.orchestra + " \u00b7 " + s.cantor, 5, BRIGHT, Typeface.SERIF, textWidth, false));
            add(text, tandas(s.tandas, 4, textWidth, false));
        } else {
            add(text, line(s.orchestra, 8, BRIGHT, Typeface.SERIF, textWidth, beside));
            add(text, line(s.cantor, 5.5f, SOFT, Typeface.SERIF, textWidth, beside));
            add(text, tandas(s.tandas, 5, textWidth, beside));
        }

        LinearLayout scene = new LinearLayout(getContext());
        LinearLayout.LayoutParams p;
        int gap = px(beside ? 3 : lyrics ? 2 : 1.5f);
        if (beside) {
            scene.setPadding(edge, edge, edge, edge);
            width -= textWidth + gap;
            p = new LinearLayout.LayoutParams(width, height);
            if (s.textOnTop) p.leftMargin = gap;
            else p.rightMargin = gap;
            scene.addView(text, new LinearLayout.LayoutParams(textWidth, FILL));
        } else {
            scene.setOrientation(LinearLayout.VERTICAL);
            scene.setPadding(edge, s.textOnTop ? px(2) : edge, edge, s.textOnTop ? edge : px(2));
            text.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY), MeasureSpec.UNSPECIFIED);
            height = getHeight() - edge - px(2) - text.getMeasuredHeight() - gap;
            p = new LinearLayout.LayoutParams(width, height);
            if (s.textOnTop) p.topMargin = gap;
            else p.bottomMargin = gap;
            scene.addView(text, new LinearLayout.LayoutParams(width, WRAP));
        }
        if (width <= 0 || height <= 0) return scene;
        View room;
        if (lyrics) {
            room = lyrics(Arrays.asList(s.lyrics.split("\n", -1)), width, height);
        } else {
            ImageView i = new ImageView(getContext());   // scales to fit by itself
            i.setImageBitmap(picture);
            room = i;
        }
        scene.addView(room, s.textOnTop ? 1 : 0, p);
        return scene;
    }

    private int px(float units) { return Math.round(units * unit); }

    private static void add(LinearLayout scene, TextView line) {
        if (line.length() > 0) scene.addView(line, new LinearLayout.LayoutParams(FILL, WRAP));
    }

    private TextView text(CharSequence text, float pixels, int color, Typeface face) {
        TextView t = new TextView(getContext());
        t.setText(text);
        t.setTextColor(color);
        t.setTypeface(face);
        t.setTextSize(TypedValue.COMPLEX_UNIT_PX, pixels);
        t.setIncludeFontPadding(false);
        return t;
    }

    /** Centred, and smaller if it is too wide; if it may wrap, only if a word is. */
    private TextView line(CharSequence text, float units, int color, Typeface face, int width, boolean wrap) {
        TextView t = text(text, units * unit, color, face);
        t.setGravity(Gravity.CENTER);
        float room = width * 0.97f, widest = 0;
        for (String part : text.toString().split(wrap ? "[ \u2002]" : "\n")) widest = Math.max(widest, Layout.getDesiredWidth(part, t.getPaint()));
        if (widest > room) t.setTextSize(TypedValue.COMPLEX_UNIT_PX, units * unit * room / widest);
        return t;
    }

    private TextView tandas(String letters, float units, int width, boolean wrap) {
        SpannableString t = new SpannableString(TextUtils.join("\u2002", letters.split("(?!^)")));
        if (t.length() > 0) {
            t.setSpan(new ForegroundColorSpan(ACCENT), t.length() - 1, t.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
            t.setSpan(new StyleSpan(Typeface.BOLD), t.length() - 1, t.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
        }
        return line(t, units, DIM, Typeface.SANS_SERIF, width, wrap);
    }

    // --- lyrics

    /** Where to break lyrics into two columns, as in ../core/lyrics.cpp. */
    static int columnBreak(List<String> lines) {
        int half = (lines.size() + 1) / 2;
        for (int away = 0; away <= lines.size() / 8 + 1; away++) {
            if (half + away < lines.size() && lines.get(half + away).isEmpty()) return half + away;
            if (half > away && half - away < lines.size() && lines.get(half - away).isEmpty()) return half - away;
        }
        return half;
    }

    private TextView block(List<String> lines, float pixels) {
        TextView t = text(TextUtils.join("\n", lines), pixels, SOFT, Typeface.SERIF);
        t.setLineSpacing(pixels * 1.25f - t.getPaint().getFontMetricsInt(null), 1);
        return t;
    }

    /** The largest text, up to 5.5 units, with which the lines fit. */
    private float largest(List<String> lines, float width, float height) {
        TextView t = block(lines, 100);
        float widest = Math.max(1, Layout.getDesiredWidth(t.getText(), t.getPaint()));
        return Math.min(5.5f * unit, 0.98f * Math.min(height / (lines.size() * 1.25f), 100 * width / widest));
    }

    /** The largest text that fits, in one column or two; if that is too small to
     *  read across a hall, large text that scrolls. */
    private View lyrics(List<String> lines, int width, int height) {
        int end = columnBreak(lines), gap = px(8);
        List<String> left = lines.subList(0, end), right = lines.subList(end, lines.size());
        while (!right.isEmpty() && right.get(0).isEmpty()) right = right.subList(1, right.size());
        float one = largest(lines, width, height), column = (width - gap) / 2f;
        float two = left.isEmpty() || right.isEmpty() ? 0 : Math.min(largest(left, column, height), largest(right, column, height));

        if (Math.max(one, two) < 3 * unit) {
            scroller = new Scroller(getContext(), block(lines, 5 * unit), width, height);
            scroller.follow(state);
            return scroller;
        }
        LinearLayout columns = new LinearLayout(getContext());
        columns.setGravity(Gravity.CENTER_HORIZONTAL);
        if (two > one) {
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(WRAP, WRAP);
            p.setMarginEnd(gap);
            columns.addView(block(left, two), p);
            columns.addView(block(right, two));
        } else {
            columns.addView(block(lines, one));
        }
        FrameLayout room = new FrameLayout(getContext());
        room.addView(columns, new LayoutParams(FILL, WRAP, Gravity.CENTER));
        return room;
    }

    /** Lyrics that are where the track is, and move on with it. Not an Animator:
     *  battery saver turns those off, and the lyrics would jump to their end. */
    private static final class Scroller extends FrameLayout {
        private final int scrollBy;
        private State state;

        Scroller(Context context, TextView lyrics, int width, int height) {
            super(context);
            lyrics.setGravity(Gravity.CENTER_HORIZONTAL);
            lyrics.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY), MeasureSpec.UNSPECIFIED);
            scrollBy = Math.max(0, lyrics.getMeasuredHeight() - height);
            addView(lyrics, new LayoutParams(FILL, lyrics.getMeasuredHeight()));
        }

        void follow(State s) {
            state = s;
            invalidate();
        }

        /** Called for every frame. The orchestra has the first bars and the last
         *  to itself. */
        @Override
        public void computeScroll() {
            double start = state.length * 0.08, end = state.length * 0.95;
            double done = state.length > 0 ? Math.min(1, Math.max(0, (state.positionNow() - start) / (end - start))) : 0;
            scrollTo(0, (int) Math.round(scrollBy * done));
            if (state.playing && state.length > 0 && done < 1) postInvalidateOnAnimation();
        }
    }
}
