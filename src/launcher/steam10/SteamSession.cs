using System;
using System.Diagnostics;
using System.IO;
using System.Text.RegularExpressions;
using System.Threading;

namespace Poe2Tpc
{
    internal enum Job { Check, Play, Restore }

    internal static class SteamSession
    {
        internal const string Build = "27353744";
        internal const string OriginalIndex = "c64db2d2c98d8fa6e4353eace74dce3afe68dbdeeb15bd34f46f28cbe70c8ec0";
        const string Game = "42a4b820cfee1edddbd9492c120773afd16da1b727a7d34d0e960dd7dd64dd1e";
        const string Stub = "8f3f62552a1fc3056fcf43276a82bc3553b2a19be03b551e3171c55cf64194e0";
        const string Gate = @"Local\Poe2Tpc.SceneryFiles";

        internal static string Home {
            get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Poe2Tpc", "Steam-1.0"); }
        }

        internal static string Find()
        {
            string root = SteamLibrary.FromRoots(SteamLibrary.SteamRoots());
            if (String.IsNullOrEmpty(root))
                throw new DirectoryNotFoundException("Steam could not locate Path of Exile 2. Open Steam and check the installation.");
            return root;
        }

        internal static void Verify(string path, string expected)
        {
            if (!File.Exists(path))
                throw new FileNotFoundException("Missing Steam file " + path);
            if (ReleaseFiles.HashFile(path) != expected)
                throw new InvalidDataException(Path.GetFileName(path) + " differs from Steam 1.0.0 build " + Build + ". No changes applied.");
        }

