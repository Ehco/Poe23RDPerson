using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

namespace Poe2Tpc
{
    internal sealed class LaunchCamera
    {
        readonly string home = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Poe2Tpc");
        readonly Action<string> status;
        readonly Func<bool> confirmRestart;
        readonly CancellationToken cancel;
        internal volatile bool PlayerConfirmedWorld;
        int sessionPid;
        long sessionTicks;
        internal bool GameSessionEnded()
        {
            if(sessionPid==0)return false;
            try {using(var p=Process.GetProcessById(sessionPid)) return p.HasExited || p.StartTime.ToUniversalTime().Ticks!=sessionTicks;}
            catch(ArgumentException){return true;} catch(InvalidOperationException){return true;}
        }
        static readonly string[] GameNames = { "PathOfExile_x64Steam.exe", "PathOfExileSteam.exe" };

        internal LaunchCamera(Action<string> status, Func<bool> confirmRestart, CancellationToken cancel)
        {
            this.status=status; this.confirmRestart=confirmRestart; this.cancel=cancel;
        }

        [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls,string title);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
        [DllImport("user32.dll")] static extern bool PostMessage(IntPtr hwnd,uint message,IntPtr w,IntPtr l);

        static void CloseForSettings(Process p)
        {
            var window=FindWindow("POEWindowClass",null); uint owner;
            GetWindowThreadProcessId(window,out owner);
            if ((window==IntPtr.Zero || owner!=p.Id || !PostMessage(window,0x10,IntPtr.Zero,IntPtr.Zero)) && !p.CloseMainWindow())
                throw new InvalidOperationException("Close Path of Exile 2 normally, then open the camera again.");
            if (!p.WaitForExit(45000))
                throw new InvalidOperationException("The game is still running. Finish quitting, then open the camera again.");
        }

        static void StartGame(string gameRoot)
        {
            foreach (string location in SteamLibrary.SteamRoots()) {
                string steam=Path.Combine(location,"steam.exe");
                if (File.Exists(steam)) {
                    Process.Start(new ProcessStartInfo(steam,"-applaunch "+SteamLibrary.AppId) { UseShellExecute=true });
                    return;
                }
            }
            try { Process.Start(new ProcessStartInfo("steam://rungameid/"+SteamLibrary.AppId) { UseShellExecute=true }); }
            catch (Win32Exception) {
                string game = Path.Combine(gameRoot,"PathOfExileSteam.exe");
                if (!File.Exists(game)) game=Path.Combine(gameRoot,GameNames[0]);
                Process.Start(new ProcessStartInfo(game) { UseShellExecute=true, WorkingDirectory=gameRoot });
            }
        }

        static bool CameraAlreadyLoaded(Process game)
        {
            foreach (ProcessModule module in game.Modules) {
                string name=module.ModuleName;
                if (name.Equals("poe2tpc_runtime.dll",StringComparison.OrdinalIgnoreCase) ||
                    Regex.IsMatch(name,@"^poe2tpc_runtime_v\d+[a-z]?\.dll$",RegexOptions.IgnoreCase)) return true;
            }
            return false;
        }

        static void CheckSupportedGame(string release,string root)
        {
            string manifest = File.ReadAllText(Path.Combine(release,"bin","supported-builds.json"));
            for (int i=0;i<GameNames.Length;++i) {
                string path=Path.Combine(root,GameNames[i]);
                if (i==1 && !File.Exists(path)) continue;
                string key = i==0 ? "exe_sha256" : "launcher_sha256";
                Match pin=Regex.Match(manifest,"\""+key+"\"\\s*:\\s*\"([0-9a-fA-F]{64})\"");
                if (!pin.Success || !File.Exists(path) ||
                    !ReleaseFiles.HashFile(path).Equals(pin.Groups[1].Value,StringComparison.OrdinalIgnoreCase))
                    throw new InvalidOperationException("This camera supports the Steam 0.5.5h client. This installation needs a matching camera release.");
            }
        }

        static string Quote(string path)
        {
            // These are file paths or an internal switch. Windows filenames cannot contain a quotation mark.
            return "\""+path.TrimEnd('\\')+"\"";
        }

        int RunBundled(string release,string[] args,string log,out string message)
        {
            string runtime=Path.Combine(release,"dotnet");
            var cmd=new StringBuilder(Quote(Path.Combine(release,"bin","Poe2Tpc.Injector.dll")));
            foreach (string a in args) cmd.Append(' ').Append(Quote(a));
            var start=new ProcessStartInfo(Path.Combine(runtime,"dotnet.exe"),cmd.ToString()) {
                WorkingDirectory=Path.Combine(release,"bin"),UseShellExecute=false,
                CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true
            };
            start.EnvironmentVariables["DOTNET_ROOT"]=runtime;
            start.EnvironmentVariables["DOTNET_MULTILEVEL_LOOKUP"]="0";
            using (var process=Process.Start(start)) {
                var output=process.StandardOutput.ReadToEndAsync();
                var errors=process.StandardError.ReadToEndAsync();
                process.WaitForExit();
                message=(output.Result+"\n"+errors.Result).Trim();
                File.AppendAllText(log,message+Environment.NewLine);
                return process.ExitCode;
            }
        }

