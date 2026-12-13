using System;

namespace Poe2Tpc
{
    // Coordinates follow the game. Z increases downwards. With no turn, the
    // camera faces (1,1,0). Its screen-right direction is (1,-1,0).
    internal struct CameraPose
    {
        internal const double Degree = Math.PI / 180.0;
        internal const double MinPitch = 7 * Degree, MaxPitch = 58 * Degree;
        internal const double MaxZoom = 1.65;
        internal const double Focal = 1.8660254037844386; // screen heights, 30 degree vertical FOV
        internal double Heading, Pitch, BasePitch, ForwardX, ForwardY;
        internal double Radius, Ahead, Lateral, Depth, Reticle;
        internal double PanX, PanY, PanAngle, PanDistance;

        internal static double Clamp(double value, double low, double high)
        {
            return Math.Max(low,Math.Min(high,value));
        }

        internal static double Wrap(double a)
        {
            return a - 2*Math.PI*Math.Floor((a+Math.PI)/(2*Math.PI));
        }

        internal static double AimHeight(double pitch, double aim)
        {
            // The sight rides a short vertical track. Look up to lift it,
            // with enough clearance below the horizon for ground targeting.
            return Clamp(aim + 0.0027*(pitch/Degree-22),0.44,0.625);
        }

        internal static CameraPose Frame(double heading, double pitch, double zoom, double shoulder, double aim)
        {
            CameraPose v = new CameraPose();
            v.Heading=Wrap(heading);
            v.Pitch=Clamp(pitch,MinPitch,MaxPitch);
            v.Reticle=AimHeight(v.Pitch,aim);
            double azimuth=Math.PI/4+v.Heading;
            double fx=v.ForwardX=Math.Cos(azimuth), fy=v.ForwardY=Math.Sin(azimuth);
            double q=Clamp(zoom,0,MaxZoom);
            double flat=Math.Sqrt(2)*(600+400*q), high=1610.75*(0.3+0.7*q);
            v.BasePitch=Math.Atan2(high,flat);
            v.Radius=Math.Sqrt(flat*flat + high*high);

            // Place the feet near the lower fifth. Solve the perspective
            // projection for a forward translation on the ground. The upper
            // bound on translation keeps the eye behind the player near level.
            double p=v.Pitch, s=Math.Sin(p), c=Math.Cos(p), z=75*(1-q);
            double feet=0.80-0.075*Clamp((22-p/Degree)/15,0,1);
            double t=(feet-0.5)/Focal;
            double desired=(t*v.Radius+z*(t*s-c))/(s+t*c);
            v.Ahead=Clamp(desired,0,Math.Min(v.Radius*0.46,(v.Radius-710)/c));
            v.Depth=v.Radius-v.Ahead*c+z*s;
            // The shoulder is a translation parallel to the image plane.
            // Its sign never changes the native heading or movement basis.
            v.Lateral=shoulder*0.001*v.Depth/Focal;
            double lead=v.Ahead+40*Math.Sqrt(2);
            v.PanX=fx*lead+fy*v.Lateral;
            v.PanY=fy*lead-fx*v.Lateral;
            v.PanDistance=Math.Sqrt(v.PanX*v.PanX+v.PanY*v.PanY);
            v.PanAngle=Math.Atan2(-v.PanX,v.PanY);
            if (v.PanAngle<0) v.PanAngle+=Math.PI*2;
            return v;
        }

        // Rotation around the already turned camera's horizontal right axis.
        // LookAt owns yaw. Applying it twice here would decouple W from aim.
        internal void TiltMatrix(float[] m)
        {
            double x=ForwardY,y=-ForwardX, c=Math.Cos(BasePitch-Pitch),s=Math.Sin(BasePitch-Pitch);
            m[0]=(float)(c+x*x*(1-c)); m[1]=(float)(x*y*(1-c)); m[2]=(float)(y*s); m[3]=0;
            m[4]=m[1]; m[5]=(float)(c+y*y*(1-c)); m[6]=(float)(-x*s); m[7]=0;
            m[8]=-m[2]; m[9]=-m[6]; m[10]=(float)c; m[11]=0;
            m[12]=m[13]=m[14]=0; m[15]=1;
        }
    }
}
