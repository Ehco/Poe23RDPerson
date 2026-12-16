using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Text.RegularExpressions;

namespace Poe2Tpc
{
    // Checks the installed, signed PE files on disk only. No network requests,
    // downloaded rules, process search, guessed deltas or user-supplied addresses.
    internal static class ClientLayout
    {
        // Digest of the DER leaf certificate on the signed 1.0.0b Steam files.
        const string Certificate = "1d568780fef115f0183d3e7958e9b43c1ce7a13337dcd763b0e0bbe98264912b";
        const string CameraLayout = "83837f40904a10308dd4fe01d138be0a2c77539e0c113163eaa77aa164ce1e13";

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct TrustFile {
            public uint Size;
            public string Name;
            public IntPtr Handle, Subject;
        }

        [StructLayout(LayoutKind.Sequential)]
        struct TrustData {
            public uint Size;
            public IntPtr Policy, Client;
            public uint UI, Revocation, Choice;
            public IntPtr File;
            public uint StateAction;
            public IntPtr State, URL;
            public uint Flags, Context;
            public IntPtr Signature;
        }

        [DllImport("wintrust.dll", ExactSpelling = true)]
        static extern int WinVerifyTrust(IntPtr window, ref Guid policy, ref TrustData data);

        internal static void VerifyPublisher(string path)
        {
            const uint NoUI = 2, FileChoice = 1, CacheOnly = 0x1000;
            var policy = new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");
            var file = new TrustFile { Size = (uint)Marshal.SizeOf(typeof(TrustFile)), Name = path };
            var data = new TrustData { Size = (uint)Marshal.SizeOf(typeof(TrustData)), UI = NoUI,
                Choice = FileChoice, Flags = CacheOnly };
            data.File = Marshal.AllocHGlobal((int)file.Size);
            try {
                Marshal.StructureToPtr(file, data.File, false);
                try {
                    if (WinVerifyTrust(new IntPtr(-1), ref policy, ref data) != 0)
                        throw new InvalidDataException("Windows could not verify the signature on " +
                            Path.GetFileName(path) + ". Check the installed Steam files before retrying.");
                } finally { Marshal.DestroyStructure(data.File, typeof(TrustFile)); }
            } finally { Marshal.FreeHGlobal(data.File); }
            using (var signer = X509Certificate.CreateFromSignedFile(path))
            using (var cert = new MemoryStream(signer.GetRawCertData(), false)) {
                if (ReleaseFiles.Hash(cert) != Certificate)
                    throw new InvalidDataException("The Steam publisher certificate has changed. A reviewed launcher update is required.");
            }
        }

        static InvalidDataException Unsupported()
        {
            return new InvalidDataException("This Steam client has a different camera layout. A compatible launcher update is required.");
        }

        internal static string ReadVersion(string data)
        {
            const string marker = "/tags/";
            int at = data.IndexOf(marker, StringComparison.Ordinal);
            if (at < 0 || data.IndexOf(marker, at + marker.Length, StringComparison.Ordinal) >= 0)
                throw Unsupported();
            at += marker.Length;
            int end = data.IndexOf('\0', at);
            if (end < at || end - at > 12) throw Unsupported();
            string tag = data.Substring(at, end - at);
            if (!Regex.IsMatch(tag, @"\A1\.0\.(?:0|[1-9][0-9]{0,2})[a-z]{0,2}\z", RegexOptions.CultureInvariant))
                throw new InvalidDataException("Only compatible Steam 1.0.x clients are supported. This game version needs a launcher update.");
            return tag;
        }

        sealed class Section {
            internal int Address, Size, Start, Length;
            internal uint Flags;
        }

        static byte[] Read(Stream stream, long at, int length)
        {
            if (at < 0 || length < 0 || at > stream.Length - length || length > 32 * 1024 * 1024)
                throw Unsupported();
            stream.Position = at;
            byte[] bytes = new byte[length];
            for (int i = 0; i < length; ) {
                int n = stream.Read(bytes, i, length - i);
                if (n == 0) throw Unsupported();
                i += n;
            }
            return bytes;
        }

