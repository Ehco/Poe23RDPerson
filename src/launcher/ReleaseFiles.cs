using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

namespace Poe2Tpc
{
    internal static class ReleaseFiles
    {
        internal static string Hash(Stream input)
        {
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "").ToLowerInvariant();
        }

        // Every build extracts its own release dir; old ones are dead weight unless the
        // running game still holds a file open, which is why each delete is silently skipped.
        internal static void Prune(string home, string keep)
        {
            string root = Path.Combine(home, "releases");
            if (!Directory.Exists(root)) return;
            foreach (string sibling in Directory.GetDirectories(root)) {
                if (string.Equals(Path.GetFullPath(sibling), Path.GetFullPath(keep), StringComparison.OrdinalIgnoreCase)) continue;
                try { Directory.Delete(sibling, true); } catch { }
            }
        }

        internal static string HashFile(string file)
        {
            using (var input = File.OpenRead(file)) return Hash(input);
        }

        // The release index is compiled into this executable, including hashes for its private .NET runtime.
        internal static string Prepare(string home, CancellationToken cancel)
        {
            Assembly assembly = typeof(ReleaseFiles).Assembly;
            string index, release;
            using (Stream input = assembly.GetManifestResourceStream("camera.index"))
            {
                release = Hash(input).Substring(0,20);
                input.Position = 0;
                using (var reader = new StreamReader(input, Encoding.UTF8)) index = reader.ReadToEnd();
            }
            string directory = Path.Combine(home, "releases", release);
            Directory.CreateDirectory(directory);
            var missing = new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
            foreach (string line in index.Split(new[] { '\r','\n' },StringSplitOptions.RemoveEmptyEntries))
            {
                string name = line.Substring(65), expected = line.Substring(0,64);
                string path = Path.GetFullPath(Path.Combine(directory,name));
                if (!path.StartsWith(directory+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Invalid file in the release index.");
                cancel.ThrowIfCancellationRequested();
                if (!File.Exists(path) || HashFile(path) != expected) missing.Add(name,expected);
            }
            if (missing.Count == 0) { Prune(home, directory); return directory; }
            using (Stream bytes = assembly.GetManifestResourceStream("camera.zip"))
            using (var zip = new ZipArchive(bytes,ZipArchiveMode.Read))
                foreach (var item in missing)
                {
                    cancel.ThrowIfCancellationRequested();
                    var entry = zip.GetEntry(item.Key);
                    if (entry==null) throw new InvalidDataException("The download is incomplete.");
                    string final = Path.Combine(directory,item.Key);
                    Directory.CreateDirectory(Path.GetDirectoryName(final));
                    string temp = final+"."+Guid.NewGuid().ToString("N")+".tmp";
                    try {
                        using (var from=entry.Open())
                        using (var to=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                            from.CopyTo(to);
                        if (HashFile(temp)!=item.Value) throw new InvalidDataException("Download integrity check failed.");
                        if (File.Exists(final)) File.Replace(temp,final,null);
                        else File.Move(temp,final);
                    } finally { if (File.Exists(temp)) File.Delete(temp); }
                }
            Prune(home, directory);
            return directory;
        }
    }
}
