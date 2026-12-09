using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text.RegularExpressions;
using System.Threading;

namespace Poe2Tpc
{
    internal static class SceneryFiles
    {
        static readonly string[] Hashes = {
            "3b47672123a0de80578f3c1264d884790422eb60576858b5915def46d6b41ae5",
            "2a3186c89e58e63310bf78d09e9d8f371e3beb567c58e8e31b6e348def633884",
            "382f2bdd0cb0640a2c54472d843a95c3278da294a536321b9cdf4629534d65bb",
            "8715b9d79231717a94fe34f3916d7ab5fcb5c500c8f5d01ceee203ba74861ecd",
            "d18f096e49ad9b6477d58bcba2bd92806395e5a6a8f8310cf808b4c216b93e43",
            "dffe7bc33c65a4a7a1b5e630f8383aa89a26b1c914b6daab9314fc9142e2dd61"
        };
        static string Bundle(string root) { return Path.Combine(root,"Bundles2","Tiny.V9.1.bundle.bin"); }
        static string Backup(string file) { return file+".poe2tpc-original"; }
        static string Quoted(string value) { return "\""+value+"\""; }

        internal static int Preference(string config)
        {
            Match level=Regex.Match(File.ReadAllText(config),@"(?mi)^\s*decoration_level\s*=\s*([0-5])(?:\.0+)?\s*$");
            return level.Success ? int.Parse(level.Groups[1].Value,CultureInfo.InvariantCulture) : 5;
        }

        internal static int TerrainPreference(string config)
        {
            Match field=Regex.Match(File.ReadAllText(config),@"(?mi)^\s*terrain_distance\s*=\s*([0-9]+)(?:\.0+)?\s*$");
            int value;
            return field.Success && int.TryParse(field.Groups[1].Value,out value) && value>=0 && value<=TerrainFiles.MaximumDistance
                ? value : TerrainFiles.DefaultDistance;
        }

        static void LogScenery(string message)
        {
            try {
                string home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Poe2Tpc","logs");
                Directory.CreateDirectory(home);
                File.AppendAllText(Path.Combine(home,"scenery.log"),DateTime.Now.ToString("s")+" "+message+Environment.NewLine);
            } catch(IOException) { } catch(UnauthorizedAccessException) { }
        }

        internal static bool HasBackup(string root) { return File.Exists(Backup(Bundle(root))) || TerrainFiles.HasSession(root) || AreaSkyFiles.HasSession(root); }
        static bool OwnDecoration(string relative,string hash) {
            return relative.Equals("Tiny.V9.1.bundle.bin",StringComparison.OrdinalIgnoreCase) && Array.IndexOf(Hashes,hash)>0;
        }
        static void RestoreAll(string root)
        {
            AreaSkyFiles.Restore(root);
            TerrainFiles.Restore(root);
            string file=Bundle(root), marker=Backup(file)+".lease";
            RestoreFile(file);
            if(File.Exists(marker)) File.Delete(marker);
        }

        static void RestoreFile(string file)
        {
            string backup=Backup(file);
            if(!File.Exists(backup)) return;
            if(ReleaseFiles.HashFile(backup)!=Hashes[0]) throw new IOException("The original scenery backup has changed.");
            string current=ReleaseFiles.HashFile(file);
            if(current==Hashes[0]) { File.Delete(backup); if(File.Exists(backup+".lease")) File.Delete(backup+".lease"); return; }
            if(Array.IndexOf(Hashes,current)<1) throw new IOException("The Steam scenery file changed. The original backup was kept alongside it.");
            File.Replace(backup,file,null);
            if(File.Exists(backup+".lease")) File.Delete(backup+".lease");
        }

        internal static void Restore(string root,string lease=null)
        {
            using(var gate=new Mutex(false,@"Local\Poe2Tpc.SceneryFiles")) {
                try { gate.WaitOne(); } catch(AbandonedMutexException) { }
                try {
                    string file=Bundle(root), marker=Backup(file)+".lease";
                    if(lease==null || (File.Exists(marker) && File.ReadAllText(marker)==lease)) RestoreAll(root);
                } finally { gate.ReleaseMutex(); }
            }
        }

