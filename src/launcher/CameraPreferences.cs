using System;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace Poe2Tpc
{
    internal static class CameraPreferences
    {
        internal static string PathOnThisComputer {
            get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),
                "My Games", "Path of Exile 2", "poe2_production_Config.ini"); }
        }

        static string Set(string text, string section, string key, string value, string newline)
        {
            var headings = Regex.Matches(text, @"(?m)^[ \t]*\[([^\]\r\n]+)\][ \t]*\r?$");
            for (int i = 0; i < headings.Count; ++i)
            {
                var h = headings[i];
                if (!h.Groups[1].Value.Equals(section, StringComparison.OrdinalIgnoreCase)) continue;
                int first = h.Index;
                int last = i+1 == headings.Count ? text.Length : headings[i+1].Index;
                string block = text.Substring(first, last-first);
                var field = new Regex(@"(?im)^([ \t]*"+Regex.Escape(key)+@"[ \t]*=[ \t]*)([^;\r\n]*?)([ \t]*(?:;[^\r\n]*)?\r?)$");
                if (field.IsMatch(block)) block = field.Replace(block, delegate(Match m) {
                    return m.Groups[1].Value + value + m.Groups[3].Value;
                });
                else block = block.TrimEnd('\r','\n') + newline + key + "=" + value + newline;
                return text.Substring(0,first) + block + text.Substring(last);
            }
            return (text.Length == 0 ? "" : text.TrimEnd('\r','\n') + newline) +
                "["+section+"]"+newline+key+"="+value+newline;
        }

        internal static string Configure(string text)
        {
            string nl = text.Contains("\r\n") || !text.Contains("\n") ? "\r\n" : "\n";
            text = Set(text, "UI", "mouse_wheel_zoom", "false", nl);
            text = Set(text, "UI", "use_wasd_to_move", "true", nl);
            // The shoulder view already has parallax. The native ground pick
            // preserves the bearing to the terrain beneath its crosshair.
            text = Set(text, "UI", "precise_projectile_cursor_targeting", "0", nl);
            return Set(text, "GENERAL", "user_input_mode", "wasd", nl);
        }

        static void Load(string file, out string text, out Encoding encoding)
        {
            encoding = new UTF8Encoding(false,true);
            if (!File.Exists(file)) { text = ""; return; }
            byte[] data = File.ReadAllBytes(file);
            foreach (Encoding e in new Encoding[] { Encoding.UTF32, Encoding.Unicode, Encoding.BigEndianUnicode, Encoding.UTF8 }) {
                byte[] bom = e.GetPreamble();
                bool match = data.Length >= bom.Length && bom.Length != 0;
                for (int i=0; match && i<bom.Length; ++i) match = data[i] == bom[i];
                if (match) { encoding = e; text = e.GetString(data,bom.Length,data.Length-bom.Length); return; }
            }
            try { text = encoding.GetString(data); }
            catch (DecoderFallbackException) { encoding = Encoding.Default; text = encoding.GetString(data); }
        }

        internal static bool RequiresChange(string file)
        {
            string original; Encoding encoding;
            Load(file,out original,out encoding);
            return original != Configure(original);
        }

        internal static void Apply(string file)
        {
            string original; Encoding encoding;
            Load(file,out original,out encoding);
            string next = Configure(original);
            if (next == original) return;
            Directory.CreateDirectory(Path.GetDirectoryName(file));
            string temp = file+"."+Guid.NewGuid().ToString("N")+".tmp";
            try {
                File.WriteAllText(temp,next,encoding);
                if (!File.Exists(file)) File.Move(temp,file);
                else {
                    string backup = file+".before-poe2tpc.bak";
                    File.Replace(temp,file,File.Exists(backup) ? null : backup);
                }
            } finally { if (File.Exists(temp)) File.Delete(temp); }
        }
    }
}
