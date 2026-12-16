using System;
using Microsoft.Win32.SafeHandles;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace Poe2Tpc
{
    // The GUI publishes complete settings snapshots. The pointer thread does
    // not read controls on the Forms thread.
    internal sealed class LiveControls
    {
        [Flags]
        internal enum Fields { None=0, Pitch=1, Heading=2, Range=4, Shoulder=8, Pose=15 }
        readonly object sync=new object();
        internal readonly Action Open;
        internal readonly bool HasReticle;
        internal IGamePointer Pointer { get; set; }
        internal volatile ViewSettings Snapshot;
        internal volatile ViewSettings Current;
        Fields pending;

        internal LiveControls(ViewSettings values, Action open)
        {
            Current=Snapshot=values;
            HasReticle=values.Reticle;
            Open=open;
        }

        // Save only deliberate edits. A wheel extension or F4 swap belongs
        // to this run unless that field is changed in the settings window.
        internal void Edit(ViewSettings values, Fields fields)
        {
            lock(sync) {
                ViewSettings changed=values.Copy();
                if ((fields & Fields.Pitch)==0) changed.Tilt=Current.Tilt;
                if ((fields & Fields.Heading)==0) changed.Heading=Current.Heading;
                if ((fields & Fields.Range)==0) changed.Zoom=Current.Zoom;
                if ((fields & Fields.Shoulder)==0) changed.Shoulder=Current.Shoulder;
                pending|=fields;
                Current=changed;
                Snapshot=values;
            }
        }

        internal Fields Receive(out ViewSettings settings)
        {
            lock(sync) {
                settings=Current;
                var fields=pending;
                pending=Fields.None;
                return fields;
            }
        }

        internal void Remember(OrbitMotion view)
        {
            lock(sync) {
                if (pending!=Fields.None) return;
                var s=Current.Copy();
                s.Heading=(int)Math.Round(view.DisplayHeading/CameraPose.Degree);
                s.Tilt=(int)Math.Round(view.DisplayPitch/CameraPose.Degree);
                s.Shoulder=(int)Math.Round(view.TargetShoulder);
                s.Zoom=(int)Math.Round(view.TargetRange*100);
                Snapshot=s;
            }
        }
    }

    // Orbit and free cursor are separate modes. The projection and the actual
    // game pointer always agree. Looking around never selects a steering point.
    internal sealed class OrbitModel
    {
        public enum Motion { None, Aim, Free }
        public bool Captured { get; private set; }
        public int X { get; private set; }
        public int Y { get; private set; }
        internal readonly OrbitMotion View = new OrbitMotion();
        bool pendingAlt, hadAlt, focused, first, holdAlt;
        int previousWidth, previousHeight, pointX, pointY;
        long centeredUntil, lastAbsolute, waitForDevice;
        int bufferedX, bufferedY;

        public OrbitModel(ViewSettings settings)
        {
            Update(settings);
        }

        internal void Update(ViewSettings settings, LiveControls.Fields fields=LiveControls.Fields.None)
        {
            holdAlt=settings.HoldAlt;
            View.Configure(settings);
            // Store live edits as targets. The view only advances in orbit.
            View.Adjust(settings,fields);
        }

        internal static bool Cancel(bool escape, bool leftAlt, bool tab, bool f4=false)
        {
            return escape || (leftAlt && (tab || f4));
        }

        public void EnterArea(bool auto)
        {
            Blur();
            first=auto;
        }

        public void Blur()
        {
            Captured=pendingAlt=hadAlt=focused=first=false;
            View.Reset();
        }

        void Center(long now,int width,int height)
        {
            Captured=true;
            centeredUntil=now+32;
            lastAbsolute=now-100;
            waitForDevice=0;
            bufferedX=bufferedY=0;
            previousWidth=width;
            previousHeight=height;
            View.Reset();
            X=width/2;
            Y=(int)Math.Round(height*View.Reticle);
        }

        public Motion Step(long now, double dt, int width, int height, int x, int y,
            bool foreground, bool alt, bool quickTap, bool cancel,
            bool relative=false, int dx=0, int dy=0, bool rawAvailable=false)
        {
            if (!foreground || width<200 || height<150 || x<0 || y<0 || x>=width || y>=height) {
                Blur();
                return Motion.None;
            }
            bool activate=false, release=false;
            if (!focused) {
                focused=true;
                hadAlt=alt;
                activate=first && !alt;
                first=false;
            } else {
                if (alt && !hadAlt) {
                    pendingAlt=true;
                    release=holdAlt && Captured;
                }
                if (!alt && (pendingAlt || (quickTap && !hadAlt))) {
                    pendingAlt=false;
                    activate=!Captured;
                    release=!holdAlt && Captured;
                }
                hadAlt=alt;
            }
            if (cancel) {
                pendingAlt=false;
                activate=false;
                release=Captured;
            }
            if (release) {
                Captured=false;
                View.Reset();
                X=x; Y=y;
                return Motion.Free;
            }
            bool recenter=activate || (Captured && (previousWidth!=width || previousHeight!=height || dt>0.2));
            if (recenter) Center(now,width,height);
            if (!Captured) return Motion.None;

            // Raw packets cannot be cursor warps. Consume them immediately.
            // The OS position for the first packet can arrive before WM_INPUT.
            // Give the device two idle polls to identify itself. Buffer the
            // fallback once and discard it if the raw packet arrives.
            if (relative && !recenter) {
                waitForDevice=-1;
                bufferedX=bufferedY=0;
                View.Move(dx,dy);
            } else if (now>=centeredUntil) {
                if (x!=X || y!=Y) {
                    if (!(x==pointX && y==pointY && now-lastAbsolute<18)) {
                        pointX=x; pointY=y;
                        lastAbsolute=now;
                        if (rawAvailable && waitForDevice==0) waitForDevice=now+8;
                        bufferedX+=x-X;
                        bufferedY+=y-Y;
                    }
                } else lastAbsolute=now-100;
                if ((bufferedX!=0 || bufferedY!=0) && now>=waitForDevice) {
                    View.Move(bufferedX,bufferedY);
                    bufferedX=bufferedY=0;
                    waitForDevice=-1;
                }
            }
            View.Advance(dt);
            X=width/2;
            Y=(int)Math.Round(height*View.Reticle);
            return Motion.Aim;
        }
    }

    // Observe only the current game's loading events. Start at the end of the
    // file before launch. Never retain or log chat, character or account data.
    internal sealed class AreaWatch
    {
        public enum Event { None, Loading, Ready, Left }
        readonly string file;
        long offset;
        string partial = "";
        int loading;
        public AreaWatch(string root)
        {
            file = Path.Combine(root,"logs","Client.txt");
            if (File.Exists(file)) offset = new FileInfo(file).Length;
        }

        public Event Read(int pid)
        {
            string id = " Client " + pid.ToString(CultureInfo.InvariantCulture) + "] ";
            Event change = Event.None;
            if (!File.Exists(file)) return change;
            using (var stream = new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.ReadWrite | FileShare.Delete)) {
                if (stream.Length < offset) {
                    offset = 0; partial = ""; loading = 0; change = Event.Left;
                }
                if (stream.Length == offset) return change;
                if (stream.Length - offset > 512*1024) {
                    offset = stream.Length - 512*1024;
                    partial = ""; loading = 0; change = Event.Left;
                }
                stream.Position = offset;
                byte[] bytes = new byte[stream.Length - offset];
                int n = stream.Read(bytes,0,bytes.Length);
                offset += n;
                string[] lines = (partial + Encoding.UTF8.GetString(bytes,0,n)).Split('\n');
                partial = lines[lines.Length-1];
                if (partial.Length > 4096) partial = "";
                for (int i = 0; i < lines.Length-1; i++) {
                    string line = lines[i];
                    int at = line.IndexOf(id,StringComparison.Ordinal);
                    if (at < 0 || at > 95 || line.IndexOf("] ",StringComparison.Ordinal) != at + id.Length - 2) continue;
                    string message = line.Substring(at + id.Length);
                    if (message.StartsWith("Generating level ",StringComparison.Ordinal)) {
                        loading = pid; change = Event.Loading;
                    } else if (loading == pid && message.StartsWith("[LOADING SCREEN] (",StringComparison.Ordinal)
                            && message.Contains(") Duration = ")) {
                        loading = 0; change = Event.Ready;
                    } else if (message.StartsWith("Connecting to instance server",StringComparison.Ordinal) ||
                               message.StartsWith("Abnormal disconnect",StringComparison.Ordinal) ||
                               message.StartsWith("Connecting to login server",StringComparison.Ordinal) ||
                               message.StartsWith("Disconnecting",StringComparison.Ordinal) ||
                               message.StartsWith("Destroying game",StringComparison.Ordinal)) {
                        loading = 0; change = Event.Left;
                    }
                }
            }
            return change;
        }
    }

    // Use a short one-shot timer only while the foreground game needs the
    // pointer. A minimized launcher otherwise gets coarse timer ticks on some
    // Windows builds. Older versions can use the normal interruptible wait.
    internal sealed class PointerDelay : WaitHandle
    {
        [DllImport("kernel32.dll", ExactSpelling = true)]
        static extern SafeWaitHandle CreateWaitableTimerExW(IntPtr attributes, IntPtr name, uint flags, uint access);
        [DllImport("kernel32.dll", ExactSpelling = true)]
        static extern bool SetWaitableTimer(SafeWaitHandle timer, ref long dueTime, int period,
            IntPtr callback, IntPtr context, bool resume);

        readonly WaitHandle[] handles;
        readonly bool precise;

        internal PointerDelay(WaitHandle quit)
        {
            const uint highResolution = 2, synchronize = 0x100000, modify = 2;
            SafeWaitHandle = CreateWaitableTimerExW(IntPtr.Zero,IntPtr.Zero,highResolution,synchronize | modify);
            precise = !SafeWaitHandle.IsInvalid;
            handles = new WaitHandle[] { quit, this };
        }

        internal void Pause(bool active,bool tracking)
        {
            long due = tracking ? -10000 : -40000; // relative, 1 or 4 ms
            if (active && precise && SetWaitableTimer(SafeWaitHandle,ref due,0,IntPtr.Zero,IntPtr.Zero,false))
                WaitHandle.WaitAny(handles,50);
            else
                handles[0].WaitOne(active ? (tracking ? 1 : 4) : 60);
        }
    }


    // A normal mouse keeps sending raw deltas while the cursor is confined.
    // A tablet or a remote pointer may only report positions. Leave it free
    // to report the next position until real relative motion is observed.
    [StructLayout(LayoutKind.Sequential)]
    internal struct ClipBounds
    {
        internal int Left, Top, Right, Bottom;

        internal bool Contains(int x,int y)
        {
            return x>=Left && x<Right && y>=Top && y<Bottom;
        }

        internal bool Same(ClipBounds b)
        {
            return b.Left==Left && b.Top==Top && b.Right==Right && b.Bottom==Bottom;
        }
    }

    internal interface ICursorBounds
    {
        bool Read(out ClipBounds area);
        bool Apply(ClipBounds area);
        bool Clear();
        IntPtr ActiveWindow();
    }

    internal sealed class WindowsCursorBounds : ICursorBounds
    {
        [DllImport("user32.dll")] static extern bool GetClipCursor(out ClipBounds area);
        [DllImport("user32.dll")] static extern bool ClipCursor(ref ClipBounds area);
        [DllImport("user32.dll")] static extern bool ClipCursor(IntPtr empty);
        [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();

        public bool Read(out ClipBounds area) { return GetClipCursor(out area); }
        public bool Apply(ClipBounds area) { return ClipCursor(ref area); }
        public bool Clear() { return ClipCursor(IntPtr.Zero); }
        public IntPtr ActiveWindow() { return GetForegroundWindow(); }
    }

    internal sealed class ReticleLock
    {
        readonly ICursorBounds cursor;
        ClipBounds prior, assigned;
        IntPtr owner;
        bool suspended;

        internal ReticleLock(ICursorBounds cursor) { this.cursor=cursor; }

        // The OS cursor belongs to the desktop. Restore the prior game clip
        // only in that window. Never replace a newer clip set by another app.
        internal void Release()
        {
            suspended=false;
            if (owner==IntPtr.Zero) return;
            ClipBounds active;
            if (!cursor.Read(out active)) return;
            if (active.Same(assigned)) {
                if (cursor.ActiveWindow()==owner && cursor.Apply(prior)) { owner=IntPtr.Zero; return; }
                if (!cursor.Clear()) return;
            }
            owner=IntPtr.Zero;
        }

        internal bool Pin(IntPtr game,int x,int y)
        {
            if (suspended || game==IntPtr.Zero || cursor.ActiveWindow()!=game) return false;
            if (owner!=IntPtr.Zero && owner!=game) {
                Release();
                return false;
            }
            ClipBounds active;
            if (!cursor.Read(out active)) return false;
            if (owner!=IntPtr.Zero && !active.Same(assigned)) {
                owner=IntPtr.Zero;
                if (!active.Same(prior)) { suspended=true; return false; }
            }
            if (owner==IntPtr.Zero) prior=active;
            if (!prior.Contains(x,y)) {
                Release();
                suspended=true;
                return false;
            }
            if (owner==game && assigned.Left==x && assigned.Top==y) return true;
            var wanted=new ClipBounds { Left=x, Top=y, Right=x+1, Bottom=y+1 };
            if (cursor.ActiveWindow()!=game || !cursor.Apply(wanted)) {
                Release();
                suspended=true;
                return false;
            }
            assigned=wanted;
            owner=game;
            if (cursor.ActiveWindow()==game) return true;
            Release();
            return false;
        }
    }

    internal sealed class OrbitController : IDisposable
    {
        [StructLayout(LayoutKind.Sequential)] struct Point { public int X,Y; }
        [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left,Top,Right,Bottom; }
        [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out int processId);
        [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr window,out Rect bounds);
        [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr window,ref Point point);
        [DllImport("user32.dll")] static extern bool GetCursorPos(out Point point);
        [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
        [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);

        readonly ManualResetEvent done = new ManualResetEvent(false);
        readonly Thread thread;
        readonly AreaWatch areas;
        readonly OrbitModel model;
        readonly Action<string> report;
        readonly LiveControls live;
        ViewSettings current;
        readonly string log, root, receipt;
        readonly SteamPatch patch;
        readonly DateTime opened;
        internal OrbitController(string root, string log, ViewSettings settings, Action<string> progress, LiveControls live, SteamPatch patch)
        {
            this.patch = patch;
            this.log = log;
            this.root = root;
            opened=DateTime.UtcNow;
            receipt=File.ReadAllText(Path.Combine(root,"Bundles2","poe2tpc-scenes.settings"));
            areas = new AreaWatch(root);
            model = new OrbitModel(settings);
            report = progress;
            current = settings;
            this.live = live;
            thread = new Thread(Watch) { IsBackground = true, Name = "Poe2Tpc pointer" };
            thread.Start();
        }

        public void Dispose()
        {
            done.Set();
            thread.Join();
            done.Dispose();
        }

        static int Client()
        {
            var games = Process.GetProcessesByName("PathOfExileSteam");
            try { return games.Length == 1 ? games[0].Id : 0; }
            finally { foreach (var p in games) p.Dispose(); }
        }

        void Status(string state)
        {
            report(state + "\r\nF10 opens camera settings. Keep this window open until the game closes.");
            try { File.AppendAllText(log, DateTime.Now.ToString("s")+" "+state+Environment.NewLine); }
            catch (IOException) { } catch (UnauthorizedAccessException) { }
        }

        static bool Pressed(short state, ref bool held)
        {
            bool edge=!held && (state & 0x8001)!=0;
            held=state<0;
            return edge;
        }

        static void Release(ref SceneOrbit scene)
        {
            if (scene!=null) scene.Dispose();
            scene=null;
        }

        void Watch()
        {
            bool ready = false, engaged = false, settingsDown = true;
            int client = 0;
            SceneOrbit scene=null;
            var pin=new ReticleLock(new WindowsCursorBounds());
            bool swapDown=true,nearDown=true,farDown=true;
            long allowUntil=0;
            IGamePointer pointer=live==null ? null : live.Pointer;
            var clock = Stopwatch.StartNew();
            long poll=0,find=0,last=0;
            try {
                using (var delay = new PointerDelay(done))
                while (!done.WaitOne(0)) {
                    long tick=clock.ElapsedTicks;
                    long now=clock.ElapsedMilliseconds;
                    if (now >= find) {
                        int found = Client();
                        if (found != client) {
                            Release(ref scene);
                            client = found;
                            ready = false;
                            model.Blur();
                        }
                        find = now + (client == 0 ? 180 : 750);
                    }
                    if (live != null && current != live.Current) {
                        LiveControls.Fields fields=live.Receive(out current);
                        model.Update(current,fields);
                    }
                    if (client != 0 && now >= poll) {
                        AreaWatch.Event ev = areas.Read(client);
                        if (ev != AreaWatch.Event.None) {
                            Release(ref scene);
                            ready = ev == AreaWatch.Event.Ready;
                            allowUntil=now+1800;
                            model.EnterArea(ready && current.Auto);
                            if (ready && !current.Auto) Status("Area ready. Tap Left Alt in the game to start orbit.");
                        }
                        poll = now + 120;
                    }
                    IntPtr window = GetForegroundWindow();
                    int pid;
                    Rect bounds;
                    Point origin = new Point(), cursor;
                    bool active = false;
                    bool showPointer=false, showControls=false, keepLock=false;
                    if (client!=0 && window!=IntPtr.Zero && GetWindowThreadProcessId(window,out pid)!=0 &&
                        pid==client && GetClientRect(window,out bounds) && ClientToScreen(window,ref origin) &&
                        GetCursorPos(out cursor) && cursor.X>=origin.X && cursor.Y>=origin.Y &&
                        cursor.X<origin.X+bounds.Right && cursor.Y<origin.Y+bounds.Bottom) {
                        int width=bounds.Right-bounds.Left, height=bounds.Bottom-bounds.Top;
                        active = ready || current.Reticle;
                        showPointer = true;
                        if (ready) {
                            short alt = GetAsyncKeyState(0xA4); // VK_LMENU
                            short escape = GetAsyncKeyState(0x1b);
                            short settingsKey = GetAsyncKeyState(0x79); // F10
                            showControls = live != null && !settingsDown && (settingsKey & 0x8001) != 0 && alt >= 0;
                            settingsDown = settingsKey < 0;
                            short f4=GetAsyncKeyState(0x73);
                            bool swap=Pressed(f4,ref swapDown);
                            bool nearer=Pressed(GetAsyncKeyState(0x21),ref nearDown);
                            bool farther=Pressed(GetAsyncKeyState(0x22),ref farDown);
                            bool cancel=showControls || OrbitModel.Cancel(
                                escape<0 || (model.Captured && (escape & 1)!=0),
                                (alt & 0x8001)!=0,(GetAsyncKeyState(9) & 0x8001)!=0,(f4 & 0x8001)!=0);
                            int dx=0,dy=0,wheel=0;
                            bool relative=pointer!=null && pointer.ReadMotion(out dx,out dy,out wheel);
                            if (model.Captured && !cancel && alt>=0) {
                                OrbitMotion view=model.View;
                                if (swap) view.Flip();
                                if (nearer!=farther) view.SetRange(view.TargetRange+(farther?0.10:-0.10));
                                // The client handles its own normal zoom travel. At
                                // its far stop the next outward notch extends the arm.
                                if (scene!=null && wheel!=0) view.ExtendRange(wheel,scene.ActiveZoom);
                            }
                            var move=model.Step(now,(tick-last)/(double)Stopwatch.Frequency,width,height,
                                cursor.X-origin.X,cursor.Y-origin.Y,true,alt<0,(alt & 1)!=0,cancel,relative,dx,dy,
                                pointer!=null && pointer.RawAvailable);
                            if (move==OrbitModel.Motion.Aim && GetForegroundWindow()==window && !done.WaitOne(0)) {
                                if (scene==null) scene=new SceneOrbit(root,client,opened,receipt,patch);
                                if (!scene.Present(model.View,window)) {
                                    if (now>=allowUntil || engaged) {
                                        model.Blur();
                                        Release(ref scene);
                                        if (!engaged) Status("Camera scene unavailable. Pointer free. Try Left Alt after loading.");
                                    } else {
                                        // Area entry can precede the first rendered frame.
                                        model.EnterArea(true);
                                    }
                                } else if (GetForegroundWindow()==window && !done.WaitOne(0)) {
                                    int px=origin.X+model.X,py=origin.Y+model.Y;
                                    keepLock=relative;
                                    if (relative) pin.Pin(window,px,py);
                                    else pin.Release();
                                    if (GetForegroundWindow()!=window ||
                                            ((px!=cursor.X || py!=cursor.Y) && !SetCursorPos(px,py))) model.Blur();
                                    else { cursor.X=px; cursor.Y=py; }
                                }
                            }
                        } else {
                            model.Blur();
                            settingsDown = true;
                        }
                        if (pointer!=null) pointer.UpdateWindow(window,model.Captured,cursor.X,cursor.Y);
                    } else {
                        Release(ref scene);
                        model.Blur();
                        swapDown=nearDown=farDown=settingsDown=true;
                    }
                    if (!keepLock || !model.Captured) pin.Release();
                    if (!showPointer && pointer!=null) pointer.UpdateWindow(IntPtr.Zero,false,0,0);
                    if ((showControls || (engaged && !model.Captured)) && live!=null) live.Remember(model.View);
                    if (showControls) live.Open();
                    if (engaged != model.Captured) {
                        engaged = model.Captured;
                        Status(engaged ? "Orbit active." : "Pointer free.");
                    }
                    last=tick;
                    delay.Pause(active,model.Captured && model.View.Moving);
                }
            } catch (Exception e) {
                pin.Release();
                Status("Pointer released. Camera controls stopped. " + e.Message);
            } finally {
                pin.Release();
                Release(ref scene);
                if (pointer!=null) pointer.UpdateWindow(IntPtr.Zero,false,0,0);
                model.Blur();
            }
        }
    }
}