        static bool ApplyDecorations(string file,string release,int level)
        {
            if(level==0 || !File.Exists(file) || ReleaseFiles.HashFile(file)!=Hashes[0]) return false;
            string temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
            try {
                var start=new ProcessStartInfo(Path.Combine(release,"bin","poe2-scenery.exe"),
                    Quoted(file)+" "+Quoted(temp)+" "+level.ToString(CultureInfo.InvariantCulture)) {
                    UseShellExecute=false,CreateNoWindow=true
                };
                using(var child=Process.Start(start)) {
                    child.WaitForExit();
                    if(child.ExitCode!=0 || ReleaseFiles.HashFile(temp)!=Hashes[level]) throw new InvalidDataException("Scenery verification failed.");
                }
                File.Replace(temp,file,Backup(file));
                return true;
            } finally { if(File.Exists(temp)) File.Delete(temp); }
        }

        internal static bool Prepare(string root,string release,int level,int distance)
        {
            using(var gate=new Mutex(false,@"Local\Poe2Tpc.SceneryFiles")) {
                try { gate.WaitOne(); } catch(AbandonedMutexException) { }
                try {
                    RestoreAll(root);
                    string file=Bundle(root), marker=Backup(file)+".lease";
                    File.WriteAllText(marker,Guid.NewGuid().ToString("N"));
                    // A sky failure (for example no panorama pack beside this exe) must not
                    // cancel the decoration and terrain steps: view distance is independent
                    // of skies, and the launcher degrades to the original sky on its own.
                    bool skies;
                    try { skies=AreaSkyFiles.Apply(root,release); }
                    catch(Exception error) { skies=false; LogScenery("Area skies: "+error.Message); }
                    try {
                        bool decorative=ApplyDecorations(file,release,level);
                        int terrain=TerrainFiles.Apply(root,release,distance,OwnDecoration);
                        if(skies || decorative || terrain>0) return true;
                        File.Delete(marker);
                        return false;
                    } catch { RestoreAll(root); throw; }
                } finally { gate.ReleaseMutex(); }
            }
        }

        internal static void Watch(string root,Process game)
        {
            string self=System.Reflection.Assembly.GetExecutingAssembly().Location;
            var info=new ProcessStartInfo(self,"--restore-scenery "+Quoted(root)+" "+game.Id+" "+
                game.StartTime.ToUniversalTime().Ticks.ToString(CultureInfo.InvariantCulture)+" "+File.ReadAllText(Backup(Bundle(root))+".lease")) {
                UseShellExecute=false,CreateNoWindow=true,WindowStyle=ProcessWindowStyle.Hidden
            };
            using(Process watcher=Process.Start(info)) { }
        }

        internal static void WaitAndRestore(string[] args)
        {
            int id; long ticks;
            if(args.Length!=5 || !int.TryParse(args[2],out id) || !long.TryParse(args[3],out ticks)) return;
            try {
                try { using(var game=Process.GetProcessById(id)) {
                    if(game.ProcessName=="PathOfExileSteam" && game.StartTime.ToUniversalTime().Ticks==ticks) game.WaitForExit();
                } } catch(ArgumentException) { }
                // A player can immediately relaunch through Steam while the old process exits.
                for(;;) {
                    using(var next=SteamLibrary.RunningGame()) { if(next==null) break; next.WaitForExit(); }
                }
                Restore(args[1],args[4]);
            } catch(Exception error) {
                string home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Poe2Tpc","logs");
                Directory.CreateDirectory(home);
                File.AppendAllText(Path.Combine(home,"scenery.log"),DateTime.Now.ToString("s")+" "+error.Message+Environment.NewLine);
            }
        }
    }
}
