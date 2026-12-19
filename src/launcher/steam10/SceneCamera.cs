using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

[assembly: AssemblyTitle("Poe2Tpc • Steam 1.0")]
[assembly: AssemblyDescription("Third-person WASD camera and area skies")]
[assembly: AssemblyVersion("1.0.2.0")]

namespace Poe2Tpc
{
    internal sealed class SceneCamera : Form
    {
        static readonly Color Back = Color.FromArgb(26, 25, 24), Card = Color.FromArgb(39, 37, 35);
        static readonly Color Ink = Color.FromArgb(246, 238, 221), Accent = Color.FromArgb(229, 186, 117);
        static readonly Color Subtle = Color.FromArgb(202, 192, 174), Edge = Color.FromArgb(101, 85, 63);
        readonly string prefs = Path.Combine(SteamSession.Home, "view.txt");
        readonly Panel options = new Panel();
        readonly Label status, estimate;
        Label tiltLabel;
        readonly NumericUpDown tilt, turn, zoom, terrain, props, sensitivity, pitchSensitivity, shoulder, aim;
        readonly CheckBox fixedView, orbit, skies, fog, auto, invertX, invertY, hold, rawMouse;
        readonly ComboBox reticle, palette;
        readonly Label help;
        readonly Button check, restore, play, reset;
        LiveControls live;
        readonly Panel diagram;
        CancellationTokenSource cancel;
        bool playing, filling, autoStarted;

        static Label TextAt(Control owner, string value, int x, int y, int w, int h, Color color,
            float size = 9.5f, FontStyle style = FontStyle.Regular, string face = "Segoe UI")
        {
            var label = new Label { Bounds = new Rectangle(x,y,w,h), Text = value, Font = new Font(face,size,style),
                ForeColor = color, BackColor = Color.Transparent, UseMnemonic = false };
            owner.Controls.Add(label);
            return label;
        }

        static Button ActionAt(Control owner, string text, int x, int y, int width, int height, bool primary = false)
        {
            var button = new Button { Bounds = new Rectangle(x,y,width,height), Text = text,
                FlatStyle = FlatStyle.Flat, Font = new Font("Segoe UI",9.5f,FontStyle.Bold),
                BackColor = primary ? Accent : Card, ForeColor = primary ? Back : Ink,
                UseVisualStyleBackColor = false, Cursor = Cursors.Hand };
            button.FlatAppearance.BorderColor = primary ? Accent : Edge;
            button.FlatAppearance.MouseOverBackColor = primary ? Color.FromArgb(248,209,143) : Color.FromArgb(65,57,49);
            owner.Controls.Add(button);
            return button;
        }

        // The Windows disabled text color can disappear on a dark panel.
        sealed class OptionBox : CheckBox
        {
            protected override void OnPaint(PaintEventArgs e)
            {
                if (Enabled || SystemInformation.HighContrast) {
                    base.OnPaint(e);
                    return;
                }
                // CheckBox is opaque in the standard style. Its off-screen
                // buffer may have painted a different control last frame.
                e.Graphics.Clear(Parent == null ? Card : Parent.BackColor);
                int size = Math.Max(12, Height/2);
                var box = new Rectangle(0,(Height-size)/2,size,size);
                ControlPaint.DrawCheckBox(e.Graphics,box,ButtonState.Inactive |
                    (Checked ? ButtonState.Checked : ButtonState.Normal));
                int x = size+Math.Max(4,size/3);
                TextRenderer.DrawText(e.Graphics,Text,Font,new Rectangle(x,0,Width-x,Height),
                    Color.FromArgb(174,167,155),TextFormatFlags.NoPrefix | TextFormatFlags.Left |
                    TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine | TextFormatFlags.EndEllipsis);
            }
        }

        CheckBox Switch(string text, int x, int y, int width)
        {
            var box = new OptionBox { Text = text, Bounds = new Rectangle(x,y,width,26),
                Font = new Font("Segoe UI",10f,FontStyle.Bold), ForeColor = Ink, FlatStyle = FlatStyle.Standard };
            options.Controls.Add(box);
            return box;
        }