        internal static void VerifyManifest(string text)
        {
            if (!Regex.IsMatch(text, @"(?im)^\s*""appid""\s*""" + SteamLibrary.AppId + @"""\s*$") ||
                !Regex.IsMatch(text, @"(?im)^\s*""buildid""\s*""" + Build + @"""\s*$"))
                throw new InvalidDataException("This launcher requires Path of Exile 2 Steam 1.0.0 build " + Build + ".");
            if (!Regex.IsMatch(text, @"(?im)^\s*""StateFlags""\s*""4""\s*$"))
                throw new IOException("Steam is busy with this game. Finish updates and close the game before trying again.");
        }

        internal static void VerifyGameFile(string root)
        {
            Verify(Path.Combine(root, "PathOfExileSteam.exe"), Game);
        }

        internal static void VerifyClient(string root)
        {
            string apps = Path.GetFullPath(Path.Combine(root, "..", ".."));
            VerifyManifest(File.ReadAllText(Path.Combine(apps, "appmanifest_" + SteamLibrary.AppId + ".acf")));
            Verify(Path.Combine(root, "PathOfExile_x64Steam.exe"), Stub);
            VerifyGameFile(root);
        }

        internal static string IndexPath(string root) { return Path.Combine(root, "Bundles2", "_.index.bin"); }

        static bool Running(string name)
        {
            Process[] processes = Process.GetProcessesByName(name);
            foreach (var process in processes) process.Dispose();
            return processes.Length > 0;
        }

        // Lifecycle tracking only needs the names of the two Steam processes.
        static int GameState()
        {
            if (Running("PathOfExileSteam")) return 2;
            return Running("PathOfExile_x64Steam") ? 1 : 0;
        }

        static void RequireClosed()
        {
            if (GameState() != 0) throw new IOException("Close Path of Exile 2 before changing the camera or restoring files.");
        }

        static void StartSteam()
        {
            foreach (string directory in SteamLibrary.SteamRoots()) {
                string steam = Path.Combine(directory, "steam.exe");
                if (File.Exists(steam)) {
                    using (var client = Process.Start(new ProcessStartInfo(steam, "-applaunch " + SteamLibrary.AppId) { UseShellExecute = true })) { }
                    return;
                }
            }
            using (var client = Process.Start(new ProcessStartInfo("steam://rungameid/" + SteamLibrary.AppId) { UseShellExecute = true })) { }
        }

        // Allow the Steam bootstrapper to start the game and a short gap for a renderer restart.
        internal static bool Watch(Func<int> state, Action pause, Action<string> progress, CancellationToken cancel)
        {
            int quiet = 0, startup = 0;
            bool seen = false;
            for (;;) {
                int current = state();
                if (current == 2 && !seen) {
                    seen = true;
                    progress("Game process detected. Keep this window open for automatic restoration on exit.");
                }
                if (current == 0) {
                    if (seen && ++quiet >= 10) return true;
                    if (!seen && (cancel.IsCancellationRequested || startup >= 300)) return false;
                } else quiet = 0;
                pause();
                if (!seen) startup++;
            }
        }

        internal static string Preview(string root, string release, ViewSettings options, string temp)
        {
            string folder = Path.Combine(temp, "Poe2Tpc-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(folder);
            string index = Path.Combine(folder, "preview.index"), bundle = Path.Combine(folder, "preview.bundle");
            try {
                string report = AreaSkyFiles.Generate(root, release, options.Props, options.Terrain, options.Fog,
                    index, bundle, options.Arguments());
                if (new FileInfo(index).Length < 60 || new FileInfo(bundle).Length < 60)
                    throw new InvalidDataException("The generated asset files are incomplete.");
                return report;
            } finally {
                File.Delete(index);
                File.Delete(bundle);
                Directory.Delete(folder);
            }
        }

        static void Recover(string root)
        {
            RequireClosed();
            if (!AreaSkyFiles.HasSession(root)) return;
            string record = Path.Combine(root, "Bundles2", "poe2tpc-skies.session");
            string[] hashes = File.ReadAllLines(record);
            if (hashes.Length != 3 || hashes[0] != OriginalIndex)
                throw new IOException("The recovery record belongs to a different build. Keep the backup and use its matching launcher.");
            AreaSkyFiles.Restore(root);
            Verify(IndexPath(root), OriginalIndex);
        }

        // The same mutex is used by the previous launcher. Hold it throughout play,
        // including the gap between Steam's bootstrapper and the main game process.
        internal static string Run(Job job, ViewSettings options, Action<string> progress, CancellationToken cancel,
            LiveControls live = null)
        {
            using (var gate = new Mutex(false, Gate)) {
                try {
                    if (!gate.WaitOne(0)) throw new IOException("Another camera session is already active.");
                } catch (AbandonedMutexException) { }
                try { return RunSession(job, options, progress, cancel, live); }
                finally { gate.ReleaseMutex(); }
            }
        }

        static string RunSession(Job job, ViewSettings options, Action<string> progress, CancellationToken cancel,
            LiveControls live)
        {
            string root = Find();
            string home = Home;
            Directory.CreateDirectory(home);
            string log = Path.Combine(home, "launcher.log");
            File.AppendAllText(log, DateTime.Now.ToString("s") + " " + job + " " + root + Environment.NewLine);
            RequireClosed();
            if (job == Job.Restore) {
                if (!AreaSkyFiles.HasSession(root)) return "No active camera session was found.";
                Recover(root);
                return "Original Steam asset index restored and verified.";
            }
            options.Validate();
            if (AreaSkyFiles.HasSession(root))
                throw new IOException("An earlier session needs recovery. Choose Restore files before trying again.");
            progress("Checking the Steam manifest, client files and original asset index...");
            VerifyClient(root);
            Verify(IndexPath(root), OriginalIndex);
            string release = ReleaseFiles.Prepare(home, cancel);
            cancel.ThrowIfCancellationRequested();
            if (job == Job.Check) {
                progress("Building a temporary copy of the selected camera and scenery...");
                string report = Preview(root, release, options, Path.GetTempPath());
                Verify(IndexPath(root), OriginalIndex);
                File.AppendAllText(log, report + Environment.NewLine);
                return report;
            }
            progress("Preparing the camera and making a verified backup of the Steam asset index...");
            string status;
            if (!AreaSkyFiles.Apply(root, release, options.Props, options.Terrain, options.Fog, log,
                out status, options.Arguments(), delegate {
                    cancel.ThrowIfCancellationRequested();
                    VerifyClient(root);
                    Verify(IndexPath(root), OriginalIndex);
                    RequireClosed();
                })) throw new IOException(status);
            try {
                cancel.ThrowIfCancellationRequested();
                progress("Waiting for Steam. Allow up to 150 seconds for the game to start.");
                RequireClosed();
                using (var orbit = options.Camera && options.Orbit ? new OrbitController(root,log,options,progress,live) : null) {
                    StartSteam();
                    bool observed = Watch(GameState, delegate { Thread.Sleep(500); }, progress, cancel);
                    if (!observed) {
                        cancel.ThrowIfCancellationRequested();
                        throw new TimeoutException("Steam did not start the game in time. The camera session has ended.");
                    }
                }
            } finally {
                progress("Restoring the original Steam files...");
                Recover(root);
                File.AppendAllText(log, "Original Steam index restored and verified." + Environment.NewLine);
            }
            return "Game closed. The original Steam asset index was restored and verified.";
        }
    }
}
