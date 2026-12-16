using System;
using System.Collections.Generic;
using System.IO;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Threading;

namespace Poe2Tpc
{
    // Build tests use only an empty temporary folder. The optional integration
    // fixture has a private index plus read-only source archive links.
    internal static class Steam10Tests
    {
        static int checks;
        static void Assert(bool ok, string name)
        {
            if (!ok) throw new Exception("Failed " + name);
            ++checks;
        }

        static void Reject<T>(Action action, string name) where T : Exception
        {
            try { action(); }
            catch (T) { ++checks; return; }
            throw new Exception("Expected rejection " + name);
        }

        static void Settings(string dir)
        {
            string file = Path.Combine(dir, "settings");
            Reject<InvalidDataException>(delegate { ClientLayout.VerifyPublisher(typeof(Steam10Tests).Assembly.Location); }, "unsigned client");
            var pref = ViewSettings.Load(file);
            Assert(pref.Arguments() == "22 0 65 1 orbit-reticle" && pref.Fog && pref.Terrain == 19800 && pref.Props == 5, "default");
            Assert(pref.Auto && pref.Sensitivity == 100,"default capture");
            Assert(!pref.InvertX && !pref.InvertY && pref.PitchSensitivity==100, "two-axis defaults");
            Assert(pref.Style==1 && pref.ColorIndex==0 && pref.Aim==50 && pref.Shoulder==62,"diamond and centered aim");
            for(int i=0;i<6;i++)
            for(int j=0;j<7;j++) {
                var custom=new ViewSettings { Style=i, ColorIndex=j, Tilt=58, Heading=-172,
                    Zoom=165, Shoulder=-83, Aim=56 };
                custom.Save(file);
                var copy=ViewSettings.Load(file);
                Assert(copy.Style==i && copy.ColorIndex==j && copy.Tilt==58 && copy.Heading==-172 &&
                    copy.Zoom==165 && copy.Shoulder==-83 && copy.Aim==56,"reticle and framing round trip");
            }
            var invalid=pref.Copy(); invalid.Style=-1;
            Reject<InvalidDataException>(delegate { invalid.Validate(); }, "invalid sight shape");
            invalid.Style=1; invalid.ColorIndex=7;
            Reject<InvalidDataException>(delegate { invalid.Validate(); }, "invalid sight color");
            File.WriteAllText(file,"1 1 1 26 0 20 19800 5 1 1 100 0 0 100 0 1 1");
            var old=ViewSettings.Load(file);
            Assert(old.Tilt==22 && old.Zoom==65 && old.Style==1 && old.ColorIndex==0 &&
                old.RawMouse && old.Reticle && old.Auto && !old.HoldAlt,"migrate original Steam controls");
            File.WriteAllText(file,"1 1 1 46 13 145 19800 5 1 1 100 0 0 100 0 1 1 -80 48");
            old=ViewSettings.Load(file);
            Assert(old.Tilt==46 && old.Zoom==145 && old.Shoulder==-80 && old.Aim==48 &&
                old.Style==1 && old.ColorIndex==0,"preserve previous shoulder settings");
            pref.Orbit = false;
            pref.Camera = false;
            pref.Tilt = 23;
            pref.Heading = -35;
            pref.Zoom = 35;
            pref.Skies = false;
            pref.Fog = true;
            pref.Save(file);
            Assert(ViewSettings.Load(file).Arguments() == "0 0 100 0", "original");
            pref = ViewSettings.Load(file);
            pref.Camera = true;
            pref.Save(file);
            Assert(ViewSettings.Load(file).Arguments() == "23 -35 35 0", "saved control values");
            pref.Orbit = true;
            pref.Auto = false;
            pref.Sensitivity = 145;
            pref.PitchSensitivity = 85;
            pref.InvertX = true;
            pref.InvertY = true;
            pref.HoldAlt = true;
            pref.Save(file);
            Assert(ViewSettings.Load(file).Arguments() == "23 -35 35 0 orbit-reticle", "orbit");
            Assert(!ViewSettings.Load(file).Auto && ViewSettings.Load(file).Sensitivity == 145,"orbit options");
            var axes=ViewSettings.Load(file);
            Assert(axes.HoldAlt, "hold preference");
            Assert(axes.Reticle && axes.RawMouse, "default sight and relative input");
            axes.Reticle=false;
            axes.RawMouse=false;
            axes.Save(file);
            var nativeCursor=ViewSettings.Load(file);
            Assert(!nativeCursor.Reticle && !nativeCursor.RawMouse && nativeCursor.Arguments()=="23 -35 35 0 orbit",
                "normal cursor and position-based movement can be restored");
            File.WriteAllText(file,"1 1 1 26 0 20 19800 5 1 1 135 0 1 85 1");
            var migrated=ViewSettings.Load(file);
            Assert(migrated.Reticle && migrated.RawMouse && migrated.HoldAlt && migrated.InvertY &&
                   migrated.PitchSensitivity==85 && migrated.Sensitivity==135, "previous orbit preferences migrate");
            Assert(axes.InvertX && axes.InvertY && axes.PitchSensitivity==85,"two independent axes saved");
            File.WriteAllText(file,"1 1 1 26 0 20 19800 5 1 1 115");
            axes=ViewSettings.Load(file);
            Assert(axes.Sensitivity==115 && !axes.InvertX && !axes.InvertY && axes.PitchSensitivity==100,
                "old launch preferences migrate with new yaw direction");
            axes.PitchSensitivity=305;
            Reject<InvalidDataException>(delegate { axes.Validate(); }, "excessive vertical gain");
            pref.Camera = false;
            Assert(pref.Arguments() == "0 0 100 0", "no alignment on original camera");
            File.WriteAllText(file, "1 1 1 26 0 20 19800 5");
            Assert(!ViewSettings.Load(file).Orbit, "earlier preferences retain fixed orientation");
            File.WriteAllText(file, "1 1 1 190 0 99 2 5");
            Assert(ViewSettings.Load(file).Tilt == 22, "bad preference");
            File.WriteAllText(file, "1 1 fake");
            Assert(ViewSettings.Load(file).Tilt == 22, "truncated preference");
            pref.Zoom = -10;
            Reject<InvalidDataException>(delegate { pref.Arguments(); }, "invalid zoom");
            pref = new ViewSettings { Camera = false, Skies = false, Fog = false, Terrain = 0, Props = 0 };
            Reject<InvalidDataException>(delegate { pref.Validate(); }, "empty session");
            File.Delete(file);
        }