        sealed class WorldLog
        {
            readonly string file, pid;
            readonly DateTime started;
            long offset = -1; string partial="";
            internal WorldLog(string root,Process game) {
                file=Path.Combine(root,"logs","Client.txt");
                pid="Client "+game.Id.ToString(CultureInfo.InvariantCulture)+"]";
                started=game.StartTime.AddSeconds(-2);
            }
            bool Entered(string line) {
                if (line.Length<20 || line.IndexOf(pid,StringComparison.Ordinal)<0 ||
                    line.IndexOf("Generating level ",StringComparison.Ordinal)<0) return false;
                DateTime time;
                if (!DateTime.TryParseExact(line.Substring(0,19),"yyyy/MM/dd HH:mm:ss",CultureInfo.InvariantCulture,
                    DateTimeStyles.None,out time) || time<started) return false;
                return Regex.IsMatch(line,@"Generating level [1-9][0-9]* area ""(?!.*(?:Login|CharacterSelect))");
            }
            internal bool Ready() {
                try {
                    using(var stream=new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)) {
                        if(offset<0 || stream.Length<offset) { offset=Math.Max(0,stream.Length-2*1024*1024); partial=""; }
                        stream.Position=offset;
                        using(var r=new StreamReader(stream,Encoding.UTF8,true,4096,true)){
                            string body=partial+r.ReadToEnd();
                            offset=stream.Position;
                            string[] lines=body.Split('\n');
                            for(int i=0;i<lines.Length-1;++i) if(Entered(lines[i])) return true;
                            partial=lines[lines.Length-1];
                        }
                    }
                } catch(IOException) { } catch(UnauthorizedAccessException) { }
                return false;
            }
        }

