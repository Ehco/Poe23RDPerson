using System;
using System.Diagnostics;
using System.IO;
using System.Text;

namespace Poe2Tpc
{
    internal static class AreaSkyFiles
    {
        const string BundleName = "Poe2TpcSkies.bundle.bin";
        const string MarkerName = "poe2tpc-skies.session";
        static string Dir(string root) { return Path.Combine(root,"Bundles2"); }
        internal static bool HasSession(string root) { return File.Exists(Path.Combine(Dir(root),MarkerName)); }
        static string Quote(string value) { return "\"" + value + "\""; }

        static string[] ReadHashes(string path)
        {
            var hashes=File.ReadAllLines(path);
            if(hashes.Length!=3) throw new InvalidDataException("The area sky record is incomplete.");
            foreach(string digest in hashes) {
                if(digest.Length!=64) throw new InvalidDataException("Invalid area sky fingerprint.");
                foreach(char c in digest) if(!(c>='a' && c<='f') && !(c>='0' && c<='9')) throw new InvalidDataException("Invalid area sky fingerprint.");
            }
            return hashes;
        }
        static void Verify(string file,string hash)
        {
            if(!File.Exists(file) || ReleaseFiles.HashFile(file)!=hash) throw new IOException("Area sky verification failed at "+file);
        }

        internal static bool Apply(string root,string release)
        {
            string dir=Dir(root), index=Path.Combine(dir,"_.index.bin"), bundle=Path.Combine(dir,BundleName);
            string recipeRoot=Path.Combine(release,"skies"), record=Path.Combine(dir,MarkerName);
            // One exe serves every client: the recipe ships one variant dir per stock asset-index
            // revision (variants.txt maps index hash -> dir). No variant for this client -> stock sky.
            string live=File.Exists(index)?ReleaseFiles.HashFile(index):"";
            string recipe=null;
            if(File.Exists(Path.Combine(recipeRoot,"variants.txt")))
                foreach(string line in File.ReadAllLines(Path.Combine(recipeRoot,"variants.txt"))) {
                    string[] parts=line.Split('\t');
                    if(parts.Length==2 && parts[0]==live) { recipe=Path.Combine(recipeRoot,parts[1]); break; }
                }
            if(recipe==null) return false;
            string[] h=ReadHashes(Path.Combine(recipe,"hashes.txt"));
            // Self-heal leftovers from interrupted or older sessions so a retry can rebuild:
            // finish any stale session, drop orphaned stage/bundle files, and put the stock
            // index back over a drifted one using the backup before gating on the pin.
            if(File.Exists(record)) Restore(root);
            foreach(string leftover in new[]{index+".poe2tpc-sky-stage",bundle+".stage",bundle})
                if(File.Exists(leftover)) File.Delete(leftover);
            string original=index+".poe2tpc-sky-original";
            if(File.Exists(original)){
                if(ReleaseFiles.HashFile(index)!=ReleaseFiles.HashFile(original)) File.Copy(original,index,true);
                File.Delete(original);
            }
            if(!File.Exists(index) || ReleaseFiles.HashFile(index)!=h[0]) return false;
            foreach(string file in new[]{record,index+".poe2tpc-sky-original",index+".poe2tpc-sky-stage",bundle,bundle+".stage"})
                if(File.Exists(file)) throw new IOException("An existing sky file needs recovery at "+file);
            using(var f=new FileStream(record,FileMode.CreateNew,FileAccess.Write,FileShare.Read)) {
                byte[] bytes=Encoding.ASCII.GetBytes(string.Join("\n",h)+"\n");
                f.Write(bytes,0,bytes.Length); f.Flush(true);
            }
            try {
                string pano=Path.Combine(AppContext.BaseDirectory,"skies","panoramas");
                if(!Directory.Exists(pano)) pano=Path.Combine(recipe,"panoramas");
                var run=new ProcessStartInfo(Path.Combine(release,"bin","poe2-scenery.exe"),
                    "skies "+Quote(dir)+" "+Quote(recipe)+" "+Quote(index+".poe2tpc-sky-stage")+" "+Quote(bundle+".stage")+" "+Quote(pano))
                    {UseShellExecute=false,CreateNoWindow=true};
                using(var process=Process.Start(run)) {
                    process.WaitForExit();
                    if(process.ExitCode!=0) throw new IOException("Could not build the area skies from the installed game assets.");
                }
                Verify(index+".poe2tpc-sky-stage",h[1]); Verify(bundle+".stage",h[2]); Verify(index,h[0]);
                File.Move(bundle+".stage",bundle);
                File.Replace(index+".poe2tpc-sky-stage",index,index+".poe2tpc-sky-original");
                Verify(index+".poe2tpc-sky-original",h[0]); Verify(index,h[1]);
                return true;
            } catch { Restore(root); throw; }
        }

        internal static void Restore(string root)
        {
            string dir=Dir(root), index=Path.Combine(dir,"_.index.bin"), record=Path.Combine(dir,MarkerName);
            if(!File.Exists(record)) return;
            var h=ReadHashes(record);
            string original=index+".poe2tpc-sky-original",bundle=Path.Combine(dir,BundleName);
            if(File.Exists(original)) {
                Verify(original,h[0]); string live=ReleaseFiles.HashFile(index);
                if(live==h[1]) { File.Replace(original,index,null); Verify(index,h[0]); }
                else if(live==h[0]) File.Delete(original);
                else throw new IOException("Steam changed its asset index. Its backup is at "+original);
            } else Verify(index,h[0]);
            if(File.Exists(bundle)) { Verify(bundle,h[2]); File.Delete(bundle); }
            File.Delete(index+".poe2tpc-sky-stage"); File.Delete(bundle+".stage"); File.Delete(record);
        }
    }
}
