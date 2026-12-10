using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace Poe2Tpc
{
    internal sealed class CameraGuide : Form
    {
        readonly Color ink=Color.FromArgb(244,235,215), gold=Color.FromArgb(224,183,113);
        readonly Color muted=Color.FromArgb(204,187,161), ground=Color.FromArgb(28,25,24);
        readonly Label state=new Label();
        readonly Button mainButton=new Button(), enterWorld=new Button();
        readonly System.Windows.Forms.Timer worldHelp=new System.Windows.Forms.Timer { Interval=45000 };
        readonly CancellationTokenSource cancel=new CancellationTokenSource();
        bool working=true, hidden;
        LaunchCamera camera;
        readonly Action finishStartup;
        readonly System.Windows.Forms.Timer guideEvents=new System.Windows.Forms.Timer { Interval=400 };

        internal CameraGuide(Action finish,EventWaitHandle activate)
        {
            finishStartup=finish;
            guideEvents.Tick+=delegate {
                if(working && activate.WaitOne(0)){
                    hidden=false; Show(); WindowState=FormWindowState.Normal; Activate();
                } else if(!working && camera!=null && camera.GameSessionEnded()) Close();
            };
            guideEvents.Start();
            Text="Poe2Tpc  |  Third-person camera";
            Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            Font=new Font("Segoe UI",10); BackColor=ground; ForeColor=ink;
            AutoScaleDimensions=new SizeF(96,96); AutoScaleMode=AutoScaleMode.Dpi;
            ClientSize=new Size(475,464); FormBorderStyle=FormBorderStyle.FixedDialog;
            MaximizeBox=false; StartPosition=FormStartPosition.CenterScreen;
            var header=new Panel{Bounds=new Rectangle(0,0,475,85),BackColor=Color.FromArgb(45,34,31)};
            header.Paint+=delegate(object sender,PaintEventArgs e) {
                var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
                using(var pen=new Pen(gold,1.4f))
                using(var bronze=new Pen(Color.FromArgb(146,108,68)))
                using(var red=new SolidBrush(Color.FromArgb(142,59,46))) {
                    g.DrawEllipse(bronze,24,26,34,34);
                    g.DrawPolygon(pen,new[]{new Point(41,13),new Point(47,36),new Point(62,43),new Point(47,49),
                        new Point(41,72),new Point(35,49),new Point(20,43),new Point(35,36)});
                    Point[] gem={new Point(41,31),new Point(47,43),new Point(41,55),new Point(35,43)};
                    g.FillPolygon(red,gem);g.DrawPolygon(pen,gem);g.DrawLine(bronze,0,84,475,84);
                }
            };
            Controls.Add(header);
            LabelAt(header,"PATH OF EXILE 2",82,11,340,22,new Font("Segoe UI",9,FontStyle.Bold),gold);
            LabelAt(header,"Third-person camera",80,34,385,40,new Font("Georgia",21),ink);
            string[,] keys={{"F8","Switch third person / native camera"},{"F10","Open camera settings"},{"F4","Switch shoulders (rebind in F10)"},{"Mouse","Look around your character"},
                {"Wheel","Zoom in and out"},{"W A S D","Move and strafe"},{"Left Alt","Toggle the free cursor (Hold in F10)"}};
            for(int i=0;i<keys.GetLength(0);++i) {
                int y=102+i*30;
                var key=LabelAt(this,keys[i,0],23,y,80,27,new Font("Segoe UI",10,FontStyle.Bold),gold);
                key.BackColor=Color.FromArgb(49,40,33);key.TextAlign=ContentAlignment.MiddleCenter;
                LabelAt(this,keys[i,1],122,y,339,27,Font,ink);
            }
            Controls.Add(new Panel{Bounds=new Rectangle(23,324,429,1),BackColor=Color.FromArgb(89,74,59)});
            state.SetBounds(23,336,426,70);state.TextAlign=ContentAlignment.MiddleLeft;state.ForeColor=muted;Controls.Add(state);
            StyleButton(mainButton,"Hide guide",317,414,135);mainButton.Click+=delegate{
                if(working){hidden=true;WindowState=FormWindowState.Minimized;}else Close();
            };
            StyleButton(enterWorld,"I'm in the world",23,414,165);enterWorld.Visible=false;
            enterWorld.Click+=delegate {if(camera!=null) camera.PlayerConfirmedWorld=true;enterWorld.Visible=false;};
            worldHelp.Tick+=delegate {worldHelp.Stop();if(working) enterWorld.Visible=true;};
            Shown+=async delegate { await StartCamera(); };
            FormClosing+=delegate(object sender,FormClosingEventArgs e) {
                worldHelp.Stop();cancel.Cancel();
                if(working){e.Cancel=true;state.Text="Finishing camera setup safely…";}
                else guideEvents.Stop();
            };
        }

        static Label LabelAt(Control parent,string value,int x,int y,int w,int h,Font font,Color color)
        {
            var l=new Label{Text=value,Bounds=new Rectangle(x,y,w,h),Font=font,ForeColor=color,
                BackColor=Color.Transparent,TextAlign=ContentAlignment.MiddleLeft,UseMnemonic=false};
            parent.Controls.Add(l);return l;
        }
        void StyleButton(Button b,string label,int x,int y,int width)
        {
            b.Text=label;b.SetBounds(x,y,width,32);b.FlatStyle=FlatStyle.Flat;b.BackColor=Color.FromArgb(52,43,37);
            b.ForeColor=ink;b.FlatAppearance.BorderColor=Color.FromArgb(143,109,68);Controls.Add(b);
        }
        void Report(string value)
        {
            if(IsDisposed || cancel.IsCancellationRequested) return;
            BeginInvoke((Action)delegate {
                state.Text=value;
                worldHelp.Stop();enterWorld.Visible=false;
                if(value.StartsWith("In the game,",StringComparison.Ordinal)) worldHelp.Start();
            });
        }
        bool Restart()
        {
            if(cancel.IsCancellationRequested) return false;
            return (bool)Invoke((Func<bool>)delegate {
                WindowState=FormWindowState.Normal; Activate();
                return MessageBox.Show(this,"The launcher applies area skies, view distances and camera controls before the game starts. "+
                    "Restart now to enable them for this session?",
                    "Finish camera setup",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)==DialogResult.Yes;
            });
        }
        async Task StartCamera()
        {
            bool success=false;
            try{
                camera=new LaunchCamera(Report,Restart,cancel.Token);
                var result=await Task.Run((Func<string>)camera.Run);
                if(!IsDisposed){state.Text=result;state.ForeColor=Color.FromArgb(166,214,168);}
                success=true;
            } catch(OperationCanceledException){return;}
              catch(Exception ex){if(!IsDisposed){state.Text=ex.Message;state.ForeColor=Color.FromArgb(252,183,150);}}
            finally{
                working=false;worldHelp.Stop();finishStartup();
                if(!IsDisposed){mainButton.Text="Done";enterWorld.Visible=false;
                    if(cancel.IsCancellationRequested || (hidden&&success)) Close();
                    else if(hidden) WindowState=FormWindowState.Normal;
                }
            }
        }
    }

    internal static class Program
    {
        [STAThread] static void Main(string[] args)
        {
            if(args.Length>0 && args[0]=="--restore-scenery") { SceneryFiles.WaitAndRestore(args); return; }
            using(var activate=new EventWaitHandle(false,EventResetMode.AutoReset,@"Local\Poe2Tpc.ShowGuide"))
            using(var instance=new Mutex(false,@"Local\Poe2Tpc.WindowsLauncher")) {
                bool owned;
                try {owned=instance.WaitOne(0);}catch(AbandonedMutexException){owned=true;}
                if(!owned){activate.Set();return;}
                Action finish=delegate {if(owned){owned=false;instance.ReleaseMutex();}};
                try {
                    Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
                    Application.Run(new CameraGuide(finish,activate));
                } finally {finish();}
            }
        }
    }
}