        internal string Run()
        {
            status("Preparing your camera files…");
            string release=ReleaseFiles.Prepare(home,cancel);
            string profile=Path.Combine(home,"settings"), logs=Path.Combine(home,"logs");
            Directory.CreateDirectory(profile); Directory.CreateDirectory(logs);
            string report=Path.Combine(logs,"launcher.log");
            File.WriteAllText(report,"Poe2Tpc • "+DateTime.Now.ToString("s")+Environment.NewLine);
            string defaults=Path.Combine(release,"config","runtime.defaults.ini"), settings=Path.Combine(profile,"runtime.ini");
            if(!File.Exists(settings)) File.Copy(defaults,settings);
            string dll=Path.Combine(release,"bin","poe2tpc_runtime.dll"), message;
            if(RunBundled(release,new[]{"--check-config",dll,settings},report,out message)!=0) {
                File.Copy(settings,settings+"."+Guid.NewGuid().ToString("N").Substring(0,8)+".bak");
                File.Copy(defaults,settings,true);
                if(RunBundled(release,new[]{"--check-config",dll,settings},report,out message)!=0)
                    throw new InvalidDataException("The camera defaults could not be validated. Download the release again.");
            }
            status("Looking for the Steam edition of Path of Exile 2…");
            string root=SteamLibrary.Find();
            if(root==null) {
                status("Checking drives for a Steam library…");
                using(var limit=CancellationTokenSource.CreateLinkedTokenSource(cancel)) {
                    limit.CancelAfter(TimeSpan.FromMinutes(3));
                    root=SteamLibrary.SearchDrives(SteamLibrary.Drives(),limit.Token);
                }
            }
            cancel.ThrowIfCancellationRequested();
            if(root==null) throw new InvalidOperationException("Steam's installed copy of Path of Exile 2 could not be found. Opening the installed game in Steam also identifies its library.");
            CheckSupportedGame(release,root);
            Process running=SteamLibrary.RunningGame();
            bool stagedScenery=false, watcherStarted=false;
            int sceneryLevel=SceneryFiles.Preference(settings), terrainDistance=SceneryFiles.TerrainPreference(settings);
            bool fog=SceneryFiles.FogPreference(settings);
            string stagedRoot=root;
            string sceneryInfo="";
            try {
                bool skiesInGame=running!=null && AreaSkyFiles.Active(root,release,sceneryLevel,terrainDistance,fog);
                string ini=CameraPreferences.PathOnThisComputer;
                if(running!=null && (!skiesInGame || CameraPreferences.RequiresChange(ini))) {
                    if(!confirmRestart()) return "The game is still open. Run the camera after you next quit to finish setup.";
                    CloseForSettings(running); running.Dispose(); running=null;
                }
                if(running==null) {
                    cancel.ThrowIfCancellationRequested();
                    CameraPreferences.Apply(ini);
                    try {
                        status("Preparing area skies and map view distances…");
                        stagedRoot=root;
                        stagedScenery=SceneryFiles.Prepare(root,release,sceneryLevel,terrainDistance,fog,report,out sceneryInfo);
                        sceneryInfo=" "+sceneryInfo;
                    } catch(Exception e) {
                        File.AppendAllText(report,"Scenery: "+e.Message+Environment.NewLine);
                        sceneryInfo=" Original scenery. "+e.Message;
                    }
                    status("Starting Path of Exile 2 through Steam…");
                    StartGame(root);
                    var wait=Stopwatch.StartNew();
                    while((running=SteamLibrary.RunningGame())==null) {
                        if(wait.Elapsed.TotalMinutes>5) throw new InvalidOperationException("Steam has not opened the game yet. Finish any Steam update or sign-in, then open the camera again.");
                        if(cancel.WaitHandle.WaitOne(350)) cancel.ThrowIfCancellationRequested();
                    }
                    string actual=Path.GetDirectoryName(running.MainModule.FileName);
                    if(!string.Equals(Path.GetFullPath(root),Path.GetFullPath(actual),StringComparison.OrdinalIgnoreCase)) {
                        File.AppendAllText(report,"Steam launched a different install: "+actual+Environment.NewLine);
                        if(stagedScenery){SceneryFiles.Restore(stagedRoot);stagedScenery=false;}
                        CheckSupportedGame(release,actual);
                        if(!confirmRestart()) return "Steam opened a different copy. Quit and open the camera again to finish scenery setup.";
                        CloseForSettings(running);running.Dispose();running=null;root=actual;stagedRoot=actual;
                        stagedScenery=SceneryFiles.Prepare(root,release,sceneryLevel,terrainDistance,fog,report,out sceneryInfo);
                        sceneryInfo=" "+sceneryInfo;
                        StartGame(root);wait.Restart();
                        while((running=SteamLibrary.RunningGame())==null){
                            if(wait.Elapsed.TotalMinutes>5) throw new InvalidOperationException("Steam did not reopen Path of Exile 2.");
                            if(cancel.WaitHandle.WaitOne(350)) cancel.ThrowIfCancellationRequested();
                        }
                        if(!string.Equals(root,Path.GetDirectoryName(running.MainModule.FileName),StringComparison.OrdinalIgnoreCase))
                            throw new IOException("Steam switched game libraries again. See the launcher log.");
                    }
                    root=actual;
                    CheckSupportedGame(release,root);
                }
                sessionPid=running.Id; sessionTicks=running.StartTime.ToUniversalTime().Ticks;
                status("In the game, choose Log In, then Play. The camera starts when your character enters the world.");
                if(stagedScenery) { SceneryFiles.Watch(root,running); watcherStarted=true; }
                var world=new WorldLog(root,running);
                while(!world.Ready() && !PlayerConfirmedWorld) {
                    if(running.HasExited) throw new InvalidOperationException("Path of Exile 2 closed before your character entered the world.");
                    if(cancel.WaitHandle.WaitOne(400)) cancel.ThrowIfCancellationRequested();
                }
                cancel.ThrowIfCancellationRequested();
                if(CameraAlreadyLoaded(running)) return "A camera is already loaded in this game session. F8 switches the view.";
                status("Starting the over-the-shoulder camera…");
                string session=Path.Combine(logs,"camera-"+running.Id+".csv");
                int code=RunBundled(release,new[]{root,dll,settings,session},report,out message);
                if(code==6) return "A camera is already loaded in this game session. F8 switches the view.";
                if(code==4) throw new InvalidOperationException("The installed game changed. This camera release supports Steam 0.5.5h.");
                if(code!=0) throw new InvalidOperationException("Camera startup ended with code "+code+". Details are in "+report+".");
                return "Camera loaded. F8 switches view. F10 opens settings."+sceneryInfo;
            } finally {
                if(stagedScenery && !watcherStarted) {
                    using(Process live=SteamLibrary.RunningGame()) {
                        if(live==null || !string.Equals(stagedRoot,Path.GetDirectoryName(live.MainModule.FileName),StringComparison.OrdinalIgnoreCase)) SceneryFiles.Restore(stagedRoot); else SceneryFiles.Watch(stagedRoot,live);
                    }
                }
                if(running!=null) running.Dispose();
            }
        }
    }
}