        NumericUpDown Number(string name, int x, int y, int width, int min, int max, int step)
        {
            var caption=TextAt(options,name,x-2,y,width+4,24,Subtle);
            if (name=="Pitch (°)") tiltLabel=caption;
            var n = new NumericUpDown { Minimum = min, Maximum = max, Increment = step, AccessibleName = name,
                Bounds = new Rectangle(x,y+24,width,30), BackColor = Back, ForeColor = Ink,
                Font = new Font("Segoe UI",11f), BorderStyle = BorderStyle.FixedSingle, TextAlign = HorizontalAlignment.Center };
            options.Controls.Add(n);
            return n;
        }

        ComboBox Choice(string label, int x, int width, params string[] names)
        {
            TextAt(options,label,x-2,177,width+3,24,Subtle);
            var box=new ComboBox {
                AccessibleName=label, Bounds=new Rectangle(x,201,width,28),
                BackColor=Back, ForeColor=Ink, Font=new Font("Segoe UI",10f),
                DropDownStyle=ComboBoxStyle.DropDownList, FlatStyle=FlatStyle.Flat
            };
            box.Items.AddRange(names);
            options.Controls.Add(box);
            box.SelectedIndexChanged+=delegate { UpdateEstimate(); };
            return box;
        }

        internal SceneCamera()
        {
            SuspendLayout();
            Text = "Poe2Tpc  |  Steam 1.0  •  Pinned 1.0.0c";
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            AutoScaleDimensions = new SizeF(96F,96F);
            AutoScaleMode = AutoScaleMode.Dpi;
            ClientSize = new Size(654,720);
            BackColor = Back;
            ForeColor = Ink;
            Font = new Font("Segoe UI",9.5f);
            TextAt(this,"POE2TPC      /      STEAM  1.0      /      EXPERIMENTAL",24,18,585,22,Accent,9f,FontStyle.Bold);
            TextAt(this,"Third-person camera",22,41,460,43,Ink,21f,FontStyle.Regular,"Georgia");
            reset = ActionAt(this,"Defaults",521,38,108,33);
            reset.Click += delegate {
                if (cancel == null) LoadValues(new ViewSettings());
                else if (playing && live != null) {
                    LoadPreview(new ViewSettings { Reticle=live.HasReticle });
                    SaveControls(LiveControls.Fields.Pose);
                }
            };
            options.Bounds = new Rectangle(24,94,606,409);
            options.BackColor = Card;
            Controls.Add(options);
            fixedView = Switch("Third person",18,12,142);
            orbit = Switch("WASD mouse orbit",175,12,212);
            tilt = Number("Pitch (°)",19,50,113,7,58,1);
            turn = Number("Yaw (°)",151,50,100,-180,180,15);
            zoom = Number("Zoom limit (%)",271,50,117,10,165,5);
            diagram = new Panel { Bounds = new Rectangle(408,13,179,83), BackColor = Back };
            diagram.Paint += DrawDiagram;
            options.Controls.Add(diagram);
            estimate = TextAt(options,"",404,99,190,23,Accent,9f);
            estimate.TextAlign = ContentAlignment.MiddleCenter;
            sensitivity = Number("Turn speed (%)",19,115,113,10,300,10);
            pitchSensitivity = Number("Look speed (%)",151,115,100,10,300,10);
            invertX = Switch("Invert X",271,116,114);
            invertY = Switch("Invert Y",271,142,114);
            auto = Switch("Auto capture",415,116,169);
            hold = Switch("Hold Alt to free",415,142,169);
            shoulder = Number("Shoulder (%)",19,177,113,-14,14,1);
            shoulder.DecimalPlaces = 1;
            shoulder.Increment = 0.5m;
            aim = Number("Sight Y (%)",144,177,84,45,56,1);
            reticle = Choice("Reticle",241,100,"Off","Chevron","Diamond","Cross","Dot","Ring","Triangle");
            palette = Choice("Color",354,100,"Blue-white","Cyan","Yellow","Green","Red","Orange","Magenta");
            rawMouse = Switch("Raw mouse",467,200,123);
            help = TextAt(options,"",17,241,574,48,Accent,9.5f);
            options.Controls.Add(new Panel { Bounds = new Rectangle(18,295,569,1), BackColor = Edge });
            skies = Switch("Area skies",18,328,130);
            fog = Switch("Clear fog",161,328,130);
            terrain = Number("Terrain distance",309,314,144,0,19800,100);
            props = Number("Props (0–5)",471,314,114,0,5,1);
            TextAt(options,"Set terrain or props to 0 to keep the game’s original distance.",17,377,575,25,Subtle,9f);
            TextAt(this,"Orbit adjusts this mod’s camera data in the running client. GGG restricts client changes without written approval. Online use can put your account at risk.",23,518,609,50,Subtle,9.5f);
            status = TextAt(this,"",24,573,605,75,Accent,9.5f);
            check = ActionAt(this,"Check files",24,658,139,40);
            restore = ActionAt(this,"Restore files",175,658,143,40);
            play = ActionAt(this,"Start via Steam",410,658,220,40,true);
            check.Click += delegate { Run(Job.Check); };
            restore.Click += delegate { Run(Job.Restore); };
            play.Click += delegate {
                if (cancel == null) Run(Job.Play);
                else if (!playing) cancel.Cancel();
                else if (live != null) MinimizeControls();
            };
            fixedView.CheckedChanged += delegate { UpdateEstimate(); };
            orbit.CheckedChanged += delegate { UpdateEstimate(); };
            foreach (var control in new[] { tilt, zoom, turn }) control.ValueChanged += delegate { UpdateEstimate(); };
            hold.CheckedChanged += delegate { UpdateEstimate(); };
            LoadValues(ViewSettings.Load(prefs));
            foreach (var control in new[] { sensitivity, shoulder, aim, zoom, tilt, turn })
                control.ValueChanged += MouseChanged;
            pitchSensitivity.ValueChanged += MouseChanged;
            reticle.SelectedIndexChanged += MouseChanged;
            palette.SelectedIndexChanged += MouseChanged;
            foreach (var box in new[] { invertX, invertY, auto, hold }) box.CheckedChanged += MouseChanged;
            try {
                string root = SteamSession.Find();
                if (AreaSkyFiles.HasSession(root)) status.Text = "Previous session found. Close the game, then choose Restore files.";
                else status.Text = "Steam build " + SteamManifest.Installed(root) +
                    " found. Opening the launcher closes a running game, patches it and relaunches it automatically.";
            } catch (Exception e) { status.Text = e.Message; }
            Shown += delegate {
                if (cancel == null && !autoStarted) { autoStarted = true; Run(Job.Play); }
            };
            FormClosing += delegate(object sender, FormClosingEventArgs e) {
                if (cancel == null || e.CloseReason == CloseReason.WindowsShutDown) return;
                e.Cancel = true;
                if (playing) MinimizeControls();
                else { cancel.Cancel(); status.Text = "Finishing the current file operation..."; }
            };
            ResumeLayout(true);
        }

