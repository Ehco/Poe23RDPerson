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
        // Digest of the DER leaf certificate on the signed Steam files.
        const string Certificate = "1d568780fef115f0183d3e7958e9b43c1ce7a13337dcd763b0e0bbe98264912b";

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

        // The pinned release camera owner is recorded in SteamPatch.CurrentCamera.
    }
}
