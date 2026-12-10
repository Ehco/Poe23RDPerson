using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32;

namespace Poe2Tpc
{
    public static class SteamLibrary
    {
        public const string AppId = "2694490";
        static readonly string[] GameProcesses = { "PathOfExileSteam", "PathOfExile_x64Steam" };
        static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        static readonly Regex Pair = new Regex(
            @"""(?<key>[^""\r\n]+)""\s+""(?<value>(?:\\.|[^""\\\r\n])*)""",
            RegexOptions.CultureInvariant);
        static string portableSteam;
        [DllImport("kernel32.dll", CharSet=CharSet.Unicode)]
        static extern bool GetVolumeNameForVolumeMountPoint(string path, StringBuilder name, int size);

        public static bool IsGame(string root)
        {
            return !String.IsNullOrEmpty(root) &&
                File.Exists(Path.Combine(root, "PathOfExile_x64Steam.exe"));
        }

        public static Process RunningGame()
        {
            foreach (string name in GameProcesses)
                foreach (Process process in Process.GetProcessesByName(name))
                {
                    try {
                        if (IsGame(Path.GetDirectoryName(process.MainModule.FileName))) return process;
                    } catch (System.ComponentModel.Win32Exception) { }
                      catch (InvalidOperationException) { }
                    process.Dispose();
                }
            return null;
        }

        static string Read(string file)
        {
            try { return File.ReadAllText(file); }
            catch (IOException) { return ""; }
            catch (UnauthorizedAccessException) { return ""; }
        }

        static string Value(Match m)
        {
            return m.Groups["value"].Value.Replace("\\\\", "\\").Replace("\\\"", "\"");
        }

        static void Add(List<string> result, string value)
        {
            if (String.IsNullOrWhiteSpace(value) || !Path.IsPathRooted(value)) return;
            try {
                string path = Path.GetFullPath(value);
                if (!result.Exists(delegate(string x) { return Paths.Equals(path, x); })) result.Add(path);
            } catch (ArgumentException) { }
              catch (NotSupportedException) { }
              catch (PathTooLongException) { }
        }

        public static string[] SteamRoots()
        {
            var found = new List<string>();
            foreach (Process steam in Process.GetProcessesByName("steam"))
                using (steam) {
                    try { Add(found, Path.GetDirectoryName(steam.MainModule.FileName)); }
                    catch (System.ComponentModel.Win32Exception) { }
                    catch (InvalidOperationException) { }
                }
            foreach (RegistryHive hive in new[] { RegistryHive.CurrentUser, RegistryHive.LocalMachine })
                foreach (RegistryView view in new[] { RegistryView.Registry64, RegistryView.Registry32 })
                {
                    try {
                        using (var baseKey = RegistryKey.OpenBaseKey(hive, view))
                        using (var steam = baseKey.OpenSubKey(@"Software\Valve\Steam"))
                        {
                            if (steam == null) continue;
                            Add(found, steam.GetValue("SteamPath") as string);
                            Add(found, steam.GetValue("InstallPath") as string);
                            string exe = steam.GetValue("SteamExe") as string;
                            if (!String.IsNullOrEmpty(exe)) Add(found, Path.GetDirectoryName(exe));
                        }
                    } catch (SecurityException) { }
                }
            Add(found, portableSteam);
            return found.ToArray();
        }

        static string RegisteredGame(string library)
        {
            string apps = Path.Combine(library, "steamapps");
            string common = Path.Combine(apps, "common");
            string manifest = Read(Path.Combine(apps, "appmanifest_" + AppId + ".acf"));
            foreach (Match m in Pair.Matches(manifest))
            {
                if (!Paths.Equals(m.Groups["key"].Value, "installdir")) continue;
                string name = Value(m);
                if (name.Length == 0 || name == "." || name == ".." ||
                    name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0) break;
                string candidate = Path.Combine(common, name);
                if (IsGame(candidate)) return candidate;
            }
            return null;
        }

        public static string FindLibrary(string library)
        {
            string installed=RegisteredGame(library);
            if(installed!=null) return installed;
            string standard=Path.Combine(library,"steamapps","common","Path of Exile 2");
            return IsGame(standard)?standard:null;
        }