        void LoadMouse(ViewSettings v)
        {
            reticle.SelectedIndex = v.Reticle ? v.Style+1 : 0;
            palette.SelectedIndex = v.ColorIndex;
            auto.Checked = v.Auto;
            hold.Checked = v.HoldAlt;
            shoulder.Value = v.Shoulder / 10m;
            aim.Value = v.Aim;
            sensitivity.Value = v.Sensitivity;
            pitchSensitivity.Value = v.PitchSensitivity;
            invertX.Checked = v.InvertX;
            invertY.Checked = v.InvertY;
        }

        void LoadValues(ViewSettings v)
        {
            fixedView.Checked = v.Camera;
            orbit.Checked = v.Orbit;
            rawMouse.Checked = v.RawMouse;
            LoadMouse(v);
            tilt.Value = v.Tilt; turn.Value = v.Heading; zoom.Value = v.Zoom;
            terrain.Value = v.Terrain; props.Value = v.Props;
            skies.Checked = v.Skies; fog.Checked = v.Fog;
            UpdateEstimate();
        }

        ViewSettings Values()
        {
            return new ViewSettings { Camera = fixedView.Checked, Tilt = (int)tilt.Value, Heading = (int)turn.Value,
                Zoom = (int)zoom.Value, Terrain = (int)terrain.Value, Props = (int)props.Value,
                Skies = skies.Checked, Fog = fog.Checked, Orbit = orbit.Checked, Auto = auto.Checked,
                Sensitivity = (int)sensitivity.Value, PitchSensitivity = (int)pitchSensitivity.Value,
                InvertX = invertX.Checked, InvertY = invertY.Checked, HoldAlt = hold.Checked,
                Shoulder = (int)Math.Round(shoulder.Value*10), Aim = (int)aim.Value,
                Reticle = reticle.SelectedIndex>0, RawMouse = rawMouse.Checked,
                Style = reticle.SelectedIndex>0 ? reticle.SelectedIndex-1 : 1, ColorIndex = palette.SelectedIndex };
        }

