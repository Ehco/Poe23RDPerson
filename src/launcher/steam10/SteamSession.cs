using System;
using System.Diagnostics;
using System.IO;
using System.Threading;

namespace Poe2Tpc
{
    internal enum Job { Check, Play, Restore }

    internal static class SteamSession
    {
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

        // The launcher owns the whole cycle: close a running client, patch it,
        // then relaunch. Graceful close first; kill only if the window ignores it.
        static void CloseRunning(Action<string> progress)
        {
            if (GameState() == 0) return;
            progress("Closing the running Path of Exile 2 before patching...");
            foreach (var process in Process.GetProcessesByName("PathOfExileSteam")) {
                try { process.CloseMainWindow(); } catch (InvalidOperationException) { }
                process.Dispose();
            }
            for (int i = 0; i < 30 && GameState() != 0; ++i) Thread.Sleep(500);
            if (GameState() == 0) return;
            foreach (var process in Process.GetProcessesByName("PathOfExileSteam")) {
                try { process.Kill(); } catch (InvalidOperationException) { }
                process.Dispose();
            }
            for (int i = 0; i < 10 && GameState() != 0; ++i) Thread.Sleep(500);
            if (GameState() != 0) throw new IOException("Path of Exile 2 did not close. Close it and run the launcher again.");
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

        static void Recover(string root)
        {
            RequireClosed();
            AreaSkyFiles.Restore(root);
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
            if (job == Job.Play) CloseRunning(progress); else RequireClosed();
            if (job == Job.Restore) {
                if (!AreaSkyFiles.HasSession(root)) return "No active camera session was found.";
                Recover(root);
                return "Pre-session asset index restored and verified.";
            }
            options.Validate();
            AreaSkyFiles.RequireClean(root);
            progress("Checking the installed Steam build, both programs and the camera layout...");
            SteamPatch patch = SteamPatch.Detect(root);
            string detected = patch.Label + " - " + (patch.Build == SteamPatch.OriginalBuild ? "original release" : "pinned release");
            File.AppendAllText(log, detected + Environment.NewLine);
            progress(detected + "\r\nChecking the selected camera and scenery files...");
            string release = ReleaseFiles.Prepare(home, cancel);
            cancel.ThrowIfCancellationRequested();
            if (job == Job.Check) {
                string report;
                using (var scene = AreaSkyFiles.Prepare(root, release, options.Props, options.Terrain, options.Fog,
                    options.Arguments())) report = scene.Report;
                patch.VerifyUnchanged(root);
                AreaSkyFiles.RequireClean(root);
                RequireClosed();
                File.AppendAllText(log, report + Environment.NewLine);
                return detected + Environment.NewLine + report;
            }
            AreaSkyFiles.Apply(root, release, options.Props, options.Terrain, options.Fog, log,
                options.Arguments(), patch.Build, patch.IndexHash, delegate {
                    cancel.ThrowIfCancellationRequested();
                    patch.VerifyUnchanged(root);
                    RequireClosed();
                    progress(detected + "\r\nInstalling the verified camera for this session...");
                });
            try {
                cancel.ThrowIfCancellationRequested();
                progress(detected + "\r\nWaiting for Steam. Allow up to 150 seconds for the game to start.");
                RequireClosed();
                patch.VerifyPrograms(root);
                using (var orbit = options.Camera && options.Orbit ? new OrbitController(root,log,options,progress,live,patch) : null) {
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
                File.AppendAllText(log, "Pre-session index restored and verified." + Environment.NewLine);
            }
            return "Game closed. The pre-session asset index was restored and verified.";
        }
    }
}
