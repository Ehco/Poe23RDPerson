using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Poe2Tpc
{
    // A tiny click-through window. It never receives focus or forwards input.
    // Only the default in-game pointer has a small fallback point. Other apps
    // keep their normal cursors, including when using more than one monitor.
    internal sealed class PointerDisplay : Form, IGamePointer
    {
        const int WM_INPUT = 0x00ff;
        const uint InputData = 0x10000003, InputSink = 0x100, Remove = 1;
        const int Transparent=0x20, ToolWindow=0x80, Layered=0x80000, NoActivate=0x08000000;
        [StructLayout(LayoutKind.Sequential)]
        struct Device { public ushort Page, Usage; public uint Flags; public IntPtr Target; }
        [StructLayout(LayoutKind.Sequential)]
        struct Header { public uint Type, Size; public IntPtr Device, Param; }
        // RAWMOUSE has a 4-byte union aligned after its 16-bit flags field.
        [StructLayout(LayoutKind.Sequential)]
        struct Packet {
            public Header Info;
            public ushort Flags, Pad;
            public uint Buttons, RawButtons;
            public int X, Y;
            public uint Extra;
        }
        [DllImport("user32.dll", SetLastError=true)]
        static extern bool RegisterRawInputDevices(ref Device devices, uint count, uint size);
        [DllImport("user32.dll")]
        static extern uint GetRawInputData(IntPtr input, uint command, out Packet data, ref uint size, uint headerSize);
        [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
        static readonly uint HeaderSize = (uint)Marshal.SizeOf(typeof(Header));
        static readonly uint DataSize = (uint)Marshal.SizeOf(typeof(Packet));
        static readonly uint DeviceSize = (uint)Marshal.SizeOf(typeof(Device));
        readonly MouseCounts counts = new MouseCounts();
        readonly object gate = new object();
        readonly bool showSight, raw;
        readonly IntPtr sink;
        IntPtr target, owner;
        int px, py;
        bool registered, orbit, drawingSight, queued, closed;

        static readonly Color[] SightColors = {
            Color.FromArgb(183,186,204), Color.FromArgb(30,180,230), Color.FromArgb(255,210,60),
            Color.FromArgb(120,230,120), Color.FromArgb(240,90,90), Color.FromArgb(255,150,60),
            Color.FromArgb(230,120,220)
        };
        int style=1, color;
        bool visibleSight;

        // Palette and 1080p shapes follow the 0.5.5 reticle overlay. Both the
        // preview and the in-game overlay draw about exactly the same pixel.
        internal static void DrawSight(Graphics g, int x, int y, int shape, int palette)
        {
            Color tint=SightColors[palette];
            using (var edge = new Pen(Color.FromArgb(22,20,18),shape==0 ? 5 : 4))
            using (var line = new Pen(tint,shape==0 ? 3 : 2)) {
                foreach (var p in new[]{ edge, line }) {
                    p.LineJoin=LineJoin.Round;
                    switch (shape) {
                        case 0:
                            g.DrawLines(p,new[]{ new Point(x-10,y+6), new Point(x,y-4), new Point(x+10,y+6) });
                            break;
                        case 1:
                            g.DrawPolygon(p,new[]{ new Point(x,y-6), new Point(x+6,y), new Point(x,y+6), new Point(x-6,y) });
                            break;
                        case 2:
                            g.DrawLine(p,x,y-12,x,y-5); g.DrawLine(p,x,y+5,x,y+12);
                            g.DrawLine(p,x-12,y,x-5,y); g.DrawLine(p,x+5,y,x+12,y);
                            break;
                        case 3:
                            int radius=p==edge ? 4 : 3;
                            using(var fill=new SolidBrush(p.Color))
                                g.FillEllipse(fill,x-radius,y-radius,radius*2,radius*2);
                            break;
                        case 4:
                            g.DrawEllipse(p,x-9,y-9,18,18);
                            break;
                        default:
                            g.DrawPolygon(p,new[]{ new Point(x,y-9), new Point(x+9,y+7), new Point(x-9,y+7) });
                            break;
                    }
                }
            }
        }

        internal void Appearance(ViewSettings v)
        {
            style=v.Style;
            color=v.ColorIndex;
            visibleSight=v.Reticle;
            Invalidate();
        }

        internal PointerDisplay(ViewSettings settings)
        {
            showSight = settings.Reticle;
            raw = settings.RawMouse;
            FormBorderStyle = FormBorderStyle.None;
            AutoScaleMode = AutoScaleMode.None;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.Manual;
            TopMost = true;
            Size = new Size(36,36);
            BackColor = TransparencyKey = Color.FromArgb(252,1,253);
            DoubleBuffered = true;
            sink = Handle;
            Appearance(settings);
        }

        protected override bool ShowWithoutActivation { get { return true; } }
        protected override CreateParams CreateParams
        {
            get {
                var cp=base.CreateParams;
                cp.ExStyle |= Transparent | ToolWindow | Layered | NoActivate;
                return cp;
            }
        }

        // Only mouse movement during foreground orbit is of interest. No
        // registration for the keyboard and no suppression of native input.
        void SelectDevice(IntPtr game)
        {
            if (owner == game || !raw) return;
            owner = game;
            counts.Select(owner);
            if (game==IntPtr.Zero && !registered) return;
            var device = new Device { Page=1, Usage=2, Flags=game!=IntPtr.Zero ? InputSink : Remove,
                                      Target=game!=IntPtr.Zero ? sink : IntPtr.Zero };
            registered = RegisterRawInputDevices(ref device,1,DeviceSize) && game!=IntPtr.Zero;
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg==WM_INPUT && raw) {
                uint size = DataSize;
                Packet p;
                if (GetRawInputData(m.LParam,InputData,out p,ref size,HeaderSize)==DataSize &&
                        p.Info.Type==0) {
                    IntPtr active=GetForegroundWindow();
                    if ((p.Buttons & 0x0400)!=0)
                        counts.Scroll(active,unchecked((short)(p.Buttons>>16)));
                    if (p.Info.Device!=IntPtr.Zero && (p.Flags & 1)==0)
                        counts.Push(active,p.X,p.Y);
                }
            }
            base.WndProc(ref m);
        }

        public bool RawAvailable { get { return registered; } }

        public bool ReadMotion(out int dx, out int dy, out int wheel)
        {
            return counts.Read(out dx,out dy,out wheel);
        }

        public void UpdateWindow(IntPtr game, bool captured, int x, int y)
        {
            SelectDevice(captured ? game : IntPtr.Zero);
            if (!showSight) return;
            lock (gate) {
                if (closed || (target==game && orbit==captured && px==x && py==y)) return;
                target=game; orbit=captured; px=x; py=y;
                if (queued) return;
                queued=true;
            }
            try { BeginInvoke((Action)RefreshDisplay); }
            catch (InvalidOperationException) { lock(gate) queued=false; }
        }

        void RefreshDisplay()
        {
            bool captured;
            int x,y;
            IntPtr game;
            lock(gate) {
                queued=false;
                if (closed) return;
                game=target; captured=orbit; x=px; y=py;
            }
            if (game==IntPtr.Zero || GetForegroundWindow()!=game) {
                if (Visible) Hide();
                return;
            }
            if (drawingSight!=captured) { drawingSight=captured; Invalidate(); }
            Location = new Point(x-(captured ? 18 : 2), y-(captured ? 18 : 2));
            if (!Visible) Show();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g=e.Graphics;
            g.SmoothingMode=SmoothingMode.None;
            if (drawingSight) {
                if (visibleSight) DrawSight(g,18,18,style,color);
            } else {
                Point[] arrow = { new Point(2,2),new Point(3,25),new Point(9,19),new Point(14,30),
                    new Point(19,28),new Point(14,17),new Point(23,17) };
                using (var edge = new Pen(Color.FromArgb(24,18,10),2))
                using (var inside = new SolidBrush(Color.FromArgb(255,241,208))) {
                    g.FillPolygon(inside,arrow);
                    g.DrawPolygon(edge,arrow);
                    g.DrawLine(Pens.White,4,6,5,19);
                }
            }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing) {
                lock (gate) closed=true;
                SelectDevice(IntPtr.Zero);
            }
            base.Dispose(disposing);
        }
    }
}