        double Elevation()
        {
            if (fixedView.Checked && orbit.Checked) return (double)tilt.Value*CameraPose.Degree;
            return fixedView.Checked ? ViewSettings.Elevation((int)tilt.Value, (int)zoom.Value)
                                     : ViewSettings.Elevation(0, 100);
        }

        void UpdateEstimate()
        {
            fixedView.Enabled = skies.Enabled = fog.Enabled = terrain.Enabled = props.Enabled = !playing;
            rawMouse.Enabled = !playing && fixedView.Checked && orbit.Checked;
            reticle.Enabled = fixedView.Checked && orbit.Checked && (!playing || (live!=null && live.HasReticle));
            palette.Enabled = reticle.Enabled && reticle.SelectedIndex>0;
            tiltLabel.Text=tilt.AccessibleName=orbit.Checked ? "Pitch (°)" : "Lower view (°)";
            tilt.Minimum=orbit.Checked ? 7 : 1;
            tilt.Maximum=orbit.Checked ? 58 : 26;
            zoom.Maximum=orbit.Checked ? 165 : 100;
            orbit.Enabled = !playing && fixedView.Checked;
            tilt.Enabled = turn.Enabled = zoom.Enabled = fixedView.Checked && (!playing || orbit.Checked);
            shoulder.Enabled = aim.Enabled = sensitivity.Enabled = pitchSensitivity.Enabled = invertX.Enabled = invertY.Enabled =
                hold.Enabled = auto.Enabled = fixedView.Checked && orbit.Checked;
            help.Text = !fixedView.Checked ? "Using the game's original camera and controls." :
                !orbit.Checked ? "Fixed heading. Use the mouse wheel to zoom." :
                playing ? "Edits take effect on recapture. F10 minimizes this window.\r\nReturn to the game and tap Left Alt to resume orbit." :
                "WASD moves. F4 swaps shoulders. Wheel zooms. PgUp/PgDn adjust range.\r\n" +
                (hold.Checked ? "Hold Left Alt to free the pointer. Release to resume." :
                    "Tap Left Alt to free the pointer or resume orbit.") + " F10 opens settings.";
            estimate.Text = fixedView.Checked ? (Elevation()*180/Math.PI).ToString("F1") + "° down" : "Original camera";
            diagram.Invalidate();
        }