        static void Input(string dir)
        {
            Assert(!OrbitModel.Cancel(false,false,true),"Tab keeps the map usable");
            Assert(!OrbitModel.Cancel(false,true,false),"Left Alt toggles on release");
            Assert(OrbitModel.Cancel(false,true,true),"Alt+Tab releases");
            Assert(OrbitModel.Cancel(true,false,false),"Escape releases");
            Assert(OrbitModel.Cancel(false,true,false,true),"Alt+F4 releases");
            Assert(!OrbitModel.Cancel(false,false,false,true),"F4 swaps sides without releasing");
            var m=new OrbitModel(new ViewSettings());
            m.EnterArea(true);
            Assert(m.Step(0,.004,2560,1080,800,50,true,false,false,false)==OrbitModel.Motion.Aim &&
                m.X==1280 && m.Y==540,"start at real reticle");
            m.Step(60,.004,2560,1080,m.X+140,m.Y,true,false,false,false);
            Assert(m.X==1280 && m.Y==540 && m.View.Heading<0,"right turns with no pointer excursion");
            for (int i=1;i<220;i++) m.Step(60+i*4,.004,2560,1080,m.X,m.Y,true,false,false,false);
            Assert(Math.Abs(m.View.Heading+0.35)<0.000001,"exact old raw turn gain");
            m.Step(1000,.004,2560,1080,m.X,m.Y+110,true,false,false,false);
            Assert(m.X==1280 && m.Y>540 && m.View.Pitch>22*CameraPose.Degree,"down is down");
            m.Step(1020,.004,2560,1080,m.X,m.Y,true,true,true,false);
            Assert(m.Step(1040,.004,2560,1080,1282,548,true,false,false,false)==OrbitModel.Motion.Free &&
                !m.Captured && m.X==1282 && m.Y==548,"toggle frees in place");
            double h=m.View.Heading,p=m.View.Pitch;
            Assert(m.Step(1050,.004,2560,1080,355,37,true,false,false,false)==OrbitModel.Motion.None,
                "free clicks do not steer");
            Assert(m.Step(1060,.004,2560,1080,355,37,true,false,true,false)==OrbitModel.Motion.Aim &&
                m.View.Heading==h && m.View.Pitch==p,"recapture preserves angle");
            m.Step(1070,.004,2560,1080,m.X,m.Y,true,true,false,false);
            m.Step(1080,.004,2560,1080,m.X,m.Y,false,true,false,false);
            Assert(m.Step(1090,.004,2560,1080,m.X,m.Y,true,false,true,false)==OrbitModel.Motion.None,
                "returning to the game leaves cursor free");
            m.Step(1100,.004,2560,1080,m.X,m.Y,true,true,false,false);
            m.Step(1110,.004,2560,1080,m.X,m.Y,true,false,false,false);
            Assert(m.Step(1120,.004,2560,1080,m.X,m.Y,true,false,false,true)==OrbitModel.Motion.Free,"Escape");
            m.EnterArea(false);
            Assert(m.Step(1130,.004,2560,1080,1000,80,true,false,false,false)==OrbitModel.Motion.None,"manual start");
            Assert(m.Step(1140,.004,2560,1080,-1,90,true,false,false,false)==OrbitModel.Motion.None,"outside");
            Assert(m.Step(1150,.004,2560,1080,200,90,true,false,false,false)==OrbitModel.Motion.None,"return stays free");
            Assert(m.Step(1160,.004,0,0,0,0,true,false,false,false)==OrbitModel.Motion.None,"minimized");
            m.Update(new ViewSettings{ HoldAlt=true });
            m.EnterArea(true);
            m.Step(1200,.004,1920,1080,640,400,true,false,false,false);
            Assert(m.Step(1300,.004,1920,1080,m.X,m.Y,true,true,true,false)==OrbitModel.Motion.Free,"hold frees");
            Assert(m.Step(1400,.004,1920,1080,500,400,true,false,false,false)==OrbitModel.Motion.Aim,"hold returns");
            m.Step(1500,.004,1920,1080,m.X,m.Y,true,true,true,false);
            m.Step(1504,.004,1920,1080,m.X,m.Y,true,true,false,true);
            Assert(m.Step(1600,.004,1920,1080,400,300,true,false,false,false)==OrbitModel.Motion.None,
                "Alt+Tab release cannot auto-return");
            var input=new MouseCounts();
            var focus=new IntPtr(33);
            input.Select(focus);
            input.Push(new IntPtr(34),300,250);
            input.Scroll(new IntPtr(34),120);
            int a,b,wheel;
            Assert(!input.Read(out a,out b,out wheel) && a==0 && b==0 && wheel==0,"ignore other apps");
            input.Push(focus,40,-30);
            input.Push(focus,2,3);
            input.Scroll(focus,-120);
            Assert(input.Read(out a,out b,out wheel) && a==42 && b==-27 && wheel==-120,"aggregate raw counts");
            Assert(input.Read(out a,out b,out wheel) && a==0 && b==0 && wheel==0,"warp echoes ignored");
            input.Select(IntPtr.Zero);
            Assert(!input.Read(out a,out b,out wheel),"release ends device ownership");
            TestAxes();
            TestLive();
            TestReticles();
            TestFirstPacket();
            TestCursor();
            TestGeometry();
            TestMotionRange();
            TestOwnership();
            string logs=Path.Combine(dir,"logs"), file=Path.Combine(logs,"Client.txt");
            Directory.CreateDirectory(logs);
            string begin="2026/12/13 04:20:03 37697843 2caa05ff [DEBUG Client 300] Generating level 2 area \"G1_2\"\r\n";
            string ready="2026/12/13 04:20:04 37699093 4cba6a97 [INFO Client 300] [LOADING SCREEN] (Clearfell) Duration = 1.2837 seconds\r\n";
            File.WriteAllText(file,begin+ready);
            var events = new AreaWatch(dir);
            Assert(events.Read(300)==AreaWatch.Event.None,"no stale game entries");
            File.AppendAllText(file,begin+ready);
            Assert(events.Read(400)==AreaWatch.Event.None,"wrong client");
            File.AppendAllText(file,ready);
            Assert(events.Read(300)==AreaWatch.Event.None,"no loading context");
            File.AppendAllText(file,begin+ready.Substring(0,30));
            Assert(events.Read(300)==AreaWatch.Event.Loading,"partial load");
            File.AppendAllText(file,ready.Substring(30));
            Assert(events.Read(300)==AreaWatch.Event.Ready,"real area");
            File.AppendAllText(file,"[INFO Client 300] Abnormal disconnect: test\n");
            Assert(events.Read(300)==AreaWatch.Event.Left,"disconnect");
            File.AppendAllText(file,ready);
            Assert(events.Read(300)==AreaWatch.Event.None,"login does not capture");
            File.AppendAllText(file,begin+ready);
            Assert(events.Read(300)==AreaWatch.Event.Ready,"reconnect captures in the next area");
            File.AppendAllText(file,"[INFO Client 300] #chat: Generating level 2 area\n"+ready);
            Assert(events.Read(300)==AreaWatch.Event.None,"ignore unrelated text");
            File.WriteAllText(file, "rotated\n");
            Assert(events.Read(300)==AreaWatch.Event.Left,"truncated log releases the pointer");
            File.Delete(file);
            Directory.Delete(logs);
        }

