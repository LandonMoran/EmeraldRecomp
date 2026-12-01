// EmeraldSetupActivity — the engine's first-launch setup screen, spoken.
//
// The engine's launcher (org.gbarecomp.GbaSetupActivity) asks for a legally
// dumped ROM and BIOS, verifies them and copies them into private storage. It
// is ordinary Android UI, but nothing speaks it: with TalkBack off a blind
// player hears silence until the game starts. This subclass narrates the
// screen and its changes with Android text to speech, keeps TalkBack's live
// regions current when TalkBack is on, and speaks every control as it takes
// keyboard/gamepad focus.
//
// It is installed as the launcher activity by android/app/build.gradle, which
// derives the app manifest from the engine's and rewrites only the setup
// activity class name. Everything else — layout, verification, saved-game
// transfer, immersive mode — stays the engine's code.

package com.mstan.emeraldrecomp.accessibility;

import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.SoundEffectConstants;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.gbarecomp.GbaSetupActivity;
import org.gbarecomp.NativeSaveStore;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

public class EmeraldSetupActivity extends GbaSetupActivity {
    private SetupVoice voice;
    private View root;
    private final Set<View> hooked = new HashSet<View>();
    private List<String> previous = new ArrayList<String>();

    // Spoken-interface settings, edited here on the launcher rather than through
    // a pad chord the player has to remember. They are the same three options
    // the game's own Mods menu edits, written to the same mod state file.
    private LinearLayout settingsCard;
    private Button gameTextButton;
    private Button detailButton;
    private Button rateButton;
    private Button voiceButton;
    private Button voiceChoiceButton;

    // The pad commands: read, repeat, stop, and the four save-state commands.
    // They are options in the manifest like the three above, and they are set
    // here for the same reason - a player cannot open a file inside the APK to
    // change one.
    private final List<Command> commands = new ArrayList<Command>();

    private static final class Command {
        final String key;
        final String name;
        final String help;
        Button button;

        Command(String key, String name, String help) {
            this.key = key;
            this.name = name;
            this.help = help;
        }
    }

    // The values every command row offers, exactly as the manifest spells them.
    private static final String[] KEY_VALUES = {
        "L", "R", "select", "start", "a", "b", "none"
    };
    private static final String[] KEY_LABELS = {
        "L", "R", "Select", "Start", "A", "B", "None (off)"
    };

    // The engine's launcher skips itself on every start once the ROM is
    // imported (its "Skip this screen on launch" preference defaults to on).
    // This screen is the only place the spoken settings - including which
    // text-to-speech engine speaks - can be changed, so that preference is
    // cleared before the engine reads it: opening the app always lands here,
    // and the game is one Play press away. The engine's own skip checkbox is
    // hidden below, since it cannot be honoured while this screen stays the
    // way back to the settings.
    private static final String SETUP_PREFERENCES = "setup";
    private static final String SKIP_LAUNCHER_ON_BOOT = "skip_launcher_on_boot";

    private final ViewTreeObserver.OnGlobalLayoutListener layoutListener =
        new ViewTreeObserver.OnGlobalLayoutListener() {
            @Override
            public void onGlobalLayout() {
                onScreenChanged();
            }
        };

    @Override
    protected void onCreate(Bundle state) {
        getSharedPreferences(SETUP_PREFERENCES, MODE_PRIVATE).edit()
            .putBoolean(SKIP_LAUNCHER_ON_BOOT, false)
            .apply();
        super.onCreate(state);
        // The engine goes straight to the game when its files are already in
        // private storage (or bundled); there is nothing to narrate then.
        if (isFinishing() || isDestroyed()) return;
        View content = findViewById(android.R.id.content);
        if (!(content instanceof ViewGroup)) return;
        root = content;
        if (((ViewGroup) root).getChildCount() == 0) return;
        voice = new SetupVoice(this);
        installSettingsCard();
        applyStoredRate();
        hideSkipLauncherOption(root);
        installLiveRegions(root);
        hookControls(root);
        Snapshot snapshot = snapshot();
        previous = snapshot.lines;
        if (!voice.talkbackActive()) narrate(snapshot);
        root.getViewTreeObserver().addOnGlobalLayoutListener(layoutListener);
    }

