using System;
using System.IO;
using System.Text;
using System.Threading;

namespace Poe2Tpc
{
    internal static class PortableTests
    {
        static void Check(bool pass,string what) {
            if(!pass) throw new InvalidDataException(what);
            Console.WriteLine("PASS "+what);
        }
        static void Put(string file,string data) {
            Directory.CreateDirectory(Path.GetDirectoryName(file));File.WriteAllText(file,data);
        }
        static void Main(string[] args)
        {
            // These directories belong to the calling build's TemporaryDirectory instances.
            // GetFullPath mirrors SteamLibrary.Add's normalisation, so an 8.3-short TEMP
            // (C:\Users\ADMINI~1\...) can't desync the fixture paths from the parsed ones.
            string client=Path.GetFullPath(Path.Combine(args[0],"Portable Steam [test]")), library=Path.GetFullPath(Path.Combine(args[1],"Jeux d'été","Steam library"));
            string name="PoE custom [2]", game=Path.Combine(library,"steamapps","common",name);
            Put(Path.Combine(game,"PathOfExile_x64Steam.exe"),"fixture");
            Put(Path.Combine(library,"steamapps","appmanifest_2694490.acf"),"\"AppState\"\n{\n\"installdir\" \""+name+"\"\n}");
            string vdf=Path.Combine(client,"steamapps","libraryfolders.vdf");
            string escaped=library.Replace("\\","\\\\");
            Put(vdf,"\"libraryfolders\"\n{\n\"2\"\n{\n\"path\" \""+escaped+"\"\n\"apps\" { \"2694490\" \"42\" }\n}\n}");
            Check(SteamLibrary.FromRoots(new[]{client})==game,"modern Steam VDF, .acf install name, spaces, brackets and Unicode");
            string stale=Path.Combine(client,"steamapps","common","Path of Exile 2","PathOfExile_x64Steam.exe");
            Put(stale,"left behind after moving the game");
            Check(SteamLibrary.FromRoots(new[]{client})==game,"registered install wins over an old copy in another library");
            File.Delete(stale);
            Put(vdf,"\"LibraryFolders\"\n{\n\"3\" \""+escaped+"\"\n}");
            Check(SteamLibrary.FromRoots(new[]{client})==game,"legacy Steam VDF with escaped separators");
            Check(SteamLibrary.SearchDrives(new[]{args[0],args[1]},CancellationToken.None)==game,"unregistered library in an arbitrarily named folder");
            Check(SteamLibrary.FromRoots(new[]{Path.Combine(args[0],"missing")})==null,"missing or disconnected library");
            Console.WriteLine("Fixture volumes "+Path.GetPathRoot(client)+" and "+Path.GetPathRoot(game));
            string file=Path.Combine(args[1],"Someone's documents","Path of Exile 2","settings.ini");
            Directory.CreateDirectory(Path.GetDirectoryName(file));
            string before="[DISPLAY]\r\nrenderer_type=DirectX12\r\nupscale_quality=Balanced\r\n[UI]\r\nmouse_wheel_zoom = true ; keep\r\n"+
                "[GENERAL]\r\nuser_input_mode=mouse\r\n[ACTION_KEYS]\r\nmove_up=MY CUSTOM BIND\r\n";
            File.WriteAllText(file,before,Encoding.Unicode);
            Check(CameraPreferences.RequiresChange(file),"detect conflicting native wheel and input");
            CameraPreferences.Apply(file);
            string after=File.ReadAllText(file);
            Check(after.Contains("mouse_wheel_zoom = false ; keep")&&after.Contains("use_wasd_to_move=true")&&
                after.Contains("user_input_mode=wasd")&&after.Contains("precise_projectile_cursor_targeting=0"),"apply camera input settings");
            Check(after.Contains("renderer_type=DirectX12\r\nupscale_quality=Balanced")&&after.Contains("move_up=MY CUSTOM BIND")&&
                File.ReadAllBytes(file)[0]==255&&File.ReadAllText(file+".before-poe2tpc.bak")==before,"preserve graphics, binds, encoding and original backup");
            Check(!CameraPreferences.RequiresChange(file)&&CameraPreferences.Configure(after)==after,"second launch leaves settings alone");
            string first=Path.Combine(args[1],"fresh","game.ini");CameraPreferences.Apply(first);
            Check(!CameraPreferences.RequiresChange(first)&&!File.ReadAllText(first).Contains("\r\r"),"first-run profile and newline handling");
        }
    }
}