        static void TestAxes()
        {
            foreach(bool invertX in new[]{false,true})
            foreach(bool invertY in new[]{false,true})
            foreach(int dx in new[]{0,1,-1,140,-140,750,-750})
            foreach(int dy in new[]{0,-1,1,60,-60,185,-185,500})
            foreach(double dt in new[]{.001,.004,1.0/60,1.0/24}) {
                var opts=new ViewSettings { InvertX=invertX,InvertY=invertY,Heading=174 };
                var m=new OrbitMotion();
                m.Configure(opts);
                m.Move(dx,dy);
                for (int f=0;f*dt<1.5;f++) m.Advance(dt);
                double exact=CameraPose.Wrap(174*CameraPose.Degree-dx*.0025*(invertX?-1:1));
                double pitch=CameraPose.Clamp(22*CameraPose.Degree+dy*.0025*(invertY?-1:1),
                                               CameraPose.MinPitch,CameraPose.MaxPitch);
                Assert(Math.Abs(m.Heading-exact)<1e-6 && Math.Abs(m.Pitch-pitch)<1e-6,
                    "gain, inversion, wrap and independent diagonal motion");
            }
            var rig=new OrbitMotion();
            rig.Configure(new ViewSettings());
            rig.Flip();
            double last=rig.Shoulder;
            for(int i=0;i<200;i++) {
                rig.Advance(.005);
                Assert(rig.Shoulder<=last+1e-6 && rig.Shoulder>=-62 && rig.Heading==0,
                    "spring swaps monotonically without yaw");
                last=rig.Shoulder;
            }
            Assert(rig.Shoulder==-62,"swap settled");
            rig.SetRange(100);
            for(int i=0;i<400;i++) rig.Advance(.004);
            Assert(rig.Range==CameraPose.MaxZoom,"extended range with upper stop");
        }

        static void TestLive()
        {
            var v=new ViewSettings();
            var cfg=new LiveControls(v,null);
            var m=new OrbitModel(v);
            m.EnterArea(true);
            m.Step(10,.004,2560,1080,400,500,true,false,false,false);
            m.View.Flip();
            m.View.ExtendRange(-900,0.65);
            m.View.Move(200,80);
            for (int n=0;n<400;n++) m.View.Advance(.004);
            Assert(!m.View.Moving && Math.Abs(m.View.Range-1.4)<1e-5,"wheel extends past the native stop");
            m.View.ExtendRange(-240,0.9);
            Assert(Math.Abs(m.View.TargetRange-1.4)<1e-5,"native travel cannot creep the limit");
            m.Blur();
            cfg.Remember(m.View);
            var snap=cfg.Snapshot;
            Assert(snap.Zoom==140 && snap.Shoulder==-62 && snap.Tilt==33 && snap.Heading==-29,
                "settings display the current orbit");
            Assert(v.Zoom==65 && v.Shoulder==62 && v.Tilt==22 && v.Heading==0,"snapshot preserves defaults");
            var edit=snap.Copy();
            edit.Sensitivity=120;
            cfg.Edit(edit,LiveControls.Fields.None);
            ViewSettings settings;
            var flags=cfg.Receive(out settings);
            Assert(settings.Sensitivity==120 && settings.Shoulder==62 && settings.Zoom==65 && flags==0,
                "editing speed preserves startup framing");
            edit.Tilt=13; edit.Heading=27; edit.Zoom=120; edit.Shoulder=-50;
            cfg.Edit(edit,LiveControls.Fields.Pitch | LiveControls.Fields.Heading);
            cfg.Edit(edit,LiveControls.Fields.Shoulder | LiveControls.Fields.Range);
            flags=cfg.Receive(out settings);
            Assert(flags==LiveControls.Fields.Pose && settings.Tilt==13 && settings.Heading==27 &&
                settings.Zoom==120 && settings.Shoulder==-50,"rapid changes coalesce");
            m.Update(settings,flags);
            cfg.Remember(m.View);
            Assert(cfg.Snapshot.Tilt==13 && cfg.Snapshot.Heading==27 && cfg.Snapshot.Shoulder==-50 &&
                cfg.Snapshot.Zoom==120,"reopening F10 before recapture keeps pending edits");
            m.EnterArea(true);
            m.Step(3200,.002,2560,1080,1280,540,true,false,false,false);
            m.Step(3210,.010,2560,1080,1280,540,true,false,true,false);
            cfg.Remember(m.View);
            Assert(!m.Captured && cfg.Snapshot.Tilt==13 && cfg.Snapshot.Heading==27,
                "releasing during a settings change preserves the requested pose");
            m.EnterArea(true);
            for(int n=0;n<500;n++) m.Step(5000+n*4,.004,2560,1080,1280,540,true,false,false,false,true);
            Assert(Math.Abs(m.View.Heading/CameraPose.Degree-27)<.00001 &&
                Math.Abs(m.View.Pitch/CameraPose.Degree-13)<.00001 && m.View.Shoulder==-50 &&
                Math.Abs(m.View.Range-1.2)<.00001,"edited pose survives recapture");
            m.Step(8000,.004,2560,1080,1900,108,true,false,false,false,true,100,0);
            Assert(m.X==1280 && m.View.Heading/CameraPose.Degree<27,"raw counts win over a stale absolute point");
            m.Blur();
            double ended=m.View.Heading;
            m.View.Advance(.05);
            Assert(m.View.Heading==ended,"manual mouse travel does not continue across release");
            var pose=m.View.Pose(.25,0.5);
            Assert(Math.Abs(pose.Heading-.25)<.000001,"pan follows the accepted scene heading");
        }

