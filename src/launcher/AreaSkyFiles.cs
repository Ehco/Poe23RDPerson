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

        static string[] ReadHashes(string path)
        {
            var hashes=File.ReadAllLines(path);
            if(hashes.Length!=3) throw new InvalidDataException("The area scenery recovery record is incomplete.");
            foreach(string digest in hashes) {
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

        internal static bool Active(string root,string release,int level,int distance,bool fog)
        {
            string dir=Dir(root), receipt=Path.Combine(dir,ReceiptName);
            if(!HasSession(root) || !File.Exists(receipt) || File.ReadAllText(receipt)!=Settings(release,level,distance,fog))return false;
            var hashes=ReadHashes(Path.Combine(dir,MarkerName));
            return File.Exists(Path.Combine(dir,BundleName)) && File.Exists(Path.Combine(dir,"_.index.bin")) &&
                ReleaseFiles.HashFile(Path.Combine(dir,BundleName))==hashes[2] && ReleaseFiles.HashFile(Path.Combine(dir,"_.index.bin"))==hashes[1];
        }

        internal static bool Apply(string root,string release,int level,int distance,bool fog,string log,out string status)
        {
            string dir=Dir(root),index=Path.Combine(dir,"_.index.bin"),bundle=Path.Combine(dir,BundleName);
            string record=Path.Combine(dir,MarkerName), receipt=Path.Combine(dir,ReceiptName);
            status="Original scenery. The Steam asset index was missing.";
            File.AppendAllText(log,"Steam installation: "+root+Environment.NewLine+"Scenery settings: terrain "+distance+", decoration "+level+", remove fog "+fog+Environment.NewLine);
            if(!File.Exists(index)){File.AppendAllText(log,"Missing asset index: "+index+Environment.NewLine);return false;}
            foreach(string file in new[]{record,record+".next",receipt,index+".poe2tpc-sky-original",index+".poe2tpc-sky-stage",bundle,bundle+".stage"})
                if(File.Exists(file)) throw new IOException("An earlier scenery file needs recovery at "+file);
            string original=ReleaseFiles.HashFile(index);
            File.AppendAllText(log,"Installed asset index SHA-256: "+original+Environment.NewLine);
            string zeros=new string('0',64);
            Durable(record,original+"\n"+zeros+"\n"+zeros+"\n");
            try {
                var start=new ProcessStartInfo(Path.Combine(release,"bin","poe2-scenery.exe"),
                    "scenes "+Quote(dir)+" "+Quote(Path.Combine(release,"skies"))+" "+Quote(index+".poe2tpc-sky-stage")+" "+Quote(bundle+".stage")+
                    " "+distance.ToString(CultureInfo.InvariantCulture)+" "+level.ToString(CultureInfo.InvariantCulture)+" "+(fog?"1":"0")){
                    UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
                using(var p=Process.Start(start)){
                    var stdout=p.StandardOutput.ReadToEndAsync();var stderr=p.StandardError.ReadToEndAsync();p.WaitForExit();
                    string report=stdout.Result.Trim(), error=stderr.Result.Trim();
                    File.AppendAllText(log,report+Environment.NewLine+error+Environment.NewLine);
                    if(p.ExitCode!=0)throw new IOException(error.Length>0?error:"Could not prepare the local map scenery.");
                    status=report.Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries)[0];
                }
                string next=ReleaseFiles.HashFile(index+".poe2tpc-sky-stage"),assets=ReleaseFiles.HashFile(bundle+".stage");
                Verify(index,original);
                Durable(record+".next",original+"\n"+next+"\n"+assets+"\n");
                File.Replace(record+".next",record,null);
                File.Move(bundle+".stage",bundle);
                File.Replace(index+".poe2tpc-sky-stage",index,index+".poe2tpc-sky-original");
                Verify(index+".poe2tpc-sky-original",original); Verify(index,next); Verify(bundle,assets);
                Durable(receipt,Settings(release,level,distance,fog));
                File.AppendAllText(log,"Installed scenery index SHA-256: "+next+Environment.NewLine);
                return true;
            } catch { Restore(root); throw; }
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
            if(File.Exists(bundle)){Verify(bundle,h[2]);File.Delete(bundle);}
            File.Delete(index+".poe2tpc-sky-stage");File.Delete(bundle+".stage");
            File.Delete(record+".next");File.Delete(Path.Combine(dir,ReceiptName));File.Delete(record);
        }
    }
}