        void DrawDiagram(object sender, PaintEventArgs e)
        {
            var g = e.Graphics;
            g.ScaleTransform(diagram.Width/179f,diagram.Height/83f);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            float length = 70f + (fixedView.Checked ? (float)zoom.Value : 100f)*0.39f;
            length = Math.Min(length, 54f/(float)Math.Sin(Elevation()));
            float x = 149f - length*(float)Math.Cos(Elevation()), y = 64f - length*(float)Math.Sin(Elevation());
            using (var guide = new Pen(Edge,1.3f))
            using (var ray = new Pen(Accent,1.6f))
            using (var bright = new SolidBrush(Accent))
            using (var dim = new SolidBrush(Color.FromArgb(42,Accent))) {
                g.DrawLine(guide,10,70,168,70);
                g.FillPolygon(dim,new[] {new PointF(x,y),new PointF(149,37),new PointF(149,70)});
                g.DrawLine(ray,x,y,149,64);
                g.DrawLine(guide,x,y+6,x,70);
                g.FillRectangle(bright,x-10,y-5,11,10);
                g.FillPolygon(bright,new[] {new PointF(x+2,y),new PointF(x+9,y-5),new PointF(x+9,y+5)});
                g.DrawLine(ray,149,45,149,67);
                g.DrawLine(ray,141,53,157,53);
                g.FillEllipse(bright,145,36,8,8);
                if (fixedView.Checked && orbit.Checked && reticle.SelectedIndex>0 && palette.SelectedIndex>=0)
                    PointerDisplay.DrawSight(g,17,17,reticle.SelectedIndex-1,palette.SelectedIndex);
            }
        }

        void LoadPreview(ViewSettings values)
        {
            filling=true;
            try {
                LoadMouse(values);
                tilt.Value=values.Tilt;
                turn.Value=values.Heading;
                zoom.Value=values.Zoom;
            } finally { filling=false; }
        }

        void MouseChanged(object sender, EventArgs e)
        {
            if (live==null || !playing || filling) return;
            SaveControls(sender==tilt ? LiveControls.Fields.Pitch :
                sender==turn ? LiveControls.Fields.Heading :
                sender==zoom ? LiveControls.Fields.Range :
                sender==shoulder ? LiveControls.Fields.Shoulder : LiveControls.Fields.None);
        }

        void SaveControls(LiveControls.Fields field)
        {
            var values=Values();
            if (!live.HasReticle) values.Reticle=false;
            live.Edit(values,field);
            var display=live.Pointer as PointerDisplay;
            if (display!=null) display.Appearance(values);
            try { live.Current.Save(prefs); }
            catch (Exception ex) {
                status.Text = "Changed for this session only. " + ex.Message;
                LogError(ex);
            }
        }

        void OpenControls()
        {
            if (IsDisposed || !IsHandleCreated) return;
            BeginInvoke((Action)delegate {
                if (!playing || live == null) return;
                // Windows can leave the game in front when activation is
                // requested from a background launcher. Only raise the panel
                // for an explicit F10 request. A second tap dismisses it even
                // when keyboard focus has stayed in the game.
                if (TopMost && WindowState != FormWindowState.Minimized) {
                    MinimizeControls();
                    return;
                }
                LoadPreview(live.Snapshot);
                WindowState = FormWindowState.Normal;
                Show();
                TopMost = true;
                BringToFront();
                Activate();
                sensitivity.Focus();
            });
        }

        protected override void OnDeactivate(EventArgs e)
        {
            base.OnDeactivate(e);
            if (TopMost) TopMost = false;
        }

        protected override void OnResize(EventArgs e)
        {
            base.OnResize(e);
            if (WindowState == FormWindowState.Minimized && TopMost) TopMost = false;
        }

        void MinimizeControls()
        {
            ValidateChildren();
            TopMost = false;
            WindowState = FormWindowState.Minimized;
        }

        protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
        {
            if (keyData == Keys.F10 && playing && live != null) {
                MinimizeControls();
                return true;
            }
            return base.ProcessCmdKey(ref msg, keyData);
        }

        void Progress(string message)
        {
            if (IsDisposed || !IsHandleCreated) return;
            BeginInvoke((Action)delegate {
                status.Text = message;
                if (TopMost && message == "Orbit active.") MinimizeControls();
                if (message.StartsWith("Game process",StringComparison.Ordinal)) {
                    playing = true;
                    play.Enabled = options.Enabled = reset.Enabled = live != null;
                    play.Text = live == null ? "Game running" : "Minimize  (F10)";
                    reset.Text = live == null ? "Defaults" : "Reset view";
                    UpdateEstimate();
                }
            });
        }

