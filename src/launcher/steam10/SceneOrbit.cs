using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

namespace Poe2Tpc
{
    // Only the four local-player scene nodes created by view.rs in this launch.
    // No executable edits, code loading, player state, movement or key changes.
    // Unknown layouts and absent or duplicated names leave the pointer free.
    internal sealed class SceneOrbit : IDisposable
    {
        const int Zoom=0, Axis=1, Pan=2, Tilt=3;
        static readonly string[] Names = { "tpczoom", "tpcaxis", "tpcpan", "tpctilt" };
        static readonly int[] Sizes = { 56,64,80,184 };
        readonly SafeFileHandle client;
        readonly long viewManager;
        readonly byte[] link=new byte[8], directory=new byte[96], confirm=new byte[96];
        readonly byte[] sample=new byte[4], current=new byte[184];
        readonly long[] slot=new long[4];
        readonly float[][] frame={new float[1],new float[2],new float[3],new float[16]};
        readonly int pid;

        [DllImport("kernel32.dll")]
        static extern SafeFileHandle OpenProcess(uint rights, bool inherit, int pid);
        [DllImport("kernel32.dll")]
        static extern bool ReadProcessMemory(SafeFileHandle game, IntPtr address, [Out] byte[] values, IntPtr size, out IntPtr count);
        [DllImport("kernel32.dll",EntryPoint="WriteProcessMemory")]
        static extern bool SetViewFloats(SafeFileHandle game, IntPtr address, [In] float[] values, IntPtr size, out IntPtr count);
        [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out int id);

