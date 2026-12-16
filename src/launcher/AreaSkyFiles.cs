using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;

namespace Poe2Tpc
{
    internal static class AreaSkyFiles
    {
        const string BundleName = "Poe2TpcSkies.bundle.bin";
        const string MarkerName = "poe2tpc-skies.session";
        const string ReceiptName = "poe2tpc-scenes.settings";
        static string Dir(string root) { return Path.Combine(root,"Bundles2"); }
        internal static bool HasSession(string root) { return File.Exists(Path.Combine(Dir(root),MarkerName)); }
        static string Quote(string value) { return "\"" + value + "\""; }
        static string Settings(string release,int level,int distance,bool fog) {
            return Path.GetFileName(release)+" "+level.ToString(CultureInfo.InvariantCulture)+" "+distance.ToString(CultureInfo.InvariantCulture)+" "+(fog?"1":"0");
        }

        const string RecordPrefix = "Poe2Tpc/Steam-1.0 ";
        internal static string Record(string original, string index, string bundle, uint build)
        {
            if (build < SteamPatch.OriginalBuild) throw new InvalidDataException("Unsupported Steam session.");
            return original+"\n"+index+"\n"+bundle+"\n"+RecordPrefix+build.ToString(CultureInfo.InvariantCulture)+"\n";
        }

        static string[] ReadHashes(string path)
        {
            if (new FileInfo(path).Length > 512) throw new InvalidDataException("The camera recovery record is invalid.");
            var hashes = File.ReadAllLines(path);
            uint build;
            bool legacy = hashes.Length == 3 && hashes[0] == SteamPatch.OriginalIndex;
            if (!legacy && !(hashes.Length == 4 && hashes[3].StartsWith(RecordPrefix, StringComparison.Ordinal)
                    && SteamManifest.ValidBuild(hashes[3].Substring(RecordPrefix.Length), out build)
                    && (build != SteamPatch.OriginalBuild || hashes[0] == SteamPatch.OriginalIndex)))
                throw new InvalidDataException("Unrecognized camera recovery record. Preserve the backup and use its matching launcher.");
            for (int i=0; i<3; i++) {
                string digest=hashes[i];
                if(digest.Length!=64) throw new InvalidDataException("Invalid scenery fingerprint.");
                foreach(char c in digest) if(!(c>='a' && c<='f') && !(c>='0' && c<='9')) throw new InvalidDataException("Invalid scenery fingerprint.");
            }
            return hashes;
        }
        static void Verify(string file,string expected)
        {
            if(!File.Exists(file) || ReleaseFiles.HashFile(file)!=expected) throw new IOException("Scenery verification failed at "+file);
        }
        static void Durable(string path,string contents)
        {
            using(var f=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.Read)){
                byte[] data=Encoding.UTF8.GetBytes(contents);f.Write(data,0,data.Length);f.Flush(true);
            }
        }