        // Bound every slice to the expected section. The on-disk size of .data
        // excludes the zero-initialized area, which is present in the loaded PE.
        static Dictionary<string, Section> Sections(Stream stream)
        {
            byte[] dos = Read(stream, 0, 64);
            if (dos[0] != 'M' || dos[1] != 'Z') throw Unsupported();
            int pe = BitConverter.ToInt32(dos, 60);
            byte[] header = Read(stream, pe, 264);
            int n = BitConverter.ToUInt16(header, 6);
            int image = BitConverter.ToInt32(header, 80);
            if (pe < 64 || BitConverter.ToUInt32(header, 0) != 0x4550 ||
                BitConverter.ToUInt16(header, 4) != 0x8664 || n < 4 || n > 64 ||
                BitConverter.ToUInt16(header, 20) != 240 || BitConverter.ToUInt16(header, 24) != 0x20b ||
                BitConverter.ToUInt32(header, 132) < 4 || image < 0 || image > 512 * 1024 * 1024)
                throw Unsupported();
            var sections = new Dictionary<string, Section>(StringComparer.Ordinal);
            byte[] table = Read(stream, pe + 264L, 40 * n);
            long last = 0;
            for (int i = 0; i < table.Length; i += 40) {
                string name = Encoding.ASCII.GetString(table, i, 8).TrimEnd('\0');
                var s = new Section { Size = BitConverter.ToInt32(table, i + 8),
                    Address = BitConverter.ToInt32(table, i + 12), Length = BitConverter.ToInt32(table, i + 16),
                    Start = BitConverter.ToInt32(table, i + 20), Flags = BitConverter.ToUInt32(table, i + 36) };
                if (s.Size <= 0 || s.Length < 0 || s.Start < 0 || s.Start > stream.Length - s.Length ||
                    s.Address < last || s.Address > image - s.Size || sections.ContainsKey(name)) throw Unsupported();
                sections.Add(name, s);
                last = (long)s.Address + s.Size;
            }
            foreach (string name in new[] { ".text", ".data", ".rdata", ".pdata" })
                if (!sections.ContainsKey(name)) throw Unsupported();
            Section unwind = sections[".pdata"];
            if (unwind.Address != BitConverter.ToInt32(header, 160) || unwind.Size != BitConverter.ToInt32(header, 164) ||
                unwind.Size % 12 != 0 || unwind.Size > unwind.Length || sections[".rdata"].Size > sections[".rdata"].Length ||
                (sections[".data"].Flags & 0xe0000000u) != 0xc0000000u ||
                (sections[".text"].Flags & 0xe0000000u) != 0x60000000u) throw Unsupported();
            return sections;
        }

        internal static void VerifyBootstrapper(Stream stream)
        {
            Section names = Sections(stream)[".rdata"];
            string text = Encoding.Unicode.GetString(Read(stream, names.Start, names.Size));
            if (text.IndexOf("PathOfExile_x64\0", StringComparison.Ordinal) < 0 ||
                text.IndexOf("PathOfExile.exe\0", StringComparison.Ordinal) < 0)
                throw new InvalidDataException("The Steam startup program has changed. Check for a compatible launcher update.");
        }

        // Six contiguous x64 unwind ranges cover the 1.0.0b camera owner.
        // Only accept the complete, unique layout. Hash all 501 bytes except
        // the linker's relative displacements. Those referencing the owner
        // must agree independently on one aligned pair in the data section.
        static readonly int[] Boundaries = { 0, 23, 33, 389, 443, 467, 501 };
        static readonly int[] RelativeFields = { 13, 19, 44, 56, 85, 101, 173, 183, 193, 296, 306, 345, 357, 368, 380, 446, 474, 484 };

        internal static int Camera(Stream stream, out string version)
        {
            var sections = Sections(stream);
            Section names = sections[".rdata"], code = sections[".text"], vars = sections[".data"], unwind = sections[".pdata"];
            version = ReadVersion(Encoding.ASCII.GetString(Read(stream, names.Start, names.Size)));
            byte[] entries = Read(stream, unwind.Start, unwind.Size);
            int found = -1;
            for (int i = 0; i <= entries.Length - 6 * 12; i += 12) {
                int start = BitConverter.ToInt32(entries, i);
                if (start < code.Address || start - code.Address > Math.Min(code.Size, code.Length) - 501) continue;
                int j = 0;
                for (; j < 6; ++j)
                    if (BitConverter.ToInt32(entries, i + 12*j) != start + Boundaries[j] ||
                        BitConverter.ToInt32(entries, i + 12*j + 4) != start + Boundaries[j + 1]) break;
                if (j != 6) continue;
                if (found != -1) throw Unsupported();
                found = start;
            }
            if (found < 0) throw Unsupported();
            byte[] layout = Read(stream, code.Start + (long)found - code.Address, 501);
            return VerifyOwner(layout, found, vars.Address + vars.Length, vars.Address + vars.Size);
        }

        internal static int VerifyOwner(byte[] layout, int found, int first, int end)
        {
            if (layout.Length != 501 || found < 0 || first <= 0 || end <= first) throw Unsupported();
            long camera = (long)found + 17 + BitConverter.ToInt32(layout, 13);
            if ((camera & 7) != 0 || camera < first || camera + 16 > end) throw Unsupported();
            foreach (int field in new[] { 13, 357, 368, 380, 446, 474, 484 }) {
                int member = field == 13 || field == 380 || field == 474 ? 0 : 8;
                if (found + (long)field + 4 + BitConverter.ToInt32(layout, field) != camera + member)
                    throw Unsupported();
            }
            layout = (byte[])layout.Clone();
            foreach (int field in RelativeFields) Array.Clear(layout, field, 4);
            using (var data = new MemoryStream(layout, false))
                if (ReleaseFiles.Hash(data) != CameraLayout) throw Unsupported();
            return (int)camera;
        }
    }
}