        internal SceneOrbit(string root,int gameId,DateTime opened,string receipt,SteamPatch patch)
        {
            if (!AreaSkyFiles.HasSession(root) ||
                File.ReadAllText(Path.Combine(root,"Bundles2","poe2tpc-scenes.settings"))!=receipt ||
                !(receipt.EndsWith(" orbit-reticle",StringComparison.Ordinal) || receipt.EndsWith(" orbit",StringComparison.Ordinal)))
                throw new InvalidDataException("No matching orbit scene in this session.");
            using (var game=Process.GetProcessById(gameId)) {
                if (game.StartTime.ToUniversalTime()<opened ||
                    !String.Equals(game.MainModule.FileName,Path.Combine(root,"PathOfExileSteam.exe"),StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Orbit requires the Steam client started by this launcher.");
                patch.VerifyGame(root);
                pid=game.Id;
                viewManager=checked(game.MainModule.BaseAddress.ToInt64()+patch.CameraRva);
                const uint read=0x10,write=0x20,operation=0x8;
                client=OpenProcess(read|write|operation,false,pid);
                if (client.IsInvalid || game.HasExited) {
                    client.Dispose();
                    throw new InvalidOperationException("Camera settings unavailable. The pointer is free.");
                }
            }
        }

        public void Dispose() { client.Dispose(); }

        static bool Aligned(long address)
        {
            return address>=65536 && address<=0x7ffffff00000 && (address&7)==0;
        }

        long Link(long address)
        {
            IntPtr n;
            if (!Aligned(address) || !ReadProcessMemory(client,new IntPtr(address),link,new IntPtr(8),out n) || n.ToInt64()!=8)
                return 0;
            long value=BitConverter.ToInt64(link,0);
            return Aligned(value) ? value : 0;
        }

        long DirectoryAddress()
        {
            long manager=Link(viewManager);
            if (manager==0) return 0;
            long area=Link(manager+0x350);
            if (area==0) return 0;
            long views=Link(area+0x48);
            if (views==0) return 0;
            long local=Link(views);
            if (local==0) return 0;
            long scene=Link(local+0x1a0);
            return scene==0 ? 0 : scene+0x1350;
        }

        internal static int NodeCount(byte[] data,int channel)
        {
            if (data==null || data.Length!=96 || channel<Zoom || channel>Tilt) return 0;
            int i=channel*24, size=Sizes[channel];
            long a=BitConverter.ToInt64(data,i), b=BitConverter.ToInt64(data,i+8), c=BitConverter.ToInt64(data,i+16);
            if (!Aligned(a) || !Aligned(b) || !Aligned(c) || b<=a || c<b ||
                b-a>256*size || c-a>1024*size || (b-a)%size!=0 || (c-a)%size!=0) return 0;
            return (int)((b-a)/size);
        }

        internal static bool Owned(byte[] data,int channel)
        {
            if (channel<Zoom || channel>Tilt || data==null || data.Length<Sizes[channel]) return false;
            string name=Names[channel];
            // Unique inner and outer radii are also our scene format signature.
            if (BitConverter.ToSingle(data,40)!=411725+channel*1000 ||
                BitConverter.ToSingle(data,44)!=417175+channel*1000 ||
                BitConverter.ToInt64(data,24)!=name.Length || BitConverter.ToInt64(data,32)!=7 ||
                BitConverter.ToUInt16(data,8+name.Length*2)!=0) return false;
            for(int i=0;i<name.Length;i++)
                if(BitConverter.ToUInt16(data,8+i*2)!=name[i]) return false;
            if (channel==Pan && (BitConverter.ToSingle(data,60)!=0 || BitConverter.ToSingle(data,64)!=0 ||
                data[68]!=0 || BitConverter.ToInt64(data,72)!=0)) return false;
            if (channel==Tilt && (BitConverter.ToSingle(data,176)!=0 || BitConverter.ToSingle(data,180)!=0 ||
                BitConverter.ToSingle(data,108)!=1)) return false;
            return true;
        }

        bool ReadNode(int channel,long position)
        {
            IntPtr n;
            return ReadProcessMemory(client,new IntPtr(position),current,new IntPtr(Sizes[channel]),out n) &&
                n.ToInt64()==Sizes[channel];
        }

        bool LocalNodes(long address)
        {
            IntPtr n;
            if (address==0 || !ReadProcessMemory(client,new IntPtr(address),directory,new IntPtr(96),out n) ||
                    n.ToInt64()!=96) return false;
            for (int type=Zoom;type<=Tilt;type++) {
                int count=NodeCount(directory,type);
                long first=BitConverter.ToInt64(directory,24*type);
                slot[type]=0;
                for (int i=0;i<count;i++) {
                    long next=first+i*Sizes[type];
                    if (!ReadNode(type,next)) return false;
                    if (!Owned(current,type)) continue;
                    if (slot[type]!=0) return false;
                    slot[type]=next;
                }
                if (slot[type]==0) return false;
            }
            return true;
        }

        bool SameScene(long address,IntPtr window)
        {
            IntPtr n;
            int owner;
            if (GetForegroundWindow()!=window || GetWindowThreadProcessId(window,out owner)==0 || owner!=pid ||
                address!=DirectoryAddress() || !ReadProcessMemory(client,new IntPtr(address),confirm,new IntPtr(96),out n) ||
                n.ToInt64()!=96) return false;
            for(int i=0;i<96;i++) if(confirm[i]!=directory[i]) return false;
            return true;
        }

        internal double ActiveZoom { get; private set; }

        internal bool Present(OrbitMotion motion,IntPtr window)
        {
            long address=DirectoryAddress();
            if (!LocalNodes(address)) return false;
            IntPtr n;
            if (!ReadProcessMemory(client,new IntPtr(address+0xb4),sample,new IntPtr(4),out n) || n.ToInt64()!=4)
                return false;
            double zoom=BitConverter.ToSingle(sample,0);
            if (!(zoom>=0 && zoom<=2.0 && motion.Range>=0.0999 && motion.Range<=CameraPose.MaxZoom+0.0001))
                return false;
            if (!ReadProcessMemory(client,new IntPtr(address+0x64),sample,new IntPtr(4),out n) || n.ToInt64()!=4)
                return false;
            double applied=BitConverter.ToSingle(sample,0);
            if (!(applied>=-2*Math.PI && applied<=2*Math.PI)) return false;
            ActiveZoom=zoom;
            // The native view consumes its heading a frame after the pan.
            // Translate and tilt against the heading the scene has accepted.
            CameraPose pose=motion.Pose(applied,zoom);
            frame[Zoom][0]=(float)motion.Range;
            frame[Axis][0]=frame[Axis][1]=(float)motion.Heading;
            frame[Pan][0]=frame[Pan][1]=(float)pose.PanDistance;
            frame[Pan][2]=(float)pose.PanAngle;
            pose.TiltMatrix(frame[Tilt]);
            if (!SameScene(address,window)) return false;
            for (int type=Zoom;type<=Tilt;type++) {
                // Recheck ownership immediately before each changed field.
                // Only the four floats/arrays above can be written. Never
                // replace a name, radius, reference, timestamp or vector.
                if (!ReadNode(type,slot[type]) || !Owned(current,type)) return false;
                float[] values=frame[type];
                bool changed=false;
                for (int j=0;j<values.Length;j++) {
                    float value=values[j];
                    if (Single.IsNaN(value) || Single.IsInfinity(value) || Math.Abs(value)>1800) return false;
                    if (BitConverter.ToSingle(current,48+4*j)!=value) changed=true;
                }
                if (!changed) continue;
                int bytes=values.Length*4;
                if (!SetViewFloats(client,new IntPtr(slot[type]+48),values,new IntPtr(bytes),out n) ||
                    n.ToInt64()!=bytes) return false;
            }
            return true;
        }
    }
}