        sealed class FakeCursor : ICursorBounds
        {
            internal IntPtr Focus=new IntPtr(200);
            internal ClipBounds Desktop=new ClipBounds{ Left=-1280,Top=-500,Right=2560,Bottom=1440 };
            internal ClipBounds Current;
            internal int Applied, Cleared;
            internal bool Fail, ChangeFocus;
            public bool Read(out ClipBounds a) { a=Current; return true; }
            public bool Apply(ClipBounds a)
            {
                if (Fail) return false;
                Applied++;
                Current=a;
                if (ChangeFocus) Focus=IntPtr.Zero;
                return true;
            }
            public bool Clear() { Cleared++; Current=Desktop; return true; }
            public IntPtr ActiveWindow() { return Focus; }
        }

        static void TestReticles()
        {
            // Exercise the same drawing routine as the preview and the overlay
            // on a transparent canvas. Never open a window or touch the cursor.
            for (int style=0;style<6;style++)
            for (int color=0;color<7;color++)
            using (var image=new Bitmap(36,36)) {
                using(var g=Graphics.FromImage(image)) {
                    g.SmoothingMode=SmoothingMode.None;
                    g.Clear(Color.Transparent);
                    PointerDisplay.DrawSight(g,18,18,style,color);
                }
                int l=36,r=0,t=36,b=0;
                for(int y=0;y<36;y++)
                for(int x=0;x<36;x++)
                    if (image.GetPixel(x,y).A>0) {
                        l=Math.Min(l,x); r=Math.Max(r,x);
                        t=Math.Min(t,y); b=Math.Max(b,y);
                    }
                Assert(l>0 && t>0 && r<35 && b<35 && r-l>=5 && b-t>=5 &&
                    Math.Abs(l+r-36)<=2 && Math.Abs(t+b-36)<=5,"sight fits the transparent window");
                if (style==1)
                    Assert(image.GetPixel(18,18).A==0 && image.GetPixel(18,12).A==255,
                           "open diamond with a six-pixel radius");
            }
        }

        static void TestFirstPacket()
        {
            foreach(bool delayedRaw in new[] { true, false }) {
                OrbitModel m=new OrbitModel(new ViewSettings());
                m.EnterArea(true);
                m.Step(0,.004,2560,1080,600,534,true,false,false,false);
                m.Step(60,.004,2560,1080,1420,550,true,false,false,false,false,0,0,true);
                Assert(m.View.Heading==0,"defer a position while the first raw packet may still arrive");
                m.Step(64,.004,2560,1080,1280,540,true,false,false,false,delayedRaw,
                    delayedRaw ? 80 : 0,delayedRaw ? 10 : 0,true);
                for(int i=0;i<300;i++)
                    m.Step(68+i*4,.004,2560,1080,m.X,m.Y,true,false,false,false,delayedRaw,0,0,true);
                double dx=delayedRaw ? 80 : 140;
                Assert(Math.Abs(m.View.Heading+.0025*dx)<1e-6 &&
                    Math.Abs(m.View.Pitch-22*CameraPose.Degree-.025)<1e-6,"one physical delta per direction");
                double heading=m.View.Heading;
                m.Step(3000,1.7,2560,1080,m.X,m.Y,true,false,false,false,true,7500,900,true);
                Assert(!m.View.Moving && m.View.Heading==heading,"ignore queued packets after a stall");
                m.Step(3005,.005,1280,720,1200,595,true,false,false,false,true,1000,-500,true);
                Assert(m.X==640 && !m.View.Moving && m.View.Heading==heading,"no stale motion after resize");
                m.Step(3009,.004,1280,720,m.X,m.Y,true,false,false,false,true,20,0,true);
                Assert(m.View.Heading<heading,"first live raw count after a resize works immediately");
            }
        }