        async void Run(Job job)
        {
            if (cancel != null) return;
            var values = Values();
            live = job == Job.Play && values.Camera && values.Orbit
                ? new LiveControls(values, OpenControls) : null;
            PointerDisplay display = null;
            cancel = new CancellationTokenSource();
            reset.Enabled = options.Enabled = check.Enabled = restore.Enabled = false;
            play.Enabled = job == Job.Play;
            play.Text = job == Job.Play ? "Cancel startup" : "Working...";
            status.ForeColor = Accent;
            status.Text = "Checking Steam...";
            try {
                if (live != null && (values.Reticle || values.RawMouse)) {
                    display = new PointerDisplay(values);
                    live.Pointer = display;
                }
                if (job != Job.Restore) {
                    Directory.CreateDirectory(SteamSession.Home);
                    values.Save(prefs);
                }
                string result = await Task.Run(delegate { return SteamSession.Run(job, values, Progress, cancel.Token, live); });
                if (job == Job.Check) {
                    string[] lines = result.Split(new[] {'\n','\r'},StringSplitOptions.RemoveEmptyEntries);
                    status.Text = lines[0] + "  •  Check passed." +
                        (lines.Length > 1 ? "\r\n" + lines[1] : "") +
                        (result.Contains("Scenery note:") ? "\r\nSome optional scenery was skipped. See launcher.log for details." : "");
                } else status.Text = result;
            } catch (OperationCanceledException) {
                status.Text = "Cancelled. Check files is available without starting the game.";
            } catch (Exception ex) {
                status.ForeColor = Color.FromArgb(246,165,139);
                status.Text = ex.Message;
                LogError(ex);
            } finally {
                if (display != null) display.Dispose();
                cancel.Dispose();
                cancel = null;
                if (playing && WindowState == FormWindowState.Minimized)
                    WindowState = FormWindowState.Normal;
                TopMost = false;
                playing = false;
                if (live!=null) LoadValues(live.Current);
                live = null;
                reset.Text = "Defaults";
                UpdateEstimate();
                reset.Enabled = options.Enabled = check.Enabled = restore.Enabled = play.Enabled = true;
                play.Text = "Start via Steam";
            }
        }

        static void LogError(Exception e)
        {
            try {
                Directory.CreateDirectory(SteamSession.Home);
                File.AppendAllText(Path.Combine(SteamSession.Home,"launcher.log"),DateTime.Now.ToString("s")+" "+e+Environment.NewLine);
            } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }

        [STAThread]
        static int Main(string[] args)
        {
            try {
                if (args.Length == 1 && args[0] == "--check") {
                    // WinExe has no console code page. Write UTF-8 directly to redirected handles.
                    var utf8 = new System.Text.UTF8Encoding(false);
                    Console.SetOut(new StreamWriter(Console.OpenStandardOutput(),utf8) { AutoFlush = true });
                    Console.SetError(new StreamWriter(Console.OpenStandardError(),utf8) { AutoFlush = true });
                    var values = ViewSettings.Load(Path.Combine(SteamSession.Home,"view.txt"));
                    Console.WriteLine(SteamSession.Run(Job.Check,values,Console.WriteLine,CancellationToken.None));
                    Console.WriteLine("Offline check passed. The installed asset index is unchanged.");
                    return 0;
                }
                if (args.Length != 0) { Console.Error.WriteLine("Only --check is supported."); return 2; }
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                using (var window = new SceneCamera()) Application.Run(window);
                return 0;
            } catch (Exception e) {
                LogError(e);
                if (args.Length == 0) MessageBox.Show(e.Message,"Poe2Tpc",MessageBoxButtons.OK,MessageBoxIcon.Error);
                else Console.Error.WriteLine(e.Message);
                return 1;
            }
        }
    }
}
