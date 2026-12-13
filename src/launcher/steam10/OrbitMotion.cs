using System;

namespace Poe2Tpc
{
    // Use the 0.5.5 raw mouse gain and angular damping. Integrate both axes
    // on every sample. No programmatic cursor movement steers the camera.
    internal sealed class OrbitMotion
    {
        internal const double RadiansPerCount=0.0025, Damping=22;
        double gainX,gainY, pendingYaw,targetPitch,targetShoulder,velocity;
        internal double TargetShoulder { get { return targetShoulder; } }
        bool initialized, editedHeading, editedPitch;
        internal double DisplayHeading { get { return editedHeading ? CameraPose.Wrap(Heading+pendingYaw) : Heading; } }
        internal double DisplayPitch { get { return editedPitch ? targetPitch : Pitch; } }
        internal double Heading { get; private set; }
        internal double Pitch { get; private set; }
        internal double Shoulder { get; private set; }
        internal double Aim { get; private set; }
        internal double Range { get; private set; }
        internal double TargetRange { get; private set; }
        internal double Reticle { get { return CameraPose.AimHeight(Pitch,Aim); } }
        internal CameraPose Pose(double appliedHeading,double zoom)
        {
            return CameraPose.Frame(appliedHeading,Pitch,zoom,Shoulder,Aim);
        }

        internal void Configure(ViewSettings options)
        {
            gainX=RadiansPerCount*options.Sensitivity/100*(options.InvertX ? -1 : 1);
            gainY=RadiansPerCount*options.PitchSensitivity/100*(options.InvertY ? -1 : 1);
            Aim=options.Aim*0.01;
            if (!initialized) {
                Heading=CameraPose.Wrap(options.Heading*CameraPose.Degree);
                Pitch=targetPitch=CameraPose.Clamp(options.Tilt*CameraPose.Degree,CameraPose.MinPitch,CameraPose.MaxPitch);
                Range=TargetRange=options.Zoom*0.01;
                Shoulder=targetShoulder=options.Shoulder;
                initialized=true;
            }
        }

        internal void Flip()
        {
            targetShoulder=-targetShoulder;
        }

        internal void Adjust(ViewSettings v,LiveControls.Fields fields)
        {
            if ((fields & LiveControls.Fields.Shoulder)!=0) targetShoulder=v.Shoulder;
            if ((fields & LiveControls.Fields.Range)!=0) SetRange(v.Zoom*0.01);
            if ((fields & LiveControls.Fields.Pitch)!=0) {
                targetPitch=v.Tilt*CameraPose.Degree;
                editedPitch=true;
            }
            if ((fields & LiveControls.Fields.Heading)!=0) {
                pendingYaw=CameraPose.Wrap(v.Heading*CameraPose.Degree-Heading);
                editedHeading=true;
            }
        }

        internal void ExtendRange(int wheel,double displayedZoom)
        {
            if (wheel<0 && (displayedZoom>=Range-0.003 || TargetRange>Range+0.003))
                SetRange(TargetRange-wheel/1200.0);
        }

        internal bool Moving {
            get { return pendingYaw!=0 || targetPitch!=Pitch || Shoulder!=targetShoulder || TargetRange!=Range; }
        }

        internal void SetRange(double value)
        {
            TargetRange=CameraPose.Clamp(value,0.10,CameraPose.MaxZoom);
        }

        internal void Reset()
        {
            // Drop in-flight mouse travel on release. An explicit F10 edit
            // survives a second Alt tap or focus change before it settles.
            if (!editedHeading) pendingYaw=0;
            if (!editedPitch) targetPitch=Pitch;
            velocity=0;
        }

        internal void Move(int dx,int dy)
        {
            // Keep pending travel continuous across +/- pi and support rapid
            // reversals without snapping to a different sampled direction.
            if (dx!=0) editedHeading=false;
            if (dy!=0) editedPitch=false;
            pendingYaw-=dx*gainX;
            targetPitch=CameraPose.Clamp(targetPitch+dy*gainY,CameraPose.MinPitch,CameraPose.MaxPitch);
        }

        internal void Advance(double dt)
        {
            dt=CameraPose.Clamp(dt,0,0.05);
            double blend=1-Math.Exp(-Damping*dt);
            double delta=pendingYaw*blend;
            pendingYaw-=delta;
            Heading=CameraPose.Wrap(Heading+delta);
            Pitch+=(targetPitch-Pitch)*blend;
            Range+=(TargetRange-Range)*(1-Math.Exp(-12*dt));

            // Analytic critically damped shoulder swap, as in v90.
            const double omega=24;
            double displacement=Shoulder-targetShoulder;
            double w=velocity+omega*displacement;
            double decay=Math.Exp(-omega*dt);
            Shoulder=targetShoulder+(displacement+w*dt)*decay;
            velocity=(velocity-omega*w*dt)*decay;
            if (Math.Abs(pendingYaw)<1e-7) {
                Heading=CameraPose.Wrap(Heading+pendingYaw);
                pendingYaw=0;
                editedHeading=false;
            }
            if (Math.Abs(targetPitch-Pitch)<1e-7) {
                Pitch=targetPitch;
                editedPitch=false;
            }
            if (Math.Abs(Range-TargetRange)<0.00001) Range=TargetRange;
            if (Math.Abs(Shoulder-targetShoulder)<0.0001 && Math.Abs(velocity)<0.001) {
                Shoulder=targetShoulder; velocity=0;
            }
        }
    }

    // Implemented by the launcher's optional, non-activating sight. The
    // motion model never receives mouse buttons, key events or UI handles.
    internal interface IGamePointer
    {
        void UpdateWindow(IntPtr game, bool captured, int x, int y);
        bool ReadMotion(out int dx, out int dy, out int wheel);
        bool RawAvailable { get; }
    }

    // Combine device counts between camera polls. Once a relative device has
    // reported movement, ignore all OS pointer warps until the next capture.
    // Touch and absolute devices keep the normal position-based path.
    internal sealed class MouseCounts
    {
        readonly object gate = new object();
        IntPtr owner;
        int x, y, wheel;
        bool relative;

        internal void Select(IntPtr game)
        {
            lock (gate) {
                if (game == owner) return;
                owner = game;
                relative = false;
                x = y = wheel = 0;
            }
        }

        internal void Push(IntPtr foreground, int dx, int dy)
        {
            if (foreground == IntPtr.Zero || (dx==0 && dy==0)) return;
            lock (gate) {
                if (owner != foreground) return;
                relative = true;
                x = (int)Math.Max(-16384L, Math.Min(16384L,(long)x+dx));
                y = (int)Math.Max(-16384L, Math.Min(16384L,(long)y+dy));
            }
        }

        internal void Scroll(IntPtr foreground,int delta)
        {
            lock (gate) {
                if (owner!=IntPtr.Zero && foreground==owner)
                    wheel=(int)Math.Max(-12000L,Math.Min(12000L,(long)wheel+delta));
            }
        }

        internal bool Read(out int dx, out int dy, out int delta)
        {
            lock (gate) {
                dx=x; dy=y; delta=wheel;
                x=y=wheel=0;
                return relative;
            }
        }
    }
}
