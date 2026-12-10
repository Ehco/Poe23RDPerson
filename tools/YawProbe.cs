using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
class YawProbe {
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(int acc, bool inh, int pid);
    [DllImport("kernel32.dll")] static extern bool ReadProcessMemory(IntPtr h, IntPtr addr, byte[] buf, int size, out IntPtr read);
    static IntPtr H;
    static byte[] Read(long addr, int n) { var b = new byte[n]; IntPtr g; if (!ReadProcessMemory(H, (IntPtr)addr, b, n, out g)) return null; return b; }
    static void Main() {
        foreach (var p in Process.GetProcessesByName("PathOfExileSteam")) {
            H = OpenProcess(0x0410, false, p.Id);
            if (H == IntPtr.Zero) continue;
            long mb = p.MainModule.BaseAddress.ToInt64();
            var head = Read(mb + 0x11B2FD0, 14);
            long region = BitConverter.ToInt64(head, 6) - 0x800;
            var ptrB = Read(region + 0x1F8, 8);
            long cam = BitConverter.ToInt64(ptrB, 0);
            var yawB = Read(cam + 0x3C, 4);
            var pitchB = Read(cam + 0x40, 4);
            Console.WriteLine("cam=0x" + cam.ToString("X") + " yaw=" + BitConverter.ToSingle(yawB,0).ToString("F4") + " pitch=" + BitConverter.ToSingle(pitchB,0).ToString("F4"));
            break;
        }
    }
}
