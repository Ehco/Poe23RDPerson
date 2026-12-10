using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;

namespace Poe2Tpc
{
    internal static class TerrainFiles
    {
        internal const int DefaultDistance = 19800;
        internal const int MaximumDistance = 19800;
        const string JournalName = "poe2tpc-terrain.session";
        static string DirectoryFor(string root) { return Path.Combine(root,"Bundles2"); }
        static string Journal(string root) { return Path.Combine(DirectoryFor(root),JournalName); }
        internal static bool HasSession(string root) { return File.Exists(Journal(root)); }

        static string Archive(string root,string relative)
        {
            if(Path.IsPathRooted(relative) || !relative.EndsWith(".bundle.bin",StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Unexpected terrain archive name.");
            string home=Path.GetFullPath(DirectoryFor(root)).TrimEnd(Path.DirectorySeparatorChar)+Path.DirectorySeparatorChar;
            string file=Path.GetFullPath(Path.Combine(home,relative.Replace('/',Path.DirectorySeparatorChar)));
            if(!file.StartsWith(home,StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Terrain archive outside the Steam library.");
            return file;
        }
        static bool HashText(string text)
        {
            if(text.Length!=64) return false;
            foreach(char c in text) if(!(c>='0' && c<='9') && !(c>='a' && c<='f')) return false;
            return true;
        }
        static void Record(StreamWriter writer,FileStream stream,string relative,string before,string after)
        {
            writer.WriteLine(relative+"\t"+before+"\t"+after);
            writer.Flush();
            stream.Flush(true);
        }
        static string Quote(string s) { return "\""+s+"\""; }

        // The caller owns the same mutex used for the decoration archive. On that one archive
        // the terrain backup contains the selected decoration variant, and is restored first.
        internal static int Apply(string root,string release,int distance,Func<string,string,bool> decorationInput)
        {
            if(distance==0) return 0;
            if(distance<0 || distance>MaximumDistance) throw new InvalidDataException("Invalid terrain distance.");
            string index=Path.Combine(release,"config","terrain-fields.tsv"),journal=Journal(root);
            string helper=Path.Combine(release,"bin","poe2-scenery.exe");
            int changed=0;
            try {
                using(var stream=new FileStream(journal,FileMode.CreateNew,FileAccess.Write,FileShare.Read))
                using(var writer=new StreamWriter(stream,new UTF8Encoding(false))) {
                    foreach(string row in File.ReadLines(index)) {
                        string[] part=row.Split('\t');
                        double lowest;
                        if(part.Length!=4 || !HashText(part[1]) || !double.TryParse(part[2],NumberStyles.Float,CultureInfo.InvariantCulture,out lowest))
                            throw new InvalidDataException("Invalid terrain index.");
                        if(lowest>=distance) continue;
                        string relative=part[0],file=Archive(root,relative);
                        if(!File.Exists(file)) continue;
                        string before=ReleaseFiles.HashFile(file);
                        if(before!=part[1] && !decorationInput(relative,before)) continue;
                        string temp=file+".poe2tpc-terrain-stage",backup=file+".poe2tpc-terrain-original";
                        if(File.Exists(temp) || File.Exists(backup)) throw new IOException("A previous scenery backup needs recovery at "+file);
                        Record(writer,stream,relative,before,"-");
                        var start=new ProcessStartInfo(helper,"terrain "+Quote(file)+" "+Quote(temp)+" "+
                            distance.ToString(CultureInfo.InvariantCulture)+" "+Quote(part[3])) { UseShellExecute=false,CreateNoWindow=true };
                        using(var child=Process.Start(start)) {
                            child.WaitForExit();
                            if(child.ExitCode!=0) throw new InvalidDataException("Could not prepare terrain in "+relative);
                        }
                        if(!File.Exists(temp)) continue;
                        string after=ReleaseFiles.HashFile(temp);
                        Record(writer,stream,relative,before,after);
                        if(ReleaseFiles.HashFile(file)!=before) throw new IOException("Steam changed "+relative+" during preparation.");
                        File.Replace(temp,file,backup);
                        if(ReleaseFiles.HashFile(backup)!=before || ReleaseFiles.HashFile(file)!=after)
                            throw new IOException("Could not verify the installed terrain in "+relative);
                        changed++;
                    }
                }
                if(changed==0) File.Delete(journal);
                return changed;
            } catch {
                if(HasSession(root)) Restore(root);
                throw;
            }
        }

        internal static void Restore(string root)
        {
            string journal=Journal(root);
            if(!File.Exists(journal)) return;
            var records=new Dictionary<string,string[]>(StringComparer.OrdinalIgnoreCase);
            Exception first=null;
            foreach(string row in File.ReadLines(journal)) {
                string[] f=row.Split('\t');
                if(f.Length==3 && HashText(f[1]) && (f[2]=="-" || HashText(f[2]))) records[f[0]]=f;
                else if(first==null) first=new InvalidDataException("An incomplete terrain recovery record was kept at "+journal);
            }
            foreach(string[] rec in records.Values) {
                try {
                    string file=Archive(root,rec[0]),temp=file+".poe2tpc-terrain-stage",backup=file+".poe2tpc-terrain-original";
                    if(File.Exists(backup)) {
                        if(ReleaseFiles.HashFile(backup)!=rec[1]) throw new IOException("Terrain backup has changed at "+backup);
                        string current=ReleaseFiles.HashFile(file);
                        if(current==rec[1]) File.Delete(backup);
                        else if(current==rec[2]) {
                            File.Replace(backup,file,null);
                            if(ReleaseFiles.HashFile(file)!=rec[1]) throw new IOException("Terrain restoration verification failed at "+file);
                        }
                        else throw new IOException("Steam changed "+file+". Its earlier backup was kept.");
                    } else if(rec[2]!="-" && File.Exists(file) && ReleaseFiles.HashFile(file)==rec[2]) {
                        throw new IOException("Original terrain backup missing at "+backup);
                    }
                    if(File.Exists(temp)) File.Delete(temp);
                } catch(Exception e) { if(first==null) first=e; }
            }
            if(first!=null) throw first;
            File.Delete(journal);
        }
    }
}