        static void TestCursor()
        {
            var fake=new FakeCursor();
            var game=fake.Focus;
            var pin=new ReticleLock(fake);
            var initial=new ClipBounds{ Left=-1280,Top=-200,Right=0,Bottom=520 };
            fake.Current=initial;
            Assert(pin.Pin(game,-640,160) && fake.Current.Contains(-640,160) &&
                   !fake.Current.Contains(-639,160) && !fake.Current.Contains(-640,161),"lock uses one pixel on secondary monitor");
            Assert(pin.Pin(game,-640,160) && fake.Applied==1,"no repeated clip at rest");
            Assert(pin.Pin(game,-640,195) && fake.Applied==2 && fake.Current.Top==195,"lock follows sight height");
            pin.Release();
            Assert(fake.Current.Same(initial) && fake.Cleared==0,"Left Alt restores game bounds");
            Assert(!pin.Pin(game,536,196) && fake.Current.Same(initial),"respect external bounds");
            pin.Release();
            pin.Pin(game,-640,168);
            fake.Focus=new IntPtr(201);
            pin.Release();
            Assert(fake.Current.Same(fake.Desktop) && fake.Cleared==1,"focus loss frees all displays");
            Assert(!pin.Pin(game,-640,162) && fake.Current.Same(fake.Desktop),"background pin refused");
            fake.Focus=game;
            pin.Pin(game,-640,180);
            fake.Current=initial;
            Assert(!pin.Pin(game,-640,185) && fake.Current.Same(initial),"foreign override stops locking");
            pin.Release();
            Assert(fake.Current.Same(initial),"foreign bounds preserved");
            fake.ChangeFocus=true;
            Assert(!pin.Pin(game,-640,163) && fake.Current.Same(fake.Desktop),"focus loss during acquisition");
            fake.ChangeFocus=false;
            fake.Focus=game;
            Assert(pin.Pin(game,1200,690),"normal recapture");
            fake.Fail=true;
            Assert(!pin.Pin(game,1200,685) && fake.Current.Same(fake.Desktop),"failed update releases desktop");
            pin.Release();
        }

        // Transform screen input into the native horizontal basis. Compare
        // against the final projected camera ray. The shoulder and aim height
        // may move the ray's origin or elevation but never its horizontal axis.
        static void TestWalking(double heading, double u, double w)
        {
            double mag=Math.Sqrt(u*u+w*w);
            double fx=u/mag, fy=w/mag;
            double c=Math.Cos(heading),s=Math.Sin(heading);
            for (int up=-1;up<=1;up++)
            for (int right=-1;right<=1;right++) {
                if (up==0 && right==0) continue;
                double x=right*c-up*s, y=right*s+up*c;
                double length=Math.Sqrt(2*(up*up+right*right));
                double wx=(y+x)/length, wy=(y-x)/length;
                double f=wx*fx+wy*fy, r=wx*fy-wy*fx;
                double scale=Math.Sqrt(up*up+right*right);
                Assert(Math.Abs(f*scale-up)<1e-6 && Math.Abs(r*scale-right)<1e-6,
                    "cardinal or diagonal movement follows the final horizontal view");
                double qx=Math.Round(180*wx), qy=Math.Round(180*wy);
                double error=Math.Atan2(Math.Abs(qx*wy-qy*wx),qx*wx+qy*wy);
                Assert(error<0.23*CameraPose.Degree,"bounded rounding error on the movement axes");
            }
        }

        static void TestGeometry()
        {
            float[] mat=new float[16];
            foreach(double zoom in new[]{0,.15,.45,.65,1,1.35,1.65})
            foreach(int angle in new[]{7,14,22,38,45,58})
            for(int h=-180;h<=180;h+=5)
            foreach(int side in new[]{-140,-62,0,62,140}) {
                var v=CameraPose.Frame(h*CameraPose.Degree,angle*CameraPose.Degree,zoom,side,.50);
                v.TiltMatrix(mat);
                double fx=v.ForwardX,fy=v.ForwardY,ct=Math.Cos(v.BasePitch),st=Math.Sin(v.BasePitch);
                double rx=mat[0]*fy-mat[4]*fx, ry=mat[1]*fy-mat[5]*fx,rz=mat[2]*fy-mat[6]*fx;
                Assert(Math.Abs(rx-fy)+Math.Abs(ry+fx)+Math.Abs(rz)<1e-6,"no roll");
                double u=ct*(mat[0]*fx+mat[4]*fy)+st*mat[8];
                double w=ct*(mat[1]*fx+mat[5]*fy)+st*mat[9];
                double z=ct*(mat[2]*fx+mat[6]*fy)+st*mat[10];
                Assert(Math.Abs(u*fy-w*fx)<1e-6 && u*fx+w*fy>0.5,"heading parallel to final view");
                Assert(Math.Abs(Math.Asin(z)-v.Pitch)<1e-6,"tilt independent of zoom");
                TestWalking(h*CameraPose.Degree,u,w);
                Assert(Math.Abs(v.PanX*fy-v.PanY*fx-v.Lateral)<1e-6 && v.Depth>=700,
                    "shoulder independent of target depth");
                Assert(Math.Abs(CameraPose.Focal*v.Lateral/v.Depth-side*0.001)<1e-6,"stable shoulder projection");
                Assert(v.Reticle>=.44 && v.Reticle<=.625 && v.PanDistance<=1800,"reticle and pan bounded");
            }
        }