        // Preview and installation use the same generator. The preview supplies a separate
        // output folder and never opens a game file for writing.
        internal static string Generate(string root,string release,int level,int distance,bool fog,
            string indexOut,string bundleOut,string viewArguments)
        {
            var start=new ProcessStartInfo(Path.Combine(release,"bin","poe2-scenery.exe"),
                "view "+Quote(Dir(root))+" "+Quote(Path.Combine(release,"skies"))+" "+
                Quote(indexOut)+" "+Quote(bundleOut)+" "+distance.ToString(CultureInfo.InvariantCulture)+" "+
                level.ToString(CultureInfo.InvariantCulture)+" "+(fog?"1":"0")+" "+viewArguments){
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
            using(var p=Process.Start(start)){
                var stdout=p.StandardOutput.ReadToEndAsync();var stderr=p.StandardError.ReadToEndAsync();
                p.WaitForExit();
                string report=stdout.Result.Trim(), error=stderr.Result.Trim();
                if(p.ExitCode!=0 || report.Length==0)
                    throw new IOException(error.Length>0?error:"Could not prepare the local map scenery.");
                if(!report.StartsWith("Camera: ",StringComparison.Ordinal))
                    throw new IOException("The helper did not confirm the camera settings.");
                return report;
            }
        }

        internal static void RequireClean(string root)
        {
            string dir=Dir(root), index=Path.Combine(dir,"_.index.bin"), bundle=Path.Combine(dir,BundleName);
            string record=Path.Combine(dir,MarkerName);
            if (File.Exists(record))
                throw new IOException("An earlier session needs recovery. Choose Restore files before trying again.");
            foreach (string file in new[] {record+".next", Path.Combine(dir,ReceiptName), index+".poe2tpc-sky-original",
                    index+".poe2tpc-sky-stage", bundle, bundle+".stage"})
                if (File.Exists(file)) throw new IOException("An earlier camera file needs recovery at "+file);
        }

        internal sealed class Prepared : IDisposable
        {
            readonly string folder;
            internal readonly string Index, Bundle;
            internal string Report;

            internal Prepared()
            {
                folder=Path.Combine(Path.GetTempPath(),"Poe2Tpc-"+Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(folder);
                Index=Path.Combine(folder,"preview.index");
                Bundle=Path.Combine(folder,"preview.bundle");
            }

            public void Dispose()
            {
                File.Delete(Index);
                File.Delete(Bundle);
                Directory.Delete(folder);
            }
        }

        // Both Check and Play prepare files outside the installation first.
        // A new patch must pass the selected template and cursor checks before
        // even a provisional recovery record can be created in Bundles2.
        internal static Prepared Prepare(string root,string release,int level,int distance,bool fog,string arguments)
        {
            var temp=new Prepared();
            try {
                temp.Report=Generate(root,release,level,distance,fog,temp.Index,temp.Bundle,arguments);
                if (new FileInfo(temp.Index).Length<60 || new FileInfo(temp.Bundle).Length<60)
                    throw new InvalidDataException("The generated asset files are incomplete.");
                return temp;
            } catch { temp.Dispose(); throw; }
        }

        internal static void Apply(string root,string release,int level,int distance,bool fog,string log,
            string viewArguments,uint build,string original,Action beforeInstall)
        {
            string dir=Dir(root),index=Path.Combine(dir,"_.index.bin"),bundle=Path.Combine(dir,BundleName);
            string record=Path.Combine(dir,MarkerName), receipt=Path.Combine(dir,ReceiptName);
            RequireClean(root);
            Verify(index,original);
            string zeros=new string('0',64);
            bool started=false;
            try {
                string next,assets;
                using (var temp=Prepare(root,release,level,distance,fog,viewArguments)) {
                    File.AppendAllText(log,temp.Report+Environment.NewLine+
                        "Pre-session asset index SHA-256: "+original+Environment.NewLine);
                    next=ReleaseFiles.HashFile(temp.Index);
                    assets=ReleaseFiles.HashFile(temp.Bundle);
                    beforeInstall();
                    RequireClean(root);
                    Verify(index,original);
                    Durable(record,Record(original,zeros,zeros,build));
                    started=true;
                    File.Move(temp.Index,index+".poe2tpc-sky-stage");
                    File.Move(temp.Bundle,bundle+".stage");
                }
                Verify(index+".poe2tpc-sky-stage",next);
                Verify(bundle+".stage",assets);
                Verify(index,original);
                Durable(record+".next",Record(original,next,assets,build));
                File.Replace(record+".next",record,null);
                File.Move(bundle+".stage",bundle);
                File.Replace(index+".poe2tpc-sky-stage",index,index+".poe2tpc-sky-original");
                Verify(index+".poe2tpc-sky-original",original); Verify(index,next); Verify(bundle,assets);
                Durable(receipt,Settings(release,level,distance,fog)+" "+viewArguments);
                File.AppendAllText(log,"Installed scenery index SHA-256: "+next+Environment.NewLine);
            } catch { if (started) Restore(root); throw; }
        }

        internal static void Restore(string root)
        {
            string dir=Dir(root), index=Path.Combine(dir,"_.index.bin"),record=Path.Combine(dir,MarkerName);
            if(!File.Exists(record)) return;
            var h=ReadHashes(record);
            string original=index+".poe2tpc-sky-original",bundle=Path.Combine(dir,BundleName);
            if(File.Exists(original)) {
                Verify(original,h[0]); string live=ReleaseFiles.HashFile(index);
                if(live==h[1]) { File.Replace(original,index,null); Verify(index,h[0]); }
                else if(live==h[0]) File.Delete(original);
                else throw new IOException("Steam changed its asset index. Its backup is at "+original);
            } else Verify(index,h[0]);
            Verify(index,h[0]);
            if(File.Exists(bundle)){Verify(bundle,h[2]);File.Delete(bundle);}
            File.Delete(index+".poe2tpc-sky-stage");File.Delete(bundle+".stage");
            File.Delete(record+".next");File.Delete(Path.Combine(dir,ReceiptName));File.Delete(record);
        }
    }
}