        public static string FromRoots(IEnumerable<string> roots)
        {
            var libraries = new List<string>();
            foreach (string root in roots) {
                Add(libraries, root);
                foreach (string relative in new[] { @"steamapps\libraryfolders.vdf", @"config\libraryfolders.vdf" })
                    foreach (Match m in Pair.Matches(Read(Path.Combine(root, relative))))
                    {
                        int legacyIndex;
                        string key = m.Groups["key"].Value;
                        if (Paths.Equals(key, "path") || Int32.TryParse(key, out legacyIndex))
                            Add(libraries, Value(m));
                    }
            }
            foreach(string library in libraries) {
                string registered=RegisteredGame(library);
                if(registered!=null) return registered;
            }
            foreach (string library in libraries)
            {
                string game = FindLibrary(library);
                if (game != null) return game;
            }
            return null;
        }

        public static string Find()
        {
            using (Process live = RunningGame())
                if (live != null) return Path.GetDirectoryName(live.MainModule.FileName);
            return FromRoots(SteamRoots());
        }

        // Used for portable Steam installations with no registry or protocol registration.
        // Search each filesystem concurrently so an unavailable share cannot delay a match on another volume.
        public static string SearchDrives(IEnumerable<string> driveRoots, CancellationToken cancel)
        {
            string result = null;
            using (var done = CancellationTokenSource.CreateLinkedTokenSource(cancel))
            {
                var tasks = new List<Task>();
                foreach (string root in driveRoots)
                {
                    string volume = root;
                    tasks.Add(Task.Run(delegate {
                        var queue = new Queue<string>();
                        var mounts = new HashSet<string>(Paths);
                        var quick = new List<string>();
                        foreach (string relative in new[] { "", "Steam", "SteamLibrary", @"Games\Steam",
                            @"Program Files\Steam", @"Program Files (x86)\Steam" })
                            quick.Add(Path.Combine(volume, relative));
                        string fast = FromRoots(quick);
                        if (fast != null) {
                            foreach (string candidate in quick) if (File.Exists(Path.Combine(candidate,"steam.exe")))
                                Interlocked.CompareExchange(ref portableSteam,candidate,null);
                            Interlocked.CompareExchange(ref result,fast,null);
                            return;
                        }
                        queue.Enqueue(volume);
                        while (queue.Count != 0 && !done.IsCancellationRequested) {
                            string dir = queue.Dequeue();
                            try {
                                bool steam = File.Exists(Path.Combine(dir,"steam.exe"));
                                if (steam) Interlocked.CompareExchange(ref portableSteam,dir,null);
                                if (steam || File.Exists(Path.Combine(dir, @"steamapps\appmanifest_" + AppId + ".acf"))) {
                                    string game = FromRoots(new[] { dir });
                                    if (game != null) {
                                        Interlocked.CompareExchange(ref result, game, null);
                                        return;
                                    }
                                }
                                foreach (string sub in Directory.GetDirectories(dir)) {
                                    string n = Path.GetFileName(sub);
                                    if (Paths.Equals(n,"Windows") || Paths.Equals(n,"$Recycle.Bin") ||
                                        Paths.Equals(n,"System Volume Information") || Paths.Equals(n,".git") ||
                                        Paths.Equals(n,"steamapps") || Paths.Equals(n,"node_modules")) continue;
                                    if ((File.GetAttributes(sub) & FileAttributes.ReparsePoint) != 0) {
                                        var guid = new StringBuilder(64);
                                        if (!GetVolumeNameForVolumeMountPoint(sub+Path.DirectorySeparatorChar,guid,guid.Capacity) ||
                                            !mounts.Add(guid.ToString())) continue;
                                    }
                                    queue.Enqueue(sub);
                                }
                            } catch (IOException) { }
                              catch (UnauthorizedAccessException) { }
                              catch (SecurityException) { }
                        }
                    }));
                }
                while (Volatile.Read(ref result) == null && tasks.Exists(delegate(Task t) { return !t.IsCompleted; }))
                {
                    if (cancel.WaitHandle.WaitOne(60)) break;
                }
                done.Cancel();
                return Volatile.Read(ref result);
            }
        }

        public static string[] Drives()
        {
            var roots = new List<string>();
            foreach (DriveInfo d in DriveInfo.GetDrives()) roots.Add(d.RootDirectory.FullName);
            return roots.ToArray();
        }
    }
}