        static void TestMotionRange()
        {
            var rng=new Random(509);
            int frames=0,runs=0;
            foreach(int width in new[]{800,1280,1920,2560,3440})
            foreach(int rate in new[]{30,60,144,250,1000})
            foreach(int speed in new[]{10,100,300})
            foreach(int tilt in new[]{7,22,58})
            foreach(int zoom in new[]{10,65,100,165})
            foreach(bool raw in new[]{false,true}) {
                int height=width==800 ? 600 : width==1280 ? 720 : width==3440 ? 1440 : 1080;
                var m=new OrbitModel(new ViewSettings{Tilt=tilt,Zoom=zoom,Sensitivity=speed,PitchSensitivity=speed});
                m.EnterArea(true);
                m.Step(0,.004,width,height,width/2,height/2,true,false,false,false);
                runs++;
                long now=50;
                for(int i=0;i<250;i++) {
                    now=50+i*1000/rate;
                    int dx=rng.Next(-150,151), dy=rng.Next(-115,116);
                    int x=raw?10:m.X+dx,y=raw?22:m.Y+dy;
                    var action=m.Step(now,1.0/rate,width,height,x,y,true,false,false,false,raw,dx,dy);
                    if(action!=OrbitModel.Motion.Aim || m.X!=width/2 || m.Y<height*.43 || m.Y>height*.64 ||
                       m.View.Heading>Math.PI || m.View.Heading< -Math.PI || m.View.Pitch<CameraPose.MinPitch ||
                       m.View.Pitch>CameraPose.MaxPitch || Double.IsNaN(m.View.Heading))
                        throw new Exception("Out of range at frame "+frames);
                    frames++;
                }
                m.Step(now+8,.004,width,height,m.X,m.Y,true,true,true,false);
                Assert(m.Step(now+20,.004,width,height,m.X,m.Y,true,false,false,false)==OrbitModel.Motion.Free,
                    "release during motion");
                Assert(m.Step(now+25,.004,width,height,12,15,true,false,false,false)==OrbitModel.Motion.None,"stays free");
                Assert(m.Step(now+42,.004,width,height,12,15,true,false,true,false)==OrbitModel.Motion.Aim &&
                    m.X==width/2,"safe recapture");
            }
            Console.WriteLine("Passed {0:N0} input sequences across {1:N0} simulated frames.",runs,frames);
        }

        static void TestOwnership()
        {
            byte[] a=new byte[96];
            Assert(SceneOrbit.NodeCount(a,0)==0,"empty camera list");
            for(int i=0;i<3;i++) BitConverter.GetBytes(1048576L+56*i).CopyTo(a,8*i);
            Assert(SceneOrbit.NodeCount(a,0)==1,"one well-formed zoom node");
            Assert(SceneOrbit.NodeCount(a,1)==0,"no second list");
            a[8]++;
            Assert(SceneOrbit.NodeCount(a,0)==0,"invalid camera list size");
            string[] names={"tpczoom","tpcaxis","tpcpan","tpctilt"};
            for(int i=0;i<4;i++) {
                byte[] node=new byte[184];
                var name=names[i];
                System.Text.Encoding.Unicode.GetBytes(name).CopyTo(node,8);
                BitConverter.GetBytes((long)name.Length).CopyTo(node,24);
                BitConverter.GetBytes(7L).CopyTo(node,32);
                BitConverter.GetBytes(411725f+1000*i).CopyTo(node,40);
                BitConverter.GetBytes(417175f+1000*i).CopyTo(node,44);
                BitConverter.GetBytes(1f).CopyTo(node,108);
                Assert(SceneOrbit.Owned(node,i),"local authored camera field");
                Assert(!SceneOrbit.Owned(node,(i+1)%4),"wrong camera channel rejected");
                foreach(int b in new[]{8,9,24,32,40,44}) {
                    node[b]^=1;
                    Assert(!SceneOrbit.Owned(node,i),"reject incompatible scene data");
                    node[b]^=1;
                }
            }
        }

        static void Manifest()
        {
            const string game="PoE Test";
            const string tail="\"InstalledDepots\"\n{ \"2694492\" { \"manifest\" \"1\" } }\n}\n";
            string data="\"AppState\"\n{\n\t\"appid\" \"2694490\"\r\n\t\"StateFlags\"\t\"4\"\r\n"+
                "\"installdir\" \"PoE Test\"\n\"buildid\" \"27353744\"\n";
            Func<string,uint> build = delegate(string acf) { return SteamManifest.Read(acf,game); };
            Assert(build(data+tail)==SteamPatch.OriginalBuild,"released manifest");
            string update=data.Replace("27353744","27404403");
            Assert(build(update+tail)==27404403,"updated manifest");
            Assert(build(update+"\"TargetBuildID\" \"27404403\"\n"+tail)==27404403,"matching target");
            Assert(build(update+"\"TargetBuildID\" \"0\"\n"+tail)==27404403,"no target");
            Assert(build(update.Replace("27404403","28000000")+tail)==28000000,"future candidate");
            Reject<IOException>(delegate { build(update+"\"TargetBuildID\" \"28000000\"\n"+tail); },"pending patch");
            Reject<IOException>(delegate { build((data+tail).Replace("\"4\"","\"1026\"")); },"Steam busy");
            Assert(build(update+"\"BytesToStage\" \"8000000000\" \"BytesStaged\" \"8000000000\" "+tail)==27404403,"complete large update");
            Reject<IOException>(delegate { build(update+"\"BytesToDownload\" \"1024\" \"BytesDownloaded\" \"512\" "+tail); },"partial download");
            Reject<IOException>(delegate { build(update+"\"BytesToStage\" \"512\" \"BytesStaged\" \"0\" "+tail); },"partial install");
            Reject<IOException>(delegate { build(update+"\"BytesToStage\" \"512\" "+tail); },"incomplete metadata");
            foreach (string bad in new[] { data.Replace("2694490","1")+tail, data.Replace("27353744","27353743")+tail,
                    data.Replace("27353744","027353744")+tail, data.Replace("27353744","27404403b")+tail,
                    data.Replace("installdir","game_path")+tail, data.Replace("PoE Test","Other")+tail,
                    data.Replace("buildid","TargetBuildID")+tail, data+"\"buildID\" \"27404403\"\n"+tail,
                    data+"\"buildid\" { }\n"+tail, data, data+tail+"extra", data+tail+data+tail,
                    data.Replace("buildid","TargetBuildID")+tail.Replace("manifest","buildid").Replace("\"1\"","\"27353744\""),
                    "", "\"AppState\" { }" })
                Reject<InvalidDataException>(delegate { build(bad); },"ambiguous or invalid install");
            foreach (string tag in new[] {"1.0.0","1.0.0b","1.0.0c","1.0.1","1.0.12a"})
                Assert(ClientLayout.ReadVersion(" tags/1.0.0\0/tags/"+tag+"\0 Windows x64\0")==tag,"exact signed release marker");
            foreach (string tag in new[] { "1.0.0", " tags/1.0.0\0", "/tags/1.0.0b", "/tags/1.0.0b\0/tags/1.1.0\0",
                "/tags/1.0.0beta\0","/tags/1.0.01\0","/tags/1.0.0b-test\0","/tags/1.1.0\0","/tags/2.0.0\0","/tags/0.5.5h\0" })
                Reject<InvalidDataException>(delegate { ClientLayout.ReadVersion(tag); },"unexpected release marker");
            Reject<InvalidDataException>(delegate {
                string tag;
                ClientLayout.Camera(new MemoryStream(new byte[63]),out tag);
            }, "truncated client");
        }

