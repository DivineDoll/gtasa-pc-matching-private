package mu.alma.gtasa.port;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.text.InputType;
import android.util.DisplayMetrics;
import android.view.Display;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * The launcher. It checks the player's own game files and storage access, and
 * offers the settings the game cannot show before it starts: the game folder,
 * the resolution, fullscreen, the graphics driver and the on-screen controls.
 * PLAY writes those settings to launcher.conf and starts SDLActivity.
 */
public class GateActivity extends Activity {

    private static final int REQUEST_STORAGE = 1;
    private static final int REQUEST_ADD_MUSIC = 3;
    private static final String DISCORD_URL = "https://discord.gg/q7F2nTwqey";

    private SharedPreferences prefs;

    private TextView status;
    private EditText dirField;
    private Spinner resolutionSpinner;
    private Spinner rendererSpinner;
    private Spinner shadowsSpinner;
    private Switch fullscreenSwitch;
    private Switch fpsSwitch;
    private Switch controlsSwitch;
    private Switch soundSwitch;
    private Switch invertXSwitch, invertYSwitch;
    private SliderRow scaleRow, opacityRow, lookRow;
    private Spinner coopModeSpinner;
    private EditText coopNameField, coopAddrField, coopPortField, coopRoomField;

    private final List<int[]> resolutions = new ArrayList<int[]>();
    private final List<String> resolutionLabels = new ArrayList<String>();
    private int nativeWidth, nativeHeight;

    private AlertDialog dialog;

    // a label on the left, its value on the right, and a seek bar under them
    private static final class SliderRow {
        SeekBar bar;
        TextView value;
        int min, max;

        int get() {
            return min + bar.getProgress();
        }

        void set(int v) {
            bar.setProgress(Math.max(0, Math.min(max - min, v - min)));
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        prefs = getSharedPreferences(LauncherSettings.PREFS, MODE_PRIVATE);
        setContentView(buildUi());
        autoDetectGameFolder();
        updateStatus();
    }

    @Override
    protected void onResume() {
        super.onResume();
        updateStatus();
    }

    @Override
    protected void onPause() {
        super.onPause();
        saveSettings();
        dismissDialog();
    }

    // ---- the launcher's screen -------------------------------------------

    private View buildUi() {
        ScrollView scroll = new ScrollView(this);
        GradientDrawable background = new GradientDrawable(
                GradientDrawable.Orientation.TL_BR,
                new int[]{0xFF07090A, 0xFF101716, 0xFF07090A});
        scroll.setBackground(background);
        scroll.setFillViewport(true);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(30), dp(22), dp(30), dp(30));
        scroll.addView(root, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView eyebrow = text("GTA", 13, 0xFFF0C15A, true);
        eyebrow.setLetterSpacing(0.34f);
        root.addView(eyebrow);

        TextView title = text("SAN ANDREAS", 34, 0xFFF7F8F8, true);
        title.setLetterSpacing(0.045f);
        title.setPadding(0, dp(-4), 0, 0);
        root.addView(title);

        TextView tagline = text("ANDROID PORT  \u00b7  PC ENGINE", 11, 0xFFF0C15A, true);
        tagline.setLetterSpacing(0.26f);
        tagline.setPadding(0, dp(5), 0, dp(2));
        root.addView(tagline);

        TextView buildLabel = text("Build " + installedVersion() + "  \u00b7  private test",
                12, 0xFF8B969B, false);
        buildLabel.setPadding(0, dp(6), 0, 0);
        root.addView(buildLabel);

        View rule = new View(this);
        GradientDrawable ruleBackground = new GradientDrawable(
                GradientDrawable.Orientation.LEFT_RIGHT,
                new int[]{0xFFF0C15A, 0x00F0C15A});
        rule.setBackground(ruleBackground);
        LinearLayout.LayoutParams ruleParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(2));
        ruleParams.topMargin = dp(12);
        ruleParams.bottomMargin = dp(12);
        root.addView(rule, ruleParams);

        TextView subtitle = text(
                "Your own copy of GTA San Andreas v1.0, running natively. "
                        + "The APK ships no game files.", 13, 0xFFA7B0B4, false);
        subtitle.setPadding(0, 0, 0, dp(16));
        root.addView(subtitle);

