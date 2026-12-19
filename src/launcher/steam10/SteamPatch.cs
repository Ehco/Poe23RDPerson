using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text.RegularExpressions;

namespace Poe2Tpc
{
    // The installed build is the top-level AppState.buildid, never a depot
    // field or a pending TargetBuildID. Do not interpret a partial ACF file.
    internal static class SteamManifest
    {
        static readonly Regex Token = new Regex(
            @"\G(?:\s+|//[^\r\n]*|(?<brace>[{}])|""(?<text>(?:[^""\\\r\n]|\\[^\r\n])*)"")",
            RegexOptions.CultureInvariant, TimeSpan.FromSeconds(1));

        static InvalidDataException Invalid()
        {
            return new InvalidDataException("Steam's installed game information is missing or inconsistent. Finish the update in Steam and try again.");
        }

        internal static uint Read(string text, string directory)
        {
            if (String.IsNullOrEmpty(text) || text.Length > 1048576) throw Invalid();
            var fields = new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
            int depth = 0, offset = 0;
            string key = null;
            bool complete = false;
            while (offset < text.Length) {
                Match m = Token.Match(text, offset);
                if (!m.Success) throw Invalid();
                offset += m.Length;
                if (m.Groups["brace"].Success) {
                    if (m.Value == "{") {
                        if (complete || key == null || (depth == 0 && key != "AppState") || depth >= 16) throw Invalid();
                        if (depth == 1 && !AddField(fields, key, null)) throw Invalid();
                        ++depth;
                        key = null;
                    } else {
                        if (key != null || depth == 0) throw Invalid();
                        if (--depth == 0) complete = true;
                    }
                } else if (m.Groups["text"].Success) {
                    if (complete) throw Invalid();
                    string word = m.Groups["text"].Value;
                    if (key == null) key = word;
                    else {
                        if (depth == 0 || (depth == 1 && !AddField(fields, key, word))) throw Invalid();
                        key = null;
                    }
                }
            }
            string id, value, state, target, folder;
            uint number;
            if (!complete || !fields.TryGetValue("appid", out id) || id != SteamLibrary.AppId ||
                !fields.TryGetValue("buildid", out value) || !ValidBuild(value, out number) ||
                !fields.TryGetValue("installdir", out folder) || String.IsNullOrWhiteSpace(folder) ||
                !String.Equals(folder, directory, StringComparison.OrdinalIgnoreCase)) throw Invalid();
            if (!fields.TryGetValue("StateFlags", out state) || state != "4" ||
                !Finished(fields, "BytesToDownload", "BytesDownloaded") ||
                !Finished(fields, "BytesToStage", "BytesStaged") ||
                (fields.TryGetValue("TargetBuildID", out target) && target != "0" && target != value))
                throw new IOException("Steam has a pending update or the game is busy. Finish the update and close the game first.");
            return number;
        }

        static bool Finished(Dictionary<string,string> fields, string totalKey, string completeKey)
        {
            string total, complete;
            bool hasTotal = fields.TryGetValue(totalKey, out total);
            bool hasComplete = fields.TryGetValue(completeKey, out complete);
            if (!hasTotal && !hasComplete) return true;
            ulong expected, done;
            return UInt64.TryParse(total, NumberStyles.None, CultureInfo.InvariantCulture, out expected) &&
                   UInt64.TryParse(complete, NumberStyles.None, CultureInfo.InvariantCulture, out done) && expected == done;
        }

        static bool AddField(Dictionary<string,string> fields, string key, string value)
        {
            if (fields.ContainsKey(key)) return false;
            fields.Add(key, value);
            return true;
        }

        internal static bool ValidBuild(string value, out uint number)
        {
            return UInt32.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out number)
                && number >= SteamPatch.OriginalBuild && value[0] != '0';
        }