        static void Waits()
        {
            var sequence = new Queue<int>(new[] {0,1,0,0,2,2,0,0,0,2,2});
            int ticks = 0, seen = 0;
            bool ran = SteamSession.Watch(delegate { return sequence.Count > 0 ? sequence.Dequeue() : 0; },
                delegate { ticks++; }, delegate { seen++; }, CancellationToken.None);
            Assert(ran && ticks == 20 && seen == 1, "bootstrap and relaunch");
            ticks = 0;
            ran = SteamSession.Watch(delegate { return 0; }, delegate { ticks++; }, delegate {}, CancellationToken.None);
            Assert(!ran && ticks == 300, "timeout");
            ticks = 0;
            ran = SteamSession.Watch(delegate { return 0; }, delegate { ticks++; }, delegate {}, new CancellationToken(true));
            Assert(!ran && ticks == 0, "cancelled before launch");
            ticks = 0;
            ran = SteamSession.Watch(delegate { return ticks < 2 ? 2 : 0; }, delegate { ticks++; }, delegate {}, new CancellationToken(true));
            Assert(ran && ticks == 11, "never restore during play");
        }

        static void Recovery(string dir)
        {
            string root = Path.Combine(dir,"recovery");
            string bundleDir = Path.Combine(root,"Bundles2");
            Directory.CreateDirectory(bundleDir);
            string index = SteamSession.IndexPath(root), original = index + ".poe2tpc-sky-original";
            string bundle = Path.Combine(bundleDir,"Poe2TpcSkies.bundle.bin");
            string record = Path.Combine(bundleDir,"poe2tpc-skies.session");
            string receipt = Path.Combine(bundleDir,"poe2tpc-scenes.settings");
            File.WriteAllText(index, "stock");
            string before = ReleaseFiles.HashFile(index);
            Reject<IOException>(delegate { SteamPatch.Verify(index,SteamPatch.OriginalIndex); }, "unknown hash");
            File.WriteAllText(record,"truncated");
            Reject<InvalidDataException>(delegate { AreaSkyFiles.Restore(root); }, "bad record");
            Assert(File.ReadAllText(index)=="stock" && File.Exists(record),"bad record untouched");
            File.WriteAllText(index+".poe2tpc-sky-stage","partial");
            File.WriteAllText(bundle+".stage","partial");
            string zeros=new string('0',64);
            File.WriteAllLines(record,new[] {before,zeros,zeros});
            Reject<InvalidDataException>(delegate { AreaSkyFiles.Restore(root); },"unrelated legacy session");
            File.WriteAllText(record,AreaSkyFiles.Record(before,zeros,zeros,27404403).Replace("Steam-1.0","Steam-2.0"));
            Reject<InvalidDataException>(delegate { AreaSkyFiles.Restore(root); },"unknown session format");
            File.WriteAllText(record,AreaSkyFiles.Record(before,zeros,zeros,27404403));
            Reject<IOException>(delegate { AreaSkyFiles.RequireClean(root); },"prevent second session");
            AreaSkyFiles.Restore(root);
            Assert(Directory.GetFiles(bundleDir).Length==1,"interrupted preparation");
            File.Copy(index,original);
            File.WriteAllText(index,"modified");
            File.WriteAllText(bundle,"temporary");
            File.WriteAllText(receipt,"receipt");
            File.WriteAllText(record,AreaSkyFiles.Record(before,ReleaseFiles.HashFile(index),ReleaseFiles.HashFile(bundle),27404403));
            File.WriteAllText(index,"steam update");
            Reject<IOException>(delegate { AreaSkyFiles.Restore(root); }, "preserve user changes");
            Assert(File.ReadAllText(index)=="steam update" && File.Exists(original),"update preserved");
            File.WriteAllText(index,"modified");
            File.WriteAllText(original,"unexpected");
            Reject<IOException>(delegate { AreaSkyFiles.Restore(root); }, "changed backup");
            File.WriteAllText(original,"stock");
            AreaSkyFiles.Restore(root);
            AreaSkyFiles.Restore(root);
            Assert(ReleaseFiles.HashFile(index)==before && Directory.GetFiles(bundleDir).Length==1,"restoration is idempotent");
            File.Delete(index);
            Directory.Delete(bundleDir);
            Directory.Delete(root);
        }

