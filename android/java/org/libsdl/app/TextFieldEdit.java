package org.libsdl.app;

import android.content.Context;
import android.text.InputType;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;

// SDL's invisible text view with what the game's field holds (platform/screen_keyboard.h): one line with a Done key,
// no suggestions in names, nothing learnt from passwords. In SDL's package because its view and connection are.
public final class TextFieldEdit extends DummyEdit {
    public static final int TEXT = 0, NAME = 1, PASSWORD = 2;

    private int kind = TEXT;
    private boolean keyboard;

    private TextFieldEdit(Context context) {
        super(context);
    }

    // After SDLActivity.onCreate: SDL then uses this view instead of its own.
    public static void install(ViewGroup layout) {
        TextFieldEdit edit = new TextFieldEdit(layout.getContext());
        edit.setVisibility(View.GONE);
        layout.addView(edit, new android.widget.RelativeLayout.LayoutParams(1, 1));
        SDLActivity.mTextEdit = edit;
        // SDL only sees the Back key put the keyboard away: not the gesture or the keyboard's own button.
        if (android.os.Build.VERSION.SDK_INT >= 30)
            layout.setOnApplyWindowInsetsListener((view, insets) -> {
                boolean now = insets.isVisible(WindowInsets.Type.ime());
                if (edit.keyboard && !now && SDLActivity.mScreenKeyboardShown) SDLActivity.onNativeKeyboardFocusLost();
                edit.keyboard = now;
                return view.onApplyWindowInsets(insets);
            });
    }

    // On the UI thread, before SDL shows the keyboard. The next field starts with nothing from the last one.
    public static void setKind(int kind) {
        if (!(SDLActivity.mTextEdit instanceof TextFieldEdit)) return;
        TextFieldEdit edit = (TextFieldEdit) SDLActivity.mTextEdit;
        edit.kind = kind;
        InputMethodManager input = (InputMethodManager) edit.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        input.restartInput(edit);
    }

    @Override public InputConnection onCreateInputConnection(EditorInfo info) {
        ic = new SDLInputConnection(this, true) {
            @Override public boolean performEditorAction(int action) {
                nativeGenerateScancodeForUnichar('\n');  // Return: the field's OK
                return true;
            }
        };
        info.inputType = InputType.TYPE_CLASS_TEXT;
        info.imeOptions = EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
        if (kind == PASSWORD) info.inputType |= InputType.TYPE_TEXT_VARIATION_PASSWORD;
        if (kind == NAME)  // (many keyboards ignore the no-suggestions flag alone)
            info.inputType |= InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        if (kind != TEXT) info.imeOptions |= EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING | EditorInfo.IME_FLAG_FORCE_ASCII;
        return ic;
    }
}