        internal static uint Installed(string root)
        {
            string apps = Path.GetFullPath(Path.Combine(root, "..", ".."));
            string file = Path.Combine(apps, "appmanifest_" + SteamLibrary.AppId + ".acf");
            if (!File.Exists(file) || new FileInfo(file).Length > 1048576) throw Invalid();
            return Read(File.ReadAllText(file), new DirectoryInfo(root).Name);
        }
    }

    // Immutable for one check or play session. Never cache a compatible result
    // across updates and never learn an executable hash from user preferences.
    internal sealed class SteamPatch
    {
        internal const uint OriginalBuild = 27353744;
        internal const uint CurrentBuild = 27491293;
        internal const string OriginalIndex = "c64db2d2c98d8fa6e4353eace74dce3afe68dbdeeb15bd34f46f28cbe70c8ec0";
        const string OriginalGame = "42a4b820cfee1edddbd9492c120773afd16da1b727a7d34d0e960dd7dd64dd1e";
        const string OriginalStub = "8f3f62552a1fc3056fcf43276a82bc3553b2a19be03b551e3171c55cf64194e0";
        // Pinned Steam 1.0.0c release: verified file hashes and camera owner.
        const string CurrentGame = "e2631a38d0f60bf6b09a65322fe89832e179e72bc1446be235a2bed27292cb8e";
        const string CurrentStub = "45e1c5eb8ce560f0d70be7bb9d65e094464088f681405e3c9128c9c46a68cdbd";
        internal const string CurrentIndex = "7f9e74da96d6ca37e0fcab6d83533922e81158fb7f089a9d62bd285bdbcc1703";
        const int CurrentCamera = 0x4c1e380;
        const string Game = "PathOfExileSteam.exe", Stub = "PathOfExile_x64Steam.exe";

        internal readonly uint Build;
        internal readonly string Version, IndexHash;
        internal readonly int CameraRva;
        readonly string gameHash, stubHash;

        internal string Label {
            get { return "Steam " + Version + " (build " + Build.ToString(CultureInfo.InvariantCulture) + ")"; }
        }

        SteamPatch(uint build, string version, string game, string stub, string index, int camera)
        {
            Build = build;
            Version = version;
            gameHash = game;
            stubHash = stub;
            IndexHash = index;
            CameraRva = camera;
        }

        internal static SteamPatch Detect(string root)
        {
            uint build = SteamManifest.Installed(root);
            string game = Path.Combine(root, Game), stub = Path.Combine(root, Stub);
            // Hold both files against replacement during signature and layout checks.
            using (var main = File.OpenRead(game))
            using (var boot = File.OpenRead(stub)) {
                string gameHash = ReleaseFiles.Hash(main), stubHash = ReleaseFiles.Hash(boot);
                string index = ReleaseFiles.HashFile(SteamSession.IndexPath(root));
                if (build == OriginalBuild) {
                    if (gameHash != OriginalGame || stubHash != OriginalStub || index != OriginalIndex)
                        throw new InvalidDataException("The original Steam 27353744 files differ from the verified release. Check the installed files.");
                    return new SteamPatch(build, "1.0.0", gameHash, stubHash, index, 0x4c13080);
                }
                if (build != CurrentBuild)
                    throw new InvalidDataException("Steam build " + build.ToString(CultureInfo.InvariantCulture) +
                        " is not a pinned, verified release (27353744 or 27491293). A reviewed launcher update is required.");
                if (gameHash != CurrentGame || stubHash != CurrentStub || index != CurrentIndex)
                    throw new InvalidDataException("The pinned Steam 1.0.0c build 27491293 files differ from the verified release. Check the installed files.");
                ClientLayout.VerifyPublisher(stub);
                ClientLayout.VerifyPublisher(game);
                ClientLayout.VerifyBootstrapper(boot);
                if (SteamManifest.Installed(root) != build) throw Changed();
                return new SteamPatch(build, "1.0.0c", gameHash, stubHash, index, CurrentCamera);
            }
        }

        static IOException Changed()
        {
            return new IOException("Steam changed the installation during preparation. Finish updates and run Check files again.");
        }

        internal static void Verify(string path, string expected)
        {
            if (!File.Exists(path) || ReleaseFiles.HashFile(path) != expected) throw Changed();
        }

        internal void VerifyGame(string root)
        {
            Verify(Path.Combine(root, Game), gameHash);
        }

        internal void VerifyPrograms(string root)
        {
            if (SteamManifest.Installed(root) != Build) throw Changed();
            VerifyGame(root);
            Verify(Path.Combine(root, Stub), stubHash);
            if (SteamManifest.Installed(root) != Build) throw Changed();
        }

        internal void VerifyUnchanged(string root)
        {
            Verify(SteamSession.IndexPath(root), IndexHash);
            VerifyPrograms(root);
        }
    }
}