        static void Integration(string root, string release)
        {
            if (!File.Exists(Path.Combine(root, "fixture-only.flag")) || File.Exists(Path.Combine(root, "PathOfExileSteam.exe")))
                throw new Exception("Expected an isolated fixture");
            string log = Path.Combine(root, "fixture.log"), index = SteamSession.IndexPath(root);
            var settings = new ViewSettings();
            string original=ReleaseFiles.HashFile(index);
            const uint build=27404403;
            Reject<OperationCanceledException>(delegate {
                AreaSkyFiles.Apply(root,release,5,19800,false,log,settings.Arguments(),build,original,
                    delegate { Assert(!AreaSkyFiles.HasSession(root),"no session before validation"); throw new OperationCanceledException(); });
            }, "cancel after preparation");
            Assert(!AreaSkyFiles.HasSession(root) && ReleaseFiles.HashFile(index)==original,"cancel preserves index");
            // Simulate Steam replacing the index during preparation. The only
            // writable file here is a private copy, never a linked archive.
            string previous=index+".fixture";
            Reject<IOException>(delegate {
                AreaSkyFiles.Apply(root,release,5,19800,false,log,settings.Arguments(),build,original,
                    delegate { File.Move(index,previous); File.WriteAllText(index,"update"); });
            },"patch interrupt");
            Assert(!AreaSkyFiles.HasSession(root) && File.ReadAllText(index)=="update","no rollback over Steam");
            File.Replace(previous,index,null);
            AreaSkyFiles.RequireClean(root);
            AreaSkyFiles.Apply(root,release,5,19800,false,log,settings.Arguments(),build,original,delegate {});
            Assert(AreaSkyFiles.HasSession(root) && ReleaseFiles.HashFile(index)!=original,"active overlay");
            Assert(File.ReadAllText(log).Contains("Camera: WASD mouse orbit."),"camera acknowledgement");
            Assert(File.ReadAllText(Path.Combine(root,"Bundles2","poe2tpc-scenes.settings")).EndsWith(" "+settings.Arguments(),StringComparison.Ordinal), "receipt identifies this camera mode");
            AreaSkyFiles.Restore(root);
            SteamPatch.Verify(index,original);
            Assert(!AreaSkyFiles.HasSession(root),"restored");
        }

        static void Client(string root)
        {
            AreaSkyFiles.RequireClean(root);
            var patch=SteamPatch.Detect(root);
            Console.WriteLine(patch.Label);
            patch.VerifyUnchanged(root);
            Assert(patch.CameraRva>0 && patch.CameraRva%8==0,"aligned camera identity");
            if (patch.Build==SteamPatch.OriginalBuild) {
                Assert(patch.CameraRva==0x4c13080 && patch.IndexHash==SteamPatch.OriginalIndex,"original release");
                return;
            }
            if (patch.Build==27404403) Assert(patch.CameraRva==0x4c16280 && patch.Version=="1.0.0b","December hotfix");
            byte[] image=File.ReadAllBytes(Path.Combine(root,"PathOfExileSteam.exe"));
            Func<int> layout=delegate {
                string version;
                using (var s=new MemoryStream(image,false)) return ClientLayout.Camera(s,out version);
            };
            Assert(layout()==patch.CameraRva,"independent file check");
            // These negative cases change a private array, never the installed file.
            int pe=BitConverter.ToInt32(image,60);
            foreach (int at in new[] {0,pe,pe+4,pe+24,pe+164,pe+264}) {
                image[at]^=1;
                Reject<InvalidDataException>(delegate { layout(); },"incompatible PE header");
                image[at]^=1;
            }
            int section=pe+264, table=0, text=0, textRva=0;
            for(int i=0; i<BitConverter.ToUInt16(image,pe+6); ++i,section+=40) {
                string name=System.Text.Encoding.ASCII.GetString(image,section,8).TrimEnd('\0');
                if(name==".pdata") table=BitConverter.ToInt32(image,section+20);
                if(name==".text") {
                    text=BitConverter.ToInt32(image,section+20);
                    textRva=BitConverter.ToInt32(image,section+12);
                }
            }
            int entry=0;
            for(int offset=0;offset<=BitConverter.ToInt32(image,pe+164)-72;offset+=12) {
                int addr=BitConverter.ToInt32(image,table+offset);
                if(BitConverter.ToInt32(image,table+offset+4)!=addr+23 ||
                    BitConverter.ToInt32(image,table+offset+64)!=addr+501) continue;
                int start=addr+text-textRva;
                if (start>0 && start+501<image.Length && addr+17+BitConverter.ToInt32(image,start+13)==patch.CameraRva)
                    entry=table+offset;
            }
            Assert(entry>0,"camera metadata entry");
            int block=BitConverter.ToInt32(image,entry)+text-textRva;
            // Simulate another link of the exact same camera layout without
            // modifying any PE file, loading the game or using a live process.
            var layoutBytes=new byte[501];
            Array.Copy(image,block,layoutBytes,0,layoutBytes.Length);
            int location=BitConverter.ToInt32(image,entry);
            foreach (int shift in new[] {-8192, 0, 4096, 12288, 65536}) {
                int expected=patch.CameraRva+shift;
                Assert(ClientLayout.VerifyOwner(layoutBytes,location+shift,expected-16,expected+32)==expected,"moved camera layout");
            }
            Reject<InvalidDataException>(delegate { ClientLayout.VerifyOwner(layoutBytes,location,patch.CameraRva+8,patch.CameraRva+32); },"below data bounds");
            Reject<InvalidDataException>(delegate { ClientLayout.VerifyOwner(layoutBytes,location,patch.CameraRva,patch.CameraRva+8); },"truncated pair");
            foreach (int at in new[] {entry+4,block+1,block+13,block+357,block+380,block+474,block+484}) {
                image[at]^=1;
                Reject<InvalidDataException>(delegate { layout(); },"incompatible camera data");
                image[at]^=1;
            }
            Array.Copy(image,entry,image,table,72);
            Reject<InvalidDataException>(delegate { layout(); },"duplicate layout");
            patch.VerifyUnchanged(root);
            Console.WriteLine("Verified client signatures, layout checks and original file hashes.");
        }

        public static int Main(string[] args)
        {
            if (args.Length == 2 && args[0]=="--client") Client(args[1]);
            else if (args.Length == 2) Integration(args[0], args[1]);
            else {
                string temp = Path.Combine(Path.GetTempPath(),"Poe2Tpc-tests-"+Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(temp);
                Settings(temp);
                Input(temp);
                Manifest();
                Waits();
                Recovery(temp);
                Directory.Delete(temp);
            }
            Console.WriteLine("Steam 1.0 launcher passed " + checks + " checks.");
            return 0;
        }
    }
}