    // Android moves focus with a gamepad's D-pad but does not translate the
    // pad's A button into a click: only DPAD_CENTER and ENTER activate the
    // focused view, so a controller-only player could walk this screen and
    // never press a row. Map the pad's confirm button onto the focused control,
    // which is exactly what the platform does for its own.
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event != null && isPadConfirm(event.getKeyCode())) {
            // Translate the pad's A into DPAD_CENTER and let the platform
            // activate whatever has focus, exactly as it does for a keyboard.
            // Clicking the focused view directly only worked for buttons and
            // checkboxes, so a controller could not choose from a list — the
            // voice-engine list among them — and a dialog was unreachable.
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                super.dispatchKeyEvent(
                    new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DPAD_CENTER));
                return true;
            }
            if (event.getAction() == KeyEvent.ACTION_UP) {
                super.dispatchKeyEvent(
                    new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_DPAD_CENTER));
                return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    private static boolean isPadConfirm(int keyCode) {
        // KEYCODE_BUTTON_A is the standard gamepad face button; BUTTON_1 is
        // what several controllers report. DPAD_CENTER and ENTER are left to
        // the platform so a single press cannot activate twice.
        return keyCode == KeyEvent.KEYCODE_BUTTON_A || keyCode == KeyEvent.KEYCODE_BUTTON_1;
    }

    @Override
    protected void onDestroy() {
        if (root != null) {
            ViewTreeObserver observer = root.getViewTreeObserver();
            if (observer.isAlive()) observer.removeOnGlobalLayoutListener(layoutListener);
        }
        if (voice != null) {
            voice.shutdown();
            voice = null;
        }
        super.onDestroy();
    }

    @Override
    protected void onResume() {
        super.onResume();
        // The game writes the same options from its own Mods menu, so read them
        // back whenever this screen returns: the launcher shows what the game
        // will actually use.
        if (voice == null) return;
        installSettingsCard();
        applyStoredRate();
        hookControls(root);
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        // The engine rebuilds its whole screen for the new orientation; the
        // settings card is ours, so it has to be put back into the new tree.
        if (voice == null || root == null) return;
        settingsCard = null;
        gameTextButton = null;
        detailButton = null;
        rateButton = null;
        voiceButton = null;
        voiceChoiceButton = null;
        commands.clear();
        installSettingsCard();
        hideSkipLauncherOption(root);
        hookControls(root);
        installLiveRegions(root);
        previous = snapshot().lines;
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (voice == null) return;
        // The system file picker is another app and cannot be voiced from here;
        // confirm that the pick worked and that verification is running.
        if (resultCode == RESULT_OK && data != null)
            voice.speak("File received. Checking it now.", true);
    }

    // ── Screen reading ──────────────────────────────────────────────────

    private static final class Snapshot {
        final List<String> lines = new ArrayList<String>();
        final List<String> buttons = new ArrayList<String>();
        String title = "";
        float titleSize = 0;
        boolean playAvailable;
    }

    private Snapshot snapshot() {
        Snapshot snapshot = new Snapshot();
        collect(root, snapshot);
        List<String> deduped = new ArrayList<String>();
        for (String line : snapshot.lines) {
            if (deduped.isEmpty() || !deduped.get(deduped.size() - 1).equals(line))
                deduped.add(line);
        }
        snapshot.lines.clear();
        snapshot.lines.addAll(deduped);
        return snapshot;
    }

    private void collect(View view, Snapshot snapshot) {
        if (view == null || view.getVisibility() != View.VISIBLE) return;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); ++i) collect(group.getChildAt(i), snapshot);
            return;
        }
        if (!(view instanceof TextView)) return;
        String text = ((TextView) view).getText().toString().trim();
        if (text.isEmpty()) return;
        if (view instanceof Button && !(view instanceof CheckBox)) {
            snapshot.buttons.add(text);
            if (text.equalsIgnoreCase("PLAY")) snapshot.playAvailable = view.isEnabled();
        }
        // TalkBack reads a bare status line ("Verified and ready") without
        // saying which asset it refers to. The visible text is left alone; the
        // description gives the asset context, and the live region announces
        // the description when the status changes.
        if (isStatus(text)) {
            String label = assetLabel(snapshot.lines, snapshot.lines.size());
            String status = cleanStatus(text);
            String description = label.isEmpty() ? status : label + " status: " + status;
            if (!description.contentEquals(((TextView) view).getContentDescription() == null
                    ? "" : ((TextView) view).getContentDescription())) {
                view.setContentDescription(description);
            }
        }
        final float size = ((TextView) view).getTextSize();
        if (size > snapshot.titleSize) {
            snapshot.titleSize = size;
            snapshot.title = text;
        }
        snapshot.lines.add(text);
    }

    private void narrate(Snapshot snapshot) {
        StringBuilder out = new StringBuilder();
        if (!snapshot.title.isEmpty()) out.append(snapshot.title).append(". ");
        for (int i = 0; i < snapshot.lines.size(); ++i) {
            String line = snapshot.lines.get(i);
            if (!isStatus(line)) continue;
            String status = cleanStatus(line);
            String label = assetLabel(snapshot.lines, i);
            if (!label.isEmpty() && !status.toLowerCase(Locale.US).contains(label.toLowerCase(Locale.US)))
                out.append(label).append(": ");
            out.append(sentence(status)).append(' ');
        }
        // Everything else the screen says: the card descriptions, the file
        // notes and the privacy line. They explain what the screen is for and
        // that the spoken-settings card exists, so skipping them left a player
        // who cannot see the page without the text that matters most.
        for (int i = 0; i < snapshot.lines.size(); ++i) {
            String line = snapshot.lines.get(i);
            if (isStatus(line) || line.equals(snapshot.title)) continue;
            if (snapshot.buttons.contains(line)) continue;   // read as controls below
            out.append(sentence(line)).append(' ');
        }
        out.append(snapshot.playAvailable
            ? "Play is available. "
            : "Play is disabled until the required files are chosen. ");
        if (!snapshot.buttons.isEmpty()) {
            out.append("Buttons: ");
            for (int i = 0; i < snapshot.buttons.size(); ++i) {
                if (i > 0) out.append(", ");
                out.append(snapshot.buttons.get(i).toLowerCase(Locale.US));
            }
            out.append(". ");
        }
        out.append("Use the arrow keys and Enter to choose, or turn on TalkBack and tap.");
        voice.speak(out.toString(), true);
    }

    // Narrate only what changed, so the screen does not repeat itself.
    private void onScreenChanged() {
        if (voice == null || root == null) return;
        Snapshot snapshot = snapshot();
        hookControls(root);
        installLiveRegions(root);
        if (!voice.talkbackActive()) {
            Set<String> before = new HashSet<String>(previous);
            Set<String> said = new HashSet<String>();
            for (int i = 0; i < snapshot.lines.size(); ++i) {
                String line = snapshot.lines.get(i);
                if (before.contains(line) || !said.add(line)) continue;
                String speech = describe(snapshot.lines, i);
                if (speech != null && speech.length() > 0) voice.speak(speech);
            }
        }
        previous = snapshot.lines;
    }

    private String describe(List<String> lines, int index) {
        String line = lines.get(index);
        if (!isStatus(line)) return sentence(line);
        String status = cleanStatus(line);
        String label = assetLabel(lines, index);
        if (!label.isEmpty() && !status.toLowerCase(Locale.US).contains(label.toLowerCase(Locale.US)))
            return sentence(label + ": " + status);
        return sentence(status);
    }

    // The engine's strings already end in a full stop or an ellipsis in places.
    private static String sentence(String text) {
        if (text.length() == 0) return text;
        final char last = text.charAt(text.length() - 1);
        if (last == '.' || last == '!' || last == '?' || last == '\u2026') return text;
        return text + ".";
    }

    private static boolean isStatus(String line) {
        return line.startsWith("\u25CF") || line.startsWith("\u25CB");   // ● / ○
    }

    private static String cleanStatus(String line) {
        String status = line;
        while (status.length() > 0
               && (status.charAt(0) == '\u25CF' || status.charAt(0) == '\u25CB'
                   || status.charAt(0) == ' ')) {
            status = status.substring(1);
        }
        return status.trim();
    }

    // The card headings name the asset ("1  Pokémon Emerald (USA) ROM",
    // "2  GBA BIOS", "3  Saved game"); walk back to the closest one.
    private static String assetLabel(List<String> lines, int index) {
        for (int i = index - 1; i >= 0; --i) {
            String line = lines.get(i);
            String lower = line.toLowerCase(Locale.US);
            if (lower.contains("bios")) return "BIOS";
            if (lower.contains("saved game")) return "Saved game";
            if (lower.contains("rom")) return "ROM";
        }
        return "";
    }

    // ── TalkBack and controls ───────────────────────────────────────────

    // Status text changes are only heard by TalkBack when the view is a live
    // region; the engine's TextViews are plain.
    private void installLiveRegions(View view) {
        if (view == null) return;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); ++i) installLiveRegions(group.getChildAt(i));
            return;
        }
        if (view instanceof TextView && !(view instanceof Button) &&
            isStatus(((TextView) view).getText().toString().trim())) {
            try {
                view.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
            } catch (RuntimeException ignored) {
                // Accessibility is disabled or the platform is too old.
            }
        }
    }

    // Speak each control as it takes focus, so arrow keys and gamepads are
    // usable without sight (the engine's layout already handles focus order).
    private void hookControls(View view) {
        if (view == null) return;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); ++i) hookControls(group.getChildAt(i));
            return;
        }
        if (!(view instanceof Button) && !(view instanceof CheckBox)) return;
        if (!hooked.add(view)) return;
        view.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View changed, boolean hasFocus) {
                if (!hasFocus || voice == null || voice.talkbackActive()) return;
                if (!(changed instanceof TextView)) return;
                String label = ((TextView) changed).getText().toString().trim();
                if (label.length() > 0) voice.speak(label);
            }
        });
    }

    // ── Spoken-interface settings ────────────────────────────────────────

    // Three options, set here before the game starts. They are the options the
    // game's own Mods menu shows, stored where the game reads them
    // (mods/state.toml), so the launcher and the menu are one setting.

    // The engine offers to skip this screen once the files are ready, but the
    // spoken settings only exist here, and an option that would hide the only
    // way back to them is worse than no option. Hide it rather than leave a
    // checkbox that silently stops working.
    private void hideSkipLauncherOption(View view) {
        if (view == null || view.getVisibility() != View.VISIBLE) return;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); ++i)
                hideSkipLauncherOption(group.getChildAt(i));
            return;
        }
        if (!(view instanceof CheckBox)) return;
        CharSequence label = ((CheckBox) view).getText();
        if (label != null &&
            label.toString().toLowerCase(Locale.US).contains("skip this screen")) {
            view.setVisibility(View.GONE);
        }
    }

    private void installSettingsCard() {
        ViewGroup host = scrollRoot();
        if (host == null) return;
        if (settingsCard != null && settingsCard.getParent() == host) {
            refreshSettingsLabels();
            return;
        }
        settingsCard = buildSettingsCard();
        host.addView(settingsCard, params(0, dip(8), 0, dip(6)));
        refreshSettingsLabels();
    }

    private LinearLayout buildSettingsCard() {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dip(20), dip(12), dip(20), dip(12));
        GradientDrawable background = new GradientDrawable();
        background.setColor(Color.rgb(20, 25, 48));
        background.setCornerRadius(dip(18));
        background.setStroke(dip(1), Color.rgb(48, 58, 92));
        card.setBackground(background);

        TextView title = new TextView(this);
        title.setText("Spoken interface");
        title.setTextSize(17);
        title.setTextColor(Color.WHITE);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(title);

        TextView description = new TextView(this);
        description.setText("Set these before you play. They save as you tap. " +
            "To change them later, quit the game and open the app again: this " +
            "screen is shown first.");
        description.setTextSize(13);
        description.setTextColor(Color.rgb(164, 175, 207));
        description.setLineSpacing(0, 1.12f);
        card.addView(description, params(0, dip(4), 0, 0));

        gameTextButton = settingsButton();
        gameTextButton.setOnClickListener(view -> changeGameText());
        card.addView(gameTextButton, params(0, dip(6), 0, 0));

        detailButton = settingsButton();
        detailButton.setOnClickListener(view -> changeDetail());
        card.addView(detailButton, params(0, dip(6), 0, 0));

        rateButton = settingsButton();
        rateButton.setOnClickListener(view -> changeRate());
        card.addView(rateButton, params(0, dip(6), 0, 0));

        // Which installed engine speaks. The system default is not necessarily
        // the one a player configured for their screen reader (TalkBack keeps
        // its own voice settings), so the engines are named and cycled here.
        voiceButton = settingsButton();
        voiceButton.setOnClickListener(view -> changeVoice());
        card.addView(voiceButton, params(0, dip(6), 0, 0));

        // Which voice inside that engine. An engine usually ships many (a
        // locale and a quality each), and the one Android uses by default is
        // not the one the player may have chosen for their screen reader; the
        // game cannot inherit it without being told its name.
        voiceChoiceButton = settingsButton();
        voiceChoiceButton.setOnClickListener(view -> changeVoiceChoice());
        card.addView(voiceChoiceButton, params(0, dip(6), 0, 0));

        // Pad commands. Everything the spoken interface can do with a button is
        // listed here, including turning a command off, because a value only
        // found in the manifest is a value a blind player cannot change.
        TextView commandsTitle = new TextView(this);
        commandsTitle.setText("Pad commands");
        commandsTitle.setTextSize(15);
        commandsTitle.setTextColor(Color.WHITE);
        commandsTitle.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(commandsTitle, params(0, dip(12), 0, 0));

        TextView commandsDescription = new TextView(this);
        commandsDescription.setText("The buttons that run the spoken interface. " +
            "Each opens a list; choose None to turn that command off.");
        commandsDescription.setTextSize(13);
        commandsDescription.setTextColor(Color.rgb(164, 175, 207));
        commandsDescription.setLineSpacing(0, 1.12f);
        card.addView(commandsDescription, params(0, dip(4), 0, 0));

        if (commands.isEmpty()) {
            commands.add(new Command(SpokenUiSettings.READ_KEY,
                "Read screen button", "reads the current screen aloud"));
            commands.add(new Command(SpokenUiSettings.REPEAT_KEY,
                "Repeat button", "repeats the last thing said"));
            commands.add(new Command(SpokenUiSettings.STOP_KEY,
                "Stop button", "stops speech when pressed with the read button"));
            commands.add(new Command(SpokenUiSettings.SAVE_KEY,
                "Save state button", "saves a spoken save state"));
            commands.add(new Command(SpokenUiSettings.LOAD_KEY,
                "Load state button", "loads the current save state"));
            commands.add(new Command(SpokenUiSettings.NEXT_SLOT_KEY,
                "Next slot button", "steps to the next save-state slot"));
            commands.add(new Command(SpokenUiSettings.STATE_MENU_KEY,
                "State menu button", "opens the spoken save-state sheet"));
        }
        for (final Command command : commands) {
            command.button = settingsButton();
            command.button.setOnClickListener(view -> changeCommand(command));
            card.addView(command.button, params(0, dip(6), 0, 0));
        }
        return card;
    }

    private Button settingsButton() {
        Button button = new Button(this);
        button.setTextColor(Color.WHITE);
        button.setTextSize(14);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setAllCaps(false);
        button.setGravity(Gravity.CENTER);
        button.setMinHeight(dip(52));
        button.setPadding(dip(16), 0, dip(16), 0);
        GradientDrawable background = new GradientDrawable();
        background.setColor(Color.rgb(30, 38, 68));
        background.setCornerRadius(dip(14));
        background.setStroke(dip(1), Color.rgb(78, 216, 255));
        button.setBackground(background);
        return button;
    }

    private void refreshSettingsLabels() {
        if (gameTextButton == null) return;
        SpokenUiSettings.Values values = SpokenUiSettings.read(stateText());
        gameTextButton.setText(gameTextLabel(values.gameText));
        detailButton.setText(detailLabel(values.verbosity));
        rateButton.setText(rateLabel(values.rate));
        if (voiceButton != null) voiceButton.setText(VoiceSettings.label(this));
        if (voiceChoiceButton != null) voiceChoiceButton.setText(VoiceSettings.voiceLabel(this));
        for (Command command : commands) {
            if (command.button == null) continue;
            command.button.setText(command.name + ": " +
                keyLabel(SpokenUiSettings.value(values, command.key)));
        }
    }

    private void changeGameText() {
        SpokenUiSettings.Values values = SpokenUiSettings.read(stateText());
        values.gameText = "off".equals(values.gameText) ? "on" : "off";
        commitSettings(values, gameTextLabel(values.gameText));
    }

    private void changeDetail() {
        SpokenUiSettings.Values values = SpokenUiSettings.read(stateText());
        values.verbosity = "menus".equals(values.verbosity) ? "everything" : "menus";
        commitSettings(values, detailLabel(values.verbosity));
    }

    private void changeRate() {
        SpokenUiSettings.Values values = SpokenUiSettings.read(stateText());
        values.rate = SpeechRate.next(values.rate);
        // Change the launcher's own voice first: the confirmation is then heard
        // at the new speed, which is the only proof a player gets that the
        // setting took. Before this the row only rewrote the file, so tapping
        // it did nothing audible until a later game start.
        if (voice != null) voice.setRate(SpeechRate.multiplier(values.rate));
        if (!commitSettings(values, rateLabel(values.rate) + ". The game speaks at this rate " +
                "from the next start.")) applyStoredRate();
    }

    /** Applies the stored rate to the launcher's preview voice at start-up. */
    private void applyStoredRate() {
        if (voice == null) return;
        SpokenUiSettings.Values values = SpokenUiSettings.read(stateText());
        voice.setRate(SpeechRate.multiplier(values.rate));
    }

    // Which voice inside the chosen engine. Android reports voices only
    // through a live engine, so this reads the launcher's (which is already on
    // the chosen engine) and lists what it has. The stored voice is applied to
    // the running engine at once, so the confirmation is heard in the voice
    // that was just picked.
    private void changeVoiceChoice() {
        if (NativeSaveStore.gameRunning()) {
            speakSettings("Quit the game first. The voice is chosen here, " +
                "on the launcher, before the game starts.");
            return;
        }
        if (voice != null && !voice.ready()) {
            // The engine reports no voices before onInit. Open the list when it
            // is ready instead of telling the player there are none.
            speakSettings("Starting the voice engine.");
            voice.whenReady(new Runnable() {
                public void run() {
                    changeVoiceChoice();
                }
            });
            return;
        }
        final java.util.List<VoiceSettings.VoiceChoice> choices = voice != null
            ? voice.voices()
            : java.util.Collections.<VoiceSettings.VoiceChoice>emptyList();
        if (choices.size() <= 1) {
            speakSettings("This voice engine does not list any voices. It uses its " +
                "own default voice.");
            return;
        }
        final String current = VoiceSettings.voice(this);
        int at = 0;
        String[] labels = new String[choices.size()];
        for (int i = 0; i < choices.size(); ++i) {
            VoiceSettings.VoiceChoice choice = choices.get(i);
            boolean chosen = choice.name.equals(current);
            labels[i] = (chosen ? "\u2713 " : "") + choice.label;
            if (chosen) at = i;
        }
        if (voice != null && !voice.talkbackActive()) {
            StringBuilder spoken = new StringBuilder("Voice. ");
            for (int i = 0; i < choices.size(); ++i) {
                if (i > 0) spoken.append(' ');
                spoken.append(i + 1).append(", ").append(choices.get(i).label).append('.');
            }
            voice.speak(spoken.toString(), true);
        }
        try {
            new AlertDialog.Builder(this)
                .setTitle("Voice")
                .setSingleChoiceItems(labels, at, new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        VoiceSettings.VoiceChoice choice = choices.get(which);
                        if (!VoiceSettings.setVoice(EmeraldSetupActivity.this,
                                choice.name, choice.label)) {
                            reportSettingsError("The voice choice could not be saved.");
                            return;
                        }
                        if (voice != null) voice.refreshVoice();
                        refreshSettingsLabels();
                        speakSettings("Voice: " + choice.label + ".");
                        dialog.dismiss();
                    }
                })
                .setNegativeButton("Cancel", null)
                .show();
        } catch (RuntimeException unavailable) {
            speakSettings("This device cannot show the list of voices.");
        }
    }

    // The voice row opens the list of installed engines and lets the player
    // choose one. It used to cycle through them one tap at a time, which reads
    // as "there is only one option": nothing ever showed that the others
    // existed. With TalkBack on, TalkBack reads the list; with it off, the
    // launcher's own voice reads the options out as the list opens.
    private void changeVoice() {
        if (NativeSaveStore.gameRunning()) {
            speakSettings("Quit the game first. The voice engine is chosen here, " +
                "on the launcher, before the game starts.");
            return;
        }
        final java.util.List<VoiceSettings.Choice> choices =
            voice != null ? voice.choices() : VoiceSettings.choices(this, null);
        if (choices.isEmpty()) return;
        final String current = VoiceSettings.engine(this);
        int at = 0;
        String[] labels = new String[choices.size()];
        for (int i = 0; i < choices.size(); ++i) {
            VoiceSettings.Choice choice = choices.get(i);
            boolean chosen = choice.packageName.equals(current);
            labels[i] = (chosen ? "\u2713 " : "") + choice.label;
            if (chosen) at = i;
        }
        if (voice != null && !voice.talkbackActive()) {
            StringBuilder spoken = new StringBuilder("Voice engine. ");
            for (int i = 0; i < choices.size(); ++i) {
                if (i > 0) spoken.append(' ');
                spoken.append(i + 1).append(", ").append(choices.get(i).label).append('.');
            }
            voice.speak(spoken.toString(), true);
        }
        try {
            new AlertDialog.Builder(this)
                .setTitle("Voice engine")
                .setSingleChoiceItems(labels, at, new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        VoiceSettings.Choice choice = choices.get(which);
                        if (!VoiceSettings.setEngine(EmeraldSetupActivity.this,
                                choice.packageName, choice.label)) {
                            reportSettingsError("The voice engine choice could not be saved.");
                            return;
                        }
                        if (voice != null) voice.restart();
                        refreshSettingsLabels();
                        speakSettings("Voice engine: " + choice.label + ".");
                        dialog.dismiss();
                    }
                })
                .setNegativeButton("Cancel", null)
                .show();
        } catch (RuntimeException unavailable) {
            speakSettings("This device cannot show the list of voice engines.");
        }
    }

    // A pad command opens the list of buttons it can be. Every value is shown at
    // once - a row that cycles hides the fact that there is more than one - and
    // the list is read out with TalkBack off, because a dialog cannot be
    // navigated by ear otherwise.
    private void changeCommand(final Command command) {
        if (NativeSaveStore.gameRunning()) {
            speakSettings("Quit the game first. The pad commands are set here, " +
                "on the launcher, before the game starts.");
            return;
        }
        SpokenUiSettings.Values values = SpokenUiSettings.read(stateText());
        final String current = SpokenUiSettings.value(values, command.key);
        int at = 0;
        for (int i = 0; i < KEY_VALUES.length; ++i) {
            if (KEY_VALUES[i].equals(current)) at = i;
        }
        if (voice != null && !voice.talkbackActive()) {
            StringBuilder spoken = new StringBuilder(command.name + ". " + command.help + ". ");
            for (int i = 0; i < KEY_LABELS.length; ++i) {
                if (i > 0) spoken.append(' ');
                spoken.append(i + 1).append(", ").append(KEY_LABELS[i]).append('.');
            }
            voice.speak(spoken.toString(), true);
        }
        try {
            new AlertDialog.Builder(this)
                .setTitle(command.name)
                .setSingleChoiceItems(KEY_LABELS, at, new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        SpokenUiSettings.Values wanted = SpokenUiSettings.read(stateText());
                        SpokenUiSettings.setValue(wanted, command.key, KEY_VALUES[which]);
                        commitSettings(wanted, command.name + ": " + KEY_LABELS[which] + ".");
                        dialog.dismiss();
                    }
                })
                .setNegativeButton("Cancel", null)
                .show();
        } catch (RuntimeException unavailable) {
            speakSettings("This device cannot show the list of buttons.");
        }
    }

    private static String keyLabel(String value) {
        for (int i = 0; i < KEY_VALUES.length; ++i) {
            if (KEY_VALUES[i].equals(value)) return KEY_LABELS[i];
        }
        return value == null || value.isEmpty() ? "none (off)" : value;
    }

    private boolean commitSettings(SpokenUiSettings.Values values, String spoken) {
        if (NativeSaveStore.gameRunning()) {
            reportSettingsError("Quit the game first. These settings are changed here, " +
                "on the launcher, while the game is not running.");
            return false;
        }
        boolean saved = saveSettings(values);
        refreshSettingsLabels();
        if (saved) speakSettings(spoken);
        else reportSettingsError("The setting could not be saved.");
        return saved;
    }

    private void reportSettingsError(String text) {
        Toast.makeText(this, text, Toast.LENGTH_LONG).show();
        speakSettings(text);
    }

    private void speakSettings(String text) {
        if (voice == null || voice.talkbackActive()) return;
        voice.speak(text, true);
    }

    private static String gameTextLabel(String value) {
        return "Read game text: " + ("off".equals(value) ? "off" : "on");
    }

    private static String detailLabel(String value) {
        return "Detail: " + ("menus".equals(value) ? "menus and battles only" : "everything");
    }

    private static String rateLabel(String value) {
        return SpeechRate.label(value);
    }

    /** The engine's scrolling content column, which our card joins. */
    private ViewGroup scrollRoot() {
        ScrollView scroll = findScroll(root);
        if (scroll == null) return null;
        View child = scroll.getChildAt(0);
        return child instanceof ViewGroup ? (ViewGroup) child : null;
    }

    private static ScrollView findScroll(View view) {
        if (view == null) return null;
        if (view instanceof ScrollView) return (ScrollView) view;
        if (!(view instanceof ViewGroup)) return null;
        ViewGroup group = (ViewGroup) view;
        for (int i = 0; i < group.getChildCount(); ++i) {
            ScrollView found = findScroll(group.getChildAt(i));
            if (found != null) return found;
        }
        return null;
    }

    private File stateFile() {
        return new File(getFilesDir(), "mods/state.toml");
    }

    /** The current mod state, or the packaged defaults before a state file exists. */
    private String stateText() {
        File file = stateFile();
        if (file.isFile()) {
            try {
                return readAll(file);
            } catch (IOException unreadable) {
                // Labels remain usable, but saveSettings refuses to overwrite
                // this unreadable file with defaults.
            }
        }
        try (InputStream input = getAssets().open("payload/mods/state.toml")) {
            return readAll(input);
        } catch (IOException missing) {
            return "";
        }
    }

    private boolean saveSettings(SpokenUiSettings.Values values) {
        File file = stateFile();
        final String original;
        if (file.isFile()) {
            try {
                original = readAll(file);
            } catch (IOException unreadable) {
                return false;
            }
        } else {
            String packaged;
            try (InputStream input = getAssets().open("payload/mods/state.toml")) {
                packaged = readAll(input);
            } catch (IOException missing) {
                packaged = "";
            }
            original = packaged;
        }
        String updated = SpokenUiSettings.apply(original, values);
        File directory = file.getParentFile();
        if (directory != null && !directory.isDirectory() && !directory.mkdirs()) return false;
        File temporary = null;
        try {
            temporary = File.createTempFile("state-", ".toml", directory);
            try (FileOutputStream output = new FileOutputStream(temporary)) {
                output.write(updated.getBytes(StandardCharsets.UTF_8));
                output.getFD().sync();
            }
            // Never replace an existing state file by writing in place: a
            // partial write would discard unrelated mod settings.
            return temporary.renameTo(file);
        } catch (IOException error) {
            return false;
        } finally {
            if (temporary != null && temporary.exists()) temporary.delete();
        }
    }

    private static String readAll(File file) throws IOException {
        try (FileInputStream input = new FileInputStream(file)) {
            return readAll(input);
        }
    }

    private static String readAll(InputStream input) throws IOException {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        byte[] buffer = new byte[8192];
        int read;
        while ((read = input.read(buffer)) >= 0) {
            if (read > 0) out.write(buffer, 0, read);
        }
        return new String(out.toByteArray(), StandardCharsets.UTF_8);
    }

    private LinearLayout.LayoutParams params(int left, int top, int right, int bottom) {
        LinearLayout.LayoutParams layout = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT);
        layout.setMargins(left, top, right, bottom);
        return layout;
    }

    private int dip(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