        status = text("", 14, 0xFFF3F5F6, false);
        status.setPadding(dp(16), dp(13), dp(16), dp(13));
        GradientDrawable statusBackground = new GradientDrawable();
        statusBackground.setColor(0xFF131A1B);
        statusBackground.setCornerRadius(dp(8));
        statusBackground.setStroke(dp(1), 0x33F0C15A);
        status.setBackground(statusBackground);
        root.addView(status, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        LinearLayout accessButtons = new LinearLayout(this);
        accessButtons.setOrientation(LinearLayout.HORIZONTAL);
        accessButtons.setPadding(0, dp(10), 0, dp(4));
        Button grant = new Button(this);
        grant.setText("Grant storage access");
        grant.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                requestStorageAccess();
            }
        });
        Button recheck = new Button(this);
        recheck.setText("Recheck files");
        recheck.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                updateStatus();
            }
        });
        LinearLayout.LayoutParams buttonParams = new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        buttonParams.setMargins(0, 0, dp(8), 0);
        accessButtons.addView(grant, buttonParams);
        accessButtons.addView(recheck, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        root.addView(accessButtons);

        Button logButton = new Button(this);
        logButton.setText("Copy log (port.log)");
        logButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                copyLog();
            }
        });
        root.addView(logButton, matchWrap());

        // game folder
        addSection(root, "GAME FILES");
        dirField = new EditText(this);
        dirField.setSingleLine(true);
        dirField.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        dirField.setText(prefs.getString(LauncherSettings.KEY_DIR, LauncherSettings.DEFAULT_DIR));
        dirField.setTextColor(0xFFE8ECEE);
        dirField.setHintTextColor(0xFF6B747A);
        root.addView(dirField, matchWrap());

        LinearLayout folderButtons = new LinearLayout(this);
        folderButtons.setOrientation(LinearLayout.HORIZONTAL);
        Button chooseFolder = new Button(this);
        chooseFolder.setText("Choose folder");
        chooseFolder.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                showFolderPicker();
            }
        });
        Button findFolder = new Button(this);
        findFolder.setText("Find automatically");
        findFolder.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                if (!autoDetectGameFolder())
                    Toast.makeText(GateActivity.this,
                            "No game folder found. Tap Choose folder and pick the folder "
                                    + "that contains models/ and data/.",
                            Toast.LENGTH_LONG).show();
                updateStatus();
            }
        });
        LinearLayout.LayoutParams folderButtonParams = new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        folderButtonParams.setMargins(0, 0, dp(8), 0);
        folderButtons.addView(chooseFolder, folderButtonParams);
        folderButtons.addView(findFolder, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        root.addView(folderButtons, matchWrap());

        TextView folderNote = text(
                "The game files can live in any folder. Pick the one that contains models/ "
                        + "and data/ \u2014 for example Download/GTA San Andreas. The default is "
                        + LauncherSettings.DEFAULT_DIR + ".",
                12, 0xFF7D878D, false);
        folderNote.setPadding(0, dp(2), 0, dp(4));
        root.addView(folderNote);

        // music: the PC's User Track Player reads <game folder>/user/User Tracks, so this only drops
        // the player's own files there; the game rescans the folder on every start
        addSection(root, "MUSIC (USER TRACKS)");
        TextView musicNote = text(
                "Add MP3, OGG or WAV files here and choose User Track Player on the radio. "
                        + "The game rescans this folder each time it starts, so new songs appear "
                        + "without a restart. Files are copied to <game folder>/user/User Tracks.",
                12, 0xFF7D878D, false);
        musicNote.setPadding(0, 0, 0, dp(6));
        root.addView(musicNote);

        LinearLayout musicButtons = new LinearLayout(this);
        musicButtons.setOrientation(LinearLayout.HORIZONTAL);
        Button addMusic = new Button(this);
        addMusic.setText("Add music");
        addMusic.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                addMusic();
            }
        });
        Button musicFolder = new Button(this);
        musicFolder.setText("Music folder");
        musicFolder.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                showMusicFolder();
            }
        });
        LinearLayout.LayoutParams musicButtonParams = new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        musicButtonParams.setMargins(0, 0, dp(8), 0);
        musicButtons.addView(addMusic, musicButtonParams);
        musicButtons.addView(musicFolder, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        root.addView(musicButtons, matchWrap());

        // display
        addSection(root, "DISPLAY");
        buildResolutions();
        resolutionSpinner = new Spinner(this);
        ArrayAdapter<String> resolutionAdapter = new ArrayAdapter<String>(this,
                android.R.layout.simple_spinner_item, resolutionLabels);
        resolutionAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        resolutionSpinner.setAdapter(resolutionAdapter);
        resolutionSpinner.setSelection(savedResolutionIndex());
        addRow(root, "Resolution", resolutionSpinner, true);

        fullscreenSwitch = new Switch(this);
        fullscreenSwitch.setChecked(prefs.getBoolean(LauncherSettings.KEY_FULLSCREEN, true));
        addRow(root, "Fullscreen", fullscreenSwitch, false);

        fpsSwitch = new Switch(this);
        fpsSwitch.setChecked(prefs.getBoolean(LauncherSettings.KEY_FPS, true));
        addRow(root, "FPS counter", fpsSwitch, false);

        // graphics
        addSection(root, "GRAPHICS");
        rendererSpinner = new Spinner(this);
        ArrayAdapter<String> rendererAdapter = new ArrayAdapter<String>(this,
                android.R.layout.simple_spinner_item,
                new String[]{"OpenGL ES 2 (system driver)"});
        rendererAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        rendererSpinner.setAdapter(rendererAdapter);
        addRow(root, "Driver", rendererSpinner, true);
        TextView rendererNote = text(
                "This build carries the GL ES 2 renderer. Vulkan is not compiled in.",
                12, 0xFF7D878D, false);
        rendererNote.setPadding(0, dp(2), 0, dp(4));
        root.addView(rendererNote);

        // the game has no shadow option of its own: this is the only place it is set
        shadowsSpinner = new Spinner(this);
        ArrayAdapter<String> shadowsAdapter = new ArrayAdapter<String>(this,
                android.R.layout.simple_spinner_item,
                new String[]{"Low (default)", "Off", "High"});
        shadowsAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        shadowsSpinner.setAdapter(shadowsAdapter);
        shadowsSpinner.setSelection(shadowsIndex(prefs.getString(LauncherSettings.KEY_SHADOWS,
                LauncherSettings.DEFAULT_SHADOWS)));
        addRow(root, "Shadows", shadowsSpinner, true);
        TextView shadowsNote = text(
                "Low draws the object, tree and light shadows but skips the map's baked ones, keeps 8 real-time "
                        + "casters instead of 16 and updates them every other frame. Off removes ground shadows "
                        + "entirely for the most frames; High is the PC path.",
                12, 0xFF7D878D, false);
        shadowsNote.setPadding(0, dp(2), 0, dp(4));
        root.addView(shadowsNote);

        // audio: a switch for a device whose OpenSL output misbehaves
        addSection(root, "AUDIO");
        soundSwitch = new Switch(this);
        soundSwitch.setChecked(prefs.getBoolean(LauncherSettings.KEY_AUDIO, true));
        addRow(root, "Sound", soundSwitch, false);
        TextView audioNote = text(
                "Turn Sound off if the game freezes while a cutscene or the radio loads: "
                        + "the audio engine then runs silently instead of waiting on the output.",
                12, 0xFF7D878D, false);
        audioNote.setPadding(0, dp(2), 0, dp(4));
        root.addView(audioNote);

        // touch controls
        addSection(root, "TOUCH CONTROLS");
        controlsSwitch = new Switch(this);
        controlsSwitch.setChecked(prefs.getBoolean(LauncherSettings.KEY_CONTROLS, true));
        addRow(root, "On-screen controls", controlsSwitch, false);

        scaleRow = addSlider(root, "Button size", 70, 140,
                prefs.getInt(LauncherSettings.KEY_CONTROL_SCALE, 100));
        opacityRow = addSlider(root, "Opacity", 20, 100,
                prefs.getInt(LauncherSettings.KEY_CONTROL_OPACITY, 55));
        lookRow = addSlider(root, "Camera sensitivity", 30, 250,
                prefs.getInt(LauncherSettings.KEY_LOOK_SENSITIVITY, 100));

        invertXSwitch = new Switch(this);
        invertXSwitch.setChecked(prefs.getBoolean(LauncherSettings.KEY_LOOK_INVERT_X, false));
        addRow(root, "Invert camera left/right", invertXSwitch, false);

        invertYSwitch = new Switch(this);
        invertYSwitch.setChecked(prefs.getBoolean(LauncherSettings.KEY_LOOK_INVERT_Y, false));
        addRow(root, "Invert camera up/down", invertYSwitch, false);

        // private LAN co-op: experimental, two players, freeroam. The game itself
        // keeps running single-player and the other phone is shown as a second
        // pedestrian; nothing of the story is shared.
        addSection(root, "CO-OP (EXPERIMENTAL, PRIVATE)");
        coopModeSpinner = new Spinner(this);
        ArrayAdapter<String> coopAdapter = new ArrayAdapter<String>(this,
                android.R.layout.simple_spinner_item,
                new String[]{"Off", "Host (same Wi-Fi)", "Join (same Wi-Fi)", "Host (online room)",
                        "Join (online room)"});
        coopAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        coopModeSpinner.setAdapter(coopAdapter);
        coopModeSpinner.setSelection(coopModeIndex(prefs.getString(LauncherSettings.KEY_COOP_MODE,
                LauncherSettings.DEFAULT_COOP_MODE)));
        addRow(root, "Mode", coopModeSpinner, true);

        coopNameField = new EditText(this);
        coopNameField.setSingleLine(true);
        coopNameField.setInputType(InputType.TYPE_CLASS_TEXT);
        coopNameField.setText(prefs.getString(LauncherSettings.KEY_COOP_NAME,
                LauncherSettings.DEFAULT_COOP_NAME));
        coopNameField.setTextColor(0xFFE8ECEE);
        coopNameField.setHintTextColor(0xFF6B747A);
        coopNameField.setHint("Your name in chat");
        addRow(root, "Name", coopNameField, true);

        coopAddrField = new EditText(this);
        coopAddrField.setSingleLine(true);
        coopAddrField.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        coopAddrField.setText(prefs.getString(LauncherSettings.KEY_COOP_ADDR, ""));
        coopAddrField.setTextColor(0xFFE8ECEE);
        coopAddrField.setHintTextColor(0xFF6B747A);
        coopAddrField.setHint("Host IP or name, e.g. 192.168.1.5");
        addRow(root, "Host address", coopAddrField, true);

        coopPortField = new EditText(this);
        coopPortField.setSingleLine(true);
        coopPortField.setInputType(InputType.TYPE_CLASS_NUMBER);
        coopPortField.setText(String.valueOf(prefs.getInt(LauncherSettings.KEY_COOP_PORT,
                LauncherSettings.DEFAULT_COOP_PORT)));
        coopPortField.setTextColor(0xFFE8ECEE);
        coopPortField.setHintTextColor(0xFF6B747A);
        coopPortField.setHint("7777");
        addRow(root, "Port", coopPortField, true);

        coopRoomField = new EditText(this);
        coopRoomField.setSingleLine(true);
        coopRoomField.setInputType(InputType.TYPE_CLASS_TEXT);
        coopRoomField.setText(prefs.getString(LauncherSettings.KEY_COOP_ROOM, ""));
        coopRoomField.setTextColor(0xFFE8ECEE);
        coopRoomField.setHintTextColor(0xFF6B747A);
        coopRoomField.setHint("Room code for online play (both phones)");
        addRow(root, "Room", coopRoomField, true);

        TextView coopNote = text(
                "Two players, freeroam. Same Wi-Fi or the host's hotspot: one phone hosts and the other joins the "
                        + "address shown in the host's overlay. Across the internet: pick an online mode on both "
                        + "phones and enter the same room code (the host may leave it empty to get one). Online mode "
                        + "meets on a free public relay, so it needs no router setup or account, works on mobile "
                        + "data, and is slower than same-Wi-Fi play. A Tailscale address or a forwarded port also "
                        + "works for the direct modes. Both phones need this same build and their own game files; "
                        + "traffic, missions, damage and the story stay local to each phone.",
                12, 0xFF7D878D, false);
        coopNote.setPadding(0, dp(2), 0, dp(4));
        root.addView(coopNote);

        // community
        addSection(root, "COMMUNITY");
        Button discord = new Button(this);
        discord.setText("Join the official Discord");
        discord.setTextSize(16);
        discord.setTypeface(discord.getTypeface(), android.graphics.Typeface.BOLD);
        discord.setLetterSpacing(0.03f);
        discord.setTextColor(0xFFFFFFFF);
        GradientDrawable discordBackground = new GradientDrawable();
        discordBackground.setColor(0xFF5865F2);
        discordBackground.setCornerRadius(dp(6));
        discordBackground.setStroke(dp(1), 0x66FFFFFF);
        discord.setBackground(discordBackground);
        LinearLayout.LayoutParams discordParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(54));
        discordParams.topMargin = dp(6);
        discord.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                openDiscord();
            }
        });
        root.addView(discord, discordParams);

        TextView discordNote = text(
                "Updates, new builds and support: discord.gg/q7F2nTwqey",
                12, 0xFF8B969B, false);
        discordNote.setPadding(0, dp(6), 0, dp(4));
        discordNote.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                openDiscord();
            }
        });
        root.addView(discordNote);

        // play
        Button play = new Button(this);
        play.setText("PLAY");
        play.setTextSize(20);
        play.setTypeface(play.getTypeface(), android.graphics.Typeface.BOLD);
        play.setLetterSpacing(0.18f);
        play.setTextColor(0xFF0B0D0E);
        GradientDrawable playBackground = new GradientDrawable(
                GradientDrawable.Orientation.LEFT_RIGHT,
                new int[]{0xFFF7D887, 0xFFE0A93C});
        playBackground.setCornerRadius(dp(6));
        playBackground.setStroke(dp(1), 0x66FFFFFF);
        play.setBackground(playBackground);
        LinearLayout.LayoutParams playParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(64));
        playParams.topMargin = dp(24);
        play.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                startGame();
            }
        });
        root.addView(play, playParams);

        TextView footer = text(
                "CONTROLS\n"
                        + "Left thumb moves. Drag anywhere on the right half to turn the camera. "
                        + "Cross fires or accelerates, Square sprints or brakes, Triangle jumps or "
                        + "pulls the handbrake, Circle enters or exits. L1/L2 and R1/R2 are the "
                        + "shoulders, Start pauses, Select changes the camera. The D-pad answers "
                        + "conversations (right = yes, left = no) and navigates menus by touch. "
                        + "A paired controller works too.",
                12, 0xFF7F8A8F, false);
        footer.setPadding(0, dp(14), 0, 0);
        root.addView(footer);

        return scroll;
    }

    private void buildResolutions() {
        Display display = getWindowManager().getDefaultDisplay();
        DisplayMetrics metrics = new DisplayMetrics();
        display.getRealMetrics(metrics);
        nativeWidth = Math.max(metrics.widthPixels, metrics.heightPixels);
        nativeHeight = Math.min(metrics.widthPixels, metrics.heightPixels);

        Set<String> seen = new HashSet<String>();
        addResolution(nativeWidth, nativeHeight, "Native", seen);

        List<int[]> extra = new ArrayList<int[]>();
        if (Build.VERSION.SDK_INT >= 23) {
            try {
                for (Display.Mode mode : display.getSupportedModes()) {
                    int w = Math.max(mode.getPhysicalWidth(), mode.getPhysicalHeight());
                    int h = Math.min(mode.getPhysicalWidth(), mode.getPhysicalHeight());
                    extra.add(new int[]{w, h});
                }
            } catch (Exception ignored) {
                // some drivers report none
            }
        }
        int[][] common = {
                {1920, 1080}, {1600, 900}, {1366, 768}, {1280, 720}, {1280, 800},
                {1024, 768}, {960, 540}, {800, 600},
        };
        for (int[] size : common)
            extra.add(size);

        Collections.sort(extra, new Comparator<int[]>() {
            @Override
            public int compare(int[] a, int[] b) {
                if (a[0] != b[0])
                    return b[0] - a[0];
                return b[1] - a[1];
            }
        });
        for (int[] size : extra)
            addResolution(size[0], size[1], null, seen);

        // a screen smaller than the game's smallest mode still gets an entry; the
        // port then takes the display's largest mode by itself
        if (resolutions.isEmpty()) {
            resolutions.add(new int[]{nativeWidth, nativeHeight});
            resolutionLabels.add("Native (" + nativeWidth + " x " + nativeHeight + ")");
        }
    }

    private void addResolution(int w, int h, String prefix, Set<String> seen) {
        if (w < 640 || h < 480 || w > nativeWidth || h > nativeHeight)
            return;
        String value = w + "x" + h;
        if (!seen.add(value))
            return;
        resolutions.add(new int[]{w, h});
        resolutionLabels.add(prefix == null ? w + " x " + h : prefix + " (" + w + " x " + h + ")");
    }

    private int savedResolutionIndex() {
        String saved = prefs.getString(LauncherSettings.KEY_RESOLUTION, "");
        for (int i = 0; i < resolutions.size(); i++) {
            int[] size = resolutions.get(i);
            if (saved.equals(size[0] + "x" + size[1]))
                return i;
        }
        return 0;
    }

    private void addSection(LinearLayout root, String title) {
        TextView section = text(title, 12, 0xFFF0C15A, true);
        section.setLetterSpacing(0.22f);
        section.setPadding(0, dp(24), 0, dp(7));
        root.addView(section);
    }

    private GradientDrawable card() {
        GradientDrawable background = new GradientDrawable();
        background.setColor(0xFF141A1B);
        background.setCornerRadius(dp(7));
        background.setStroke(dp(1), 0x1FFFFFFF);
        return background;
    }

    private void addRow(LinearLayout root, String label, View control, boolean wide) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(12), dp(8), dp(12), dp(8));
        row.setBackground(card());
        TextView name = text(label, 15, 0xFFE8ECEE, false);
        row.addView(name, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        if (wide) {
            row.addView(control, new LinearLayout.LayoutParams(0,
                    ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        } else {
            row.addView(control, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        LinearLayout.LayoutParams params = matchWrap();
        params.bottomMargin = dp(4);
        root.addView(row, params);
    }

    private SliderRow addSlider(LinearLayout root, String label, final int min, final int max, int initial) {
        final SliderRow row = new SliderRow();
        row.min = min;
        row.max = max;

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(dp(12), dp(8), dp(12), dp(2));
        TextView name = text(label, 15, 0xFFE8ECEE, false);
        row.value = text("", 15, 0xFFF0C15A, true);
        row.value.setGravity(Gravity.RIGHT);
        header.addView(name, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        header.addView(row.value);
        root.addView(header, matchWrap());

        row.bar = new SeekBar(this);
        row.bar.setMax(max - min);
        row.bar.setProgress(Math.max(0, Math.min(max - min, initial - min)));
        row.bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                row.value.setText(row.get() + "%");
            }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
            }
        });
        row.value.setText(row.get() + "%");
        root.addView(row.bar, matchWrap());
        return row;
    }

    private LinearLayout.LayoutParams matchWrap() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private TextView text(String value, float size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        if (bold)
            view.setTypeface(view.getTypeface(), android.graphics.Typeface.BOLD);
        return view;
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    // ---- game files and access -------------------------------------------

    private File currentDir() {
        String path = dirField != null ? dirField.getText().toString().trim() : "";
        if (path.isEmpty())
            path = LauncherSettings.DEFAULT_DIR;
        return new File(path);
    }

    private boolean gameFilesPresent(File dir) {
        return new File(dir, "models/gta3.img").isFile()
                && new File(dir, "data/gta.dat").isFile();
    }

    private boolean hasStorageAccess() {
        if (Build.VERSION.SDK_INT >= 30)
            return Environment.isExternalStorageManager();
        return checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE)
                == PackageManager.PERMISSION_GRANTED;
    }

    private void updateStatus() {
        if (status == null)
            return;
        File dir = currentDir();
        boolean files = gameFilesPresent(dir);
        boolean access = hasStorageAccess();
        StringBuilder out = new StringBuilder();
        out.append(files ? "Game files found \u2713" : "Game files not found");
        out.append('\n').append(dir.getAbsolutePath());
        out.append('\n').append(access ? "Storage access: granted" : "Storage access: needed");
        out.append('\n').append("Modloader enabled \u00b7 FXT + data merge active");
        status.setText(out.toString());
        status.setTextColor(files && access ? 0xFF9BE59B : 0xFFFFC777);
    }

    private void startGame() {
        saveSettings();
        File dir = currentDir();
        if (!hasStorageAccess()) {
            showStorageDialog();
            return;
        }
        if (!gameFilesPresent(dir)) {
            showFilesDialog(dir);
            return;
        }
        if (!writeLauncherConf(dir))
            return;
        startActivity(new Intent(this, GameActivity.class));
    }

    private void saveSettings() {
        if (prefs == null || dirField == null)
            return;
        int[] size = selectedResolution();
        prefs.edit()
                .putString(LauncherSettings.KEY_DIR, dirField.getText().toString().trim())
                .putString(LauncherSettings.KEY_RESOLUTION, size[0] + "x" + size[1])
                .putBoolean(LauncherSettings.KEY_FULLSCREEN, fullscreenSwitch.isChecked())
                .putString(LauncherSettings.KEY_RENDERER, LauncherSettings.RENDERER)
                .putBoolean(LauncherSettings.KEY_FPS, fpsSwitch.isChecked())
                .putBoolean(LauncherSettings.KEY_CONTROLS, controlsSwitch.isChecked())
                .putBoolean(LauncherSettings.KEY_AUDIO, soundSwitch.isChecked())
                .putInt(LauncherSettings.KEY_CONTROL_SCALE, scaleRow.get())
                .putInt(LauncherSettings.KEY_CONTROL_OPACITY, opacityRow.get())
                .putInt(LauncherSettings.KEY_LOOK_SENSITIVITY, lookRow.get())
                .putBoolean(LauncherSettings.KEY_LOOK_INVERT_X, invertXSwitch.isChecked())
                .putBoolean(LauncherSettings.KEY_LOOK_INVERT_Y, invertYSwitch.isChecked())
                .putString(LauncherSettings.KEY_SHADOWS, selectedShadows())
                .putString(LauncherSettings.KEY_COOP_MODE, selectedCoopMode())
                .putString(LauncherSettings.KEY_COOP_NAME, coopNameField.getText().toString().trim())
                .putString(LauncherSettings.KEY_COOP_ADDR, coopAddrField.getText().toString().trim())
                .putInt(LauncherSettings.KEY_COOP_PORT, coopPort())
                .putString(LauncherSettings.KEY_COOP_ROOM, coopRoomField.getText().toString().trim())
                .apply();
    }

    private static int coopModeIndex(String value) {
        if ("host".equals(value))
            return 1;
        if ("join".equals(value))
            return 2;
        if ("host_online".equals(value))
            return 3;
        if ("join_online".equals(value))
            return 4;
        return 0;
    }

    private String selectedCoopMode() {
        int index = coopModeSpinner != null ? coopModeSpinner.getSelectedItemPosition() : 0;
        if (index == 1)
            return "host";
        if (index == 2)
            return "join";
        if (index == 3)
            return "host_online";
        if (index == 4)
            return "join_online";
        return "off";
    }

    private int coopPort() {
        try {
            int port = Integer.parseInt(coopPortField.getText().toString().trim());
            if (port > 0 && port < 65536)
                return port;
        } catch (NumberFormatException ignored) {
            // fall through to the default
        }
        return LauncherSettings.DEFAULT_COOP_PORT;
    }

    /** launcher.conf is line based: a break in a name or address would add a key. */
    private static String oneLine(String value) {
        return value.replace('\n', ' ').replace('\r', ' ');
    }

    private int[] selectedResolution() {
        int index = resolutionSpinner.getSelectedItemPosition();
        if (resolutions.isEmpty() || index < 0)
            return new int[]{nativeWidth, nativeHeight};
        return resolutions.get(Math.min(resolutions.size() - 1, index));
    }

    /** The Shadows spinner's rows: Low (the default), Off, High. */
    private static int shadowsIndex(String value) {
        if ("off".equals(value))
            return 1;
        if ("high".equals(value))
            return 2;
        return 0;
    }

    private String selectedShadows() {
        int index = shadowsSpinner.getSelectedItemPosition();
        if (index == 1)
            return "off";
        if (index == 2)
            return "high";
        return "low";
    }

    /** The native entry point (main.c) reads these before starting the game. */
    private boolean writeLauncherConf(File dir) {
        int[] size = selectedResolution();
        StringBuilder out = new StringBuilder();
        out.append("datadir=").append(dir.getAbsolutePath()).append('\n');
        out.append("resolution=").append(size[0]).append('x').append(size[1]).append('\n');
        out.append("fullscreen=").append(fullscreenSwitch.isChecked() ? 1 : 0).append('\n');
        out.append("renderer=").append(LauncherSettings.RENDERER).append('\n');
        out.append("audio=").append(soundSwitch.isChecked() ? "on" : "off").append('\n');
        out.append("shadows=").append(selectedShadows()).append('\n');
        String coopMode = selectedCoopMode();
        boolean coopOnline = coopMode.endsWith("_online");
        String coopRole = coopOnline ? coopMode.substring(0, coopMode.length() - "_online".length()) : coopMode;
        out.append("coop=").append(coopRole).append('\n');
        out.append("coop_online=").append(coopOnline ? 1 : 0).append('\n');
        out.append("coop_name=").append(oneLine(coopNameField.getText().toString().trim())).append('\n');
        out.append("coop_addr=").append(oneLine(coopAddrField.getText().toString().trim())).append('\n');
        out.append("coop_room=").append(oneLine(coopRoomField.getText().toString().trim())).append('\n');
        out.append("coop_port=").append(coopPort()).append('\n');
        try {
            FileWriter writer = new FileWriter(new File(getFilesDir(), "launcher.conf"));
            writer.write(out.toString());
            writer.close();
            return true;
        } catch (IOException e) {
            Toast.makeText(this, "Could not write the launcher settings: " + e.getMessage(),
                    Toast.LENGTH_LONG).show();
            return false;
        }
    }

    // ---- the community server ---------------------------------------------

    private void openDiscord() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(DISCORD_URL)));
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this,
                    "No browser or Discord app found. The invite is discord.gg/q7F2nTwqey",
                    Toast.LENGTH_LONG).show();
        }
    }

    // ---- folders ------------------------------------------------------------

    /** The user folder: <game folder>/user (main.c creates and uses the same one). */
    private File userFolder() {
        return new File(currentDir(), "user");
    }

    // ---- music (the PC's User Track Player) ---------------------------------

    /** The player's music folder: <game folder>/user/User Tracks (InitUserDirectories makes it too). */
    private File musicFolder() {
        return new File(userFolder(), "User Tracks");
    }

    private void addMusic() {
        if (!hasStorageAccess()) {
            showStorageDialog();
            return;
        }
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("audio/*");
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{
                "audio/mpeg", "audio/mp3", "audio/ogg", "application/ogg",
                "audio/wav", "audio/wave", "audio/x-wav"});
        try {
            startActivityForResult(intent, REQUEST_ADD_MUSIC);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, "No file picker found on this device", Toast.LENGTH_LONG).show();
        }
    }

    private void showMusicFolder() {
        final String path = musicFolder().getAbsolutePath();
        new AlertDialog.Builder(this)
                .setTitle("User tracks")
                .setMessage(path + "\n\n"
                        + "Put MP3, OGG or WAV files here (or tap Add music). In the game, choose "
                        + "the User Track Player radio station. The list is rebuilt every time the "
                        + "game starts.")
                .setPositiveButton("Copy path", new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        ClipboardManager clipboard =
                                (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
                        clipboard.setPrimaryClip(ClipData.newPlainText("GTA SA Port user tracks", path));
                        Toast.makeText(GateActivity.this, "Music folder path copied",
                                Toast.LENGTH_SHORT).show();
                    }
                })
                .setNegativeButton("Close", null)
                .show();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_ADD_MUSIC || resultCode != RESULT_OK || data == null)
            return;
        List<Uri> uris = new ArrayList<Uri>();
        ClipData clip = data.getClipData();
        if (clip != null) {
            for (int i = 0; i < clip.getItemCount(); i++)
                uris.add(clip.getItemAt(i).getUri());
        } else if (data.getData() != null) {
            uris.add(data.getData());
        }
        int[] copied = copyMusic(uris);
        String text = copied[0] == 0 ? "No music added"
                : "Added " + copied[0] + " track" + (copied[0] == 1 ? "" : "s");
        if (copied[1] > 0)
            text += " \u00b7 skipped " + copied[1] + " file"
                    + (copied[1] == 1 ? "" : "s") + " (only MP3, OGG and WAV play)";
        Toast.makeText(this, text, Toast.LENGTH_LONG).show();
    }

    /** Copies picked audio files into User Tracks: {added, skipped}. */
    private int[] copyMusic(List<Uri> uris) {
        File folder = musicFolder();
        if (!folder.isDirectory() && !folder.mkdirs()) {
            Toast.makeText(this, "Could not create " + folder.getAbsolutePath()
                    + ". Grant storage access.", Toast.LENGTH_LONG).show();
            return new int[]{0, uris.size()};
        }
        int copied = 0;
        int skipped = 0;
        for (Uri uri : uris) {
            String name = displayName(uri);
            if (!isMusicFile(name)) {
                skipped++;
                continue;
            }
            // the scan writes backslash-separated paths, so a backslash in the name would break it
            String clean = new File(name).getName().replace('\\', '_');
            if (clean.isEmpty() || clean.equals(".") || clean.equals(".."))
                clean = "track" + (copied + 1) + ".mp3";
            File target = uniqueMusicFile(folder, clean);
            InputStream in = null;
            OutputStream out = null;
            try {
                in = getContentResolver().openInputStream(uri);
                if (in == null)
                    throw new IOException("no stream");
                out = new FileOutputStream(target);
                byte[] buffer = new byte[16384];
                int count;
                while ((count = in.read(buffer)) > 0)
                    out.write(buffer, 0, count);
                copied++;
            } catch (IOException e) {
                skipped++;
                if (target.isFile())
                    target.delete();
                Toast.makeText(this, "Could not read " + name + ": " + e.getMessage(),
                        Toast.LENGTH_LONG).show();
            } finally {
                closeQuietly(in);
                closeQuietly(out);
            }
        }
        return new int[]{copied, skipped};
    }

    private static boolean isMusicFile(String name) {
        if (name == null)
            return false;
        String lower = name.toLowerCase(java.util.Locale.US);
        return lower.endsWith(".mp3") || lower.endsWith(".ogg") || lower.endsWith(".wav");
    }

    /** "song.mp3", then "song (2).mp3" if it is already there. */
    private static File uniqueMusicFile(File folder, String name) {
        File target = new File(folder, name);
        if (!target.exists())
            return target;
        int dot = name.lastIndexOf('.');
        String base = dot > 0 ? name.substring(0, dot) : name;
        String extension = dot > 0 ? name.substring(dot) : "";
        for (int i = 2; i < 1000; i++) {
            target = new File(folder, base + " (" + i + ")" + extension);
            if (!target.exists())
                return target;
        }
        return new File(folder, base + " (new)" + extension);
    }

    private String displayName(Uri uri) {
        String name = null;
        android.database.Cursor cursor = null;
        try {
            cursor = getContentResolver().query(uri, null, null, null, null);
            if (cursor != null && cursor.moveToFirst()) {
                int column = cursor.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME);
                if (column >= 0)
                    name = cursor.getString(column);
            }
        } catch (Exception e) {
            // fall through to the URI's own name
        } finally {
            if (cursor != null)
                cursor.close();
        }
        return name != null ? name : uri.getLastPathSegment();
    }

    private static void closeQuietly(java.io.Closeable stream) {
        if (stream != null) {
            try {
                stream.close();
            } catch (IOException e) {
                // nothing to do
            }
        }
    }

    // ---- the installed build and the log ----------------------------------

    private String installedVersion() {
        try {
            PackageInfo info = getPackageManager().getPackageInfo(getPackageName(), 0);
            return info.versionName + " (" + info.versionCode + ")";
        } catch (Exception e) {
            return "unknown";
        }
    }

    /** The log the native entry point writes: in the game folder, or the default one. */
    private File logFile() {
        File inGame = new File(currentDir(), "port.log");
        File fallback = new File(LauncherSettings.DEFAULT_DIR, "port.log");
        if (inGame.isFile() && (!fallback.isFile() || inGame.length() >= fallback.length()))
            return inGame;
        return fallback.isFile() ? fallback : inGame;
    }

    private void copyLog() {
        File file = logFile();
        if (!file.isFile() || file.length() == 0) {
            Toast.makeText(this, "No log yet. Start the game once, then copy it.", Toast.LENGTH_LONG).show();
            return;
        }
        StringBuilder out = new StringBuilder();
        try (BufferedReader reader = new BufferedReader(new FileReader(file))) {
            char[] buffer = new char[8192];
            int n;
            while ((n = reader.read(buffer)) > 0)
                out.append(buffer, 0, n);
        } catch (IOException e) {
            Toast.makeText(this, "Could not read " + file + ": " + e.getMessage(), Toast.LENGTH_LONG).show();
            return;
        }
        // the end is what matters, and the clipboard has a size limit
        if (out.length() > 200000)
            out.delete(0, out.length() - 200000);
        ClipboardManager clipboard = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        clipboard.setPrimaryClip(ClipData.newPlainText("GTA SA Port log", out.toString()));
        Toast.makeText(this, "Log copied (" + out.length() + " chars) from " + file.getAbsolutePath(),
                Toast.LENGTH_LONG).show();
    }

    // ---- storage access --------------------------------------------------

    private void requestStorageAccess() {
        if (Build.VERSION.SDK_INT >= 30) {
            Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
            intent.setData(Uri.parse("package:" + getPackageName()));
            try {
                startActivity(intent);
            } catch (Exception e) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else {
            requestPermissions(new String[]{Manifest.permission.READ_EXTERNAL_STORAGE}, REQUEST_STORAGE);
        }
    }

    private void showStorageDialog() {
        dismissDialog();
        dialog = new AlertDialog.Builder(this)
                .setTitle("Storage access")
                .setMessage("GTA SA Port reads your own game files from:\n\n" + currentDir().getAbsolutePath()
                        + "\n\nAndroid needs \"All files access\" for that folder.")
                .setPositiveButton("Grant", (d, w) -> {
                    dialog = null;
                    requestStorageAccess();
                })
                .setNegativeButton("Not now", (d, w) -> dialog = null)
                .setCancelable(true)
                .show();
    }

    private void showFilesDialog(File dir) {
        dismissDialog();
        dialog = new AlertDialog.Builder(this)
                .setTitle("Game files needed")
                .setMessage("GTA SA Port does not include the game.\n\n"
                        + "Copy your own GTA San Andreas PC v1.0 files into any folder you like, "
                        + "then point the port at it. The default is:\n\n"
                        + dir.getAbsolutePath()
                        + "\n\nThe folder must contain models/, data/, audio/, anim/, text/ and movies/ "
                        + "(at least models/gta3.img and data/gta.dat).\n\n"
                        + "Use a USB cable from a PC or a file manager to copy them, then tap Recheck. "
                        + "If you already put them somewhere else, tap Choose folder.")
                .setPositiveButton("Recheck", (d, w) -> {
                    dialog = null;
                    updateStatus();
                })
                .setNeutralButton("Choose folder", (d, w) -> {
                    dialog = null;
                    showFolderPicker();
                })
                .setNegativeButton("Close", (d, w) -> dialog = null)
                .setCancelable(true)
                .show();
    }

    private void dismissDialog() {
        if (dialog != null) {
            dialog.dismiss();
            dialog = null;
        }
    }

    // ---- choosing the game folder ----------------------------------------

    /** Where the picker opens: the current folder, its nearest existing parent, or storage. */
    private File pickerStart() {
        File dir = currentDir();
        while (dir != null && !dir.isDirectory())
            dir = dir.getParentFile();
        if (dir == null)
            dir = Environment.getExternalStorageDirectory();
        return dir;
    }

    private void showFolderPicker() {
        dismissDialog();
        new FolderPicker().show(pickerStart());
    }

    /**
     * The game folder if it is already somewhere obvious, so a player who
     * extracted the files into Download or made "GTA San Andreas" does not have
     * to type the path. Looks at the usual names first, then one level deep.
     */
    private File findGameFolder() {
        File ext = Environment.getExternalStorageDirectory();
        String[] names = {"GTA-SA", "GTA SA", "GTA San Andreas", "GTASA", "gta-sa",
                "gta sa", "GTA_SA", "San Andreas", "GTA", "gtasa"};
        List<File> candidates = new ArrayList<File>();
        candidates.add(ext);
        for (String name : names)
            candidates.add(new File(ext, name));
        for (String parent : new String[]{"Download", "Documents", "Games", "GTA"}) {
            File dir = new File(ext, parent);
            candidates.add(dir);
            for (String name : names)
                candidates.add(new File(dir, name));
        }
        for (File dir : candidates) {
            if (dir.isDirectory() && gameFilesPresent(dir))
                return dir;
        }
        int[] budget = {300};
        for (String parent : new String[]{"", "Download", "Documents"}) {
            File found = scanForGameFolder(parent.isEmpty() ? ext : new File(ext, parent), 1, budget);
            if (found != null)
                return found;
        }
        return null;
    }

    private static boolean skipWhenScanning(String name) {
        return name.startsWith(".") || name.equals("Android") || name.equals("DCIM")
                || name.equals("Music") || name.equals("Movies") || name.equals("Pictures")
                || name.equals("Podcasts") || name.equals("Ringtones") || name.equals("Alarms")
                || name.equals("Notifications") || name.equals("Recordings");
    }

    private File scanForGameFolder(File dir, int depth, int[] budget) {
        File[] entries = dir.listFiles();
        if (entries == null)
            return null;
        for (File entry : entries) {
            if (budget[0]-- <= 0)
                return null;
            String name = entry.getName();
            if (!entry.isDirectory() || skipWhenScanning(name))
                continue;
            if (gameFilesPresent(entry))
                return entry;
            if (depth > 0) {
                File found = scanForGameFolder(entry, depth - 1, budget);
                if (found != null)
                    return found;
            }
        }
        return null;
    }

    /** Prefills the field when the saved folder is wrong but the files are somewhere obvious. */
    private boolean autoDetectGameFolder() {
        if (dirField == null)
            return false;
        if (gameFilesPresent(currentDir()))
            return true;
        File found = findGameFolder();
        if (found == null)
            return false;
        dirField.setText(found.getAbsolutePath());
        Toast.makeText(this, "Found the game files in " + found.getAbsolutePath(),
                Toast.LENGTH_LONG).show();
        return true;
    }

    /** A simple in-app folder browser, so nobody has to type a path by hand. */
    private final class FolderPicker {
        private final File[] dir = new File[1];
        private final List<File> children = new ArrayList<File>();
        private TextView pathView;
        private TextView stateView;
        private ArrayAdapter<String> adapter;

        void show(File start) {
            dir[0] = start;

            LinearLayout layout = new LinearLayout(GateActivity.this);
            layout.setOrientation(LinearLayout.VERTICAL);
            layout.setPadding(dp(20), dp(10), dp(20), dp(0));

            pathView = text("", 14, 0xFFE8ECEE, true);
            stateView = text("", 12, 0xFF9AA4AA, false);
            stateView.setPadding(0, dp(2), 0, dp(8));

            LinearLayout nav = new LinearLayout(GateActivity.this);
            nav.setOrientation(LinearLayout.HORIZONTAL);
            Button up = new Button(GateActivity.this);
            up.setText("Up");
            up.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    File parent = dir[0].getParentFile();
                    if (parent != null) {
                        dir[0] = parent;
                        refresh();
                    }
                }
            });
            Button newFolder = new Button(GateActivity.this);
            newFolder.setText("New folder");
            newFolder.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    newFolderDialog();
                }
            });
            LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0,
                    ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            half.setMargins(0, 0, dp(8), 0);
            nav.addView(up, half);
            nav.addView(newFolder, new LinearLayout.LayoutParams(0,
                    ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            adapter = new ArrayAdapter<String>(GateActivity.this,
                    android.R.layout.simple_list_item_1);
            ListView list = new ListView(GateActivity.this);
            list.setAdapter(adapter);
            list.setOnItemClickListener((parent, view, position, id) -> {
                if (position >= 0 && position < children.size()) {
                    dir[0] = children.get(position);
                    refresh();
                }
            });

            layout.addView(pathView, matchWrap());
            layout.addView(stateView, matchWrap());
            layout.addView(nav, matchWrap());
            layout.addView(list, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, dp(250)));

            dialog = new AlertDialog.Builder(GateActivity.this)
                    .setTitle("Choose the game folder")
                    .setView(layout)
                    .setPositiveButton("Use this folder", (d, w) -> {
                        dialog = null;
                        dirField.setText(dir[0].getAbsolutePath());
                        updateStatus();
                    })
                    .setNegativeButton("Cancel", (d, w) -> dialog = null)
                    .setCancelable(true)
                    .create();
            dialog.show();
            refresh();
        }

        void refresh() {
            pathView.setText(dir[0].getAbsolutePath());
            boolean valid = gameFilesPresent(dir[0]);
            stateView.setText(valid
                    ? "Game files found here \u2713"
                    : "No models/gta3.img and data/gta.dat here yet");
            stateView.setTextColor(valid ? 0xFF9BE59B : 0xFF9AA4AA);

            children.clear();
            adapter.clear();
            File[] entries = dir[0].listFiles();
            if (entries == null) {
                adapter.add("Cannot read this folder \u2014 grant storage access first");
                adapter.notifyDataSetChanged();
                return;
            }
            List<File> dirs = new ArrayList<File>();
            for (File entry : entries) {
                if (entry.isDirectory() && !entry.getName().startsWith("."))
                    dirs.add(entry);
            }
            Collections.sort(dirs, new Comparator<File>() {
                @Override
                public int compare(File a, File b) {
                    return a.getName().compareToIgnoreCase(b.getName());
                }
            });
            if (dirs.size() > 300)
                dirs = dirs.subList(0, 300);
            children.addAll(dirs);
            for (File d : children) {
                adapter.add(d.getName()
                        + (gameFilesPresent(d) ? "    \u2713 game files" : ""));
            }
            adapter.notifyDataSetChanged();
        }

        void newFolderDialog() {
            final EditText input = new EditText(GateActivity.this);
            input.setSingleLine(true);
            input.setHint("Folder name, e.g. GTA-SA");
            new AlertDialog.Builder(GateActivity.this)
                    .setTitle("New folder in " + dir[0].getName())
                    .setView(input)
                    .setPositiveButton("Create", (d, w) -> {
                        String name = input.getText().toString().trim();
                        if (name.isEmpty())
                            return;
                        File created = new File(dir[0], name);
                        if (created.isDirectory() || created.mkdir()) {
                            dir[0] = created;
                            refresh();
                        } else {
                            Toast.makeText(GateActivity.this,
                                    "Could not create the folder here. Grant storage access "
                                            + "or pick another place.",
                                    Toast.LENGTH_LONG).show();
                        }
                    })
                    .setNegativeButton("Cancel", null)
                    .show();
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if (requestCode == REQUEST_STORAGE)
            updateStatus();
    }
}
