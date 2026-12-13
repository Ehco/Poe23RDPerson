using System;
using System.Globalization;
using System.IO;

namespace Poe2Tpc
{
    internal sealed class ViewSettings
    {
        internal bool Camera = true, Skies = true, Fog = true;
        internal bool Orbit = true, Auto = true;
        internal int Sensitivity = 100, PitchSensitivity = 100;
        internal bool InvertX, InvertY, HoldAlt;
        internal bool Reticle = true, RawMouse = true;
        // Orbit stores the actual downward angle. Fixed scenes retain the old
        // lower-view setting, which is relative to the game's starting angle.
        internal int Tilt = 22, Heading, Zoom = 65, Terrain = 19800, Props = 5;
        internal int Shoulder = 62, Aim = 50, Style = 1, ColorIndex;

        // Pitch above the ground in radians, measured at the selected zoom.
        // The launcher preview and the scene use the same starting eye.
        internal static double Elevation(int tilt, int zoom)
        {
            double q = zoom / 100.0;
            return Math.Atan2(1610.75 * (0.3 + 0.7 * q), Math.Sqrt(2) * (600 + 400 * q))
                - tilt * Math.PI / 180;
        }

        internal void Validate()
        {
            if ((Orbit ? Tilt < 7 || Tilt > 58 : Tilt < 1 || Tilt > 26) ||
                Heading < -180 || Heading > 180 || Zoom < 10 || Zoom > (Orbit ? 165 : 100) ||
                Style < 0 || Style > 5 || ColorIndex < 0 || ColorIndex > 6 ||
                Shoulder < -140 || Shoulder > 140 || Aim < 45 || Aim > 56 ||
                Terrain < 0 || Terrain > 19800 || Props < 0 || Props > 5 || Sensitivity < 10 || Sensitivity > 300 ||
                PitchSensitivity < 10 || PitchSensitivity > 300)
                throw new InvalidDataException("Camera or scenery settings are out of range.");
            if (!Camera && !Skies && !Fog && Terrain == 0 && Props == 0)
                throw new InvalidDataException("Choose a camera or scenery option. For the original game, start it directly in Steam.");
        }

        internal string Arguments()
        {
            Validate();
            string camera = Camera ? String.Format(CultureInfo.InvariantCulture, "{0} {1} {2}", Tilt, Heading, Zoom) : "0 0 100";
            return camera + (Skies ? " 1" : " 0") + (Camera && Orbit ? (Reticle ? " orbit-reticle" : " orbit") : "");
        }

        internal ViewSettings Copy()
        {
            return (ViewSettings)MemberwiseClone();
        }

        internal static ViewSettings Load(string path)
        {
            if (!File.Exists(path)) return new ViewSettings();
            var data = File.ReadAllText(path).Trim().Split(' ');
            if (data.Length != 8 && data.Length != 9 && data.Length != 11 && data.Length != 14 && data.Length != 15 && data.Length != 17 && data.Length != 19 && data.Length != 21) return new ViewSettings();
            int[] n = new int[data.Length];
            for (int i = 0; i < n.Length; i++)
                if (!Int32.TryParse(data[i], NumberStyles.Integer, CultureInfo.InvariantCulture, out n[i]) ||
                    ((i < 3 || i == 8 || i == 9 || i == 11 || i == 12 || (i >= 14 && i <= 16)) && n[i] != 0 && n[i] != 1)) return new ViewSettings();
            var settings = new ViewSettings {
                Camera = n[0] == 1, Skies = n[1] == 1, Fog = n[2] == 1, Tilt = n[3],
                Heading = n[4], Zoom = n[5], Terrain = n[6], Props = n[7], Orbit = n.Length > 8 && n[8] == 1,
                Auto = n.Length < 11 || n[9] == 1, Sensitivity = n.Length < 11 ? 100 : n[10],
                InvertX = n.Length >= 14 && n[11] == 1, InvertY = n.Length >= 14 && n[12] == 1,
                PitchSensitivity = n.Length < 14 ? 100 : n[13], HoldAlt = n.Length >= 15 && n[14] == 1,
                Reticle = n.Length < 17 || n[15] == 1, RawMouse = n.Length < 17 || n[16] == 1,
                Shoulder = n.Length >= 19 ? n[17] : 62, Aim = n.Length >= 19 ? n[18] : 50,
                Style = n.Length == 21 ? n[19] : 1, ColorIndex = n.Length == 21 ? n[20] : 0
            };
            if (n.Length < 19 && settings.Orbit) {
                if (settings.Tilt < 1 || settings.Tilt > 26 || settings.Zoom < 10 || settings.Zoom > 100)
                    return new ViewSettings();
                if (settings.Tilt == 26 && settings.Zoom == 20) {
                    settings.Tilt=22;
                    settings.Zoom=65;
                } else {
                    settings.Tilt=(int)Math.Round(CameraPose.Clamp(Elevation(settings.Tilt,settings.Zoom)
                        /CameraPose.Degree,7,58));
                }
            }
            try { settings.Validate(); }
            catch (InvalidDataException) { return new ViewSettings(); }
            return settings;
        }

        internal void Save(string path)
        {
            Validate();
            string data = String.Format(CultureInfo.InvariantCulture, "{0} {1} {2} {3} {4} {5} {6} {7} {8} {9} {10} {11} {12} {13} {14} {15} {16} {17} {18} {19} {20}",
                Camera ? 1 : 0, Skies ? 1 : 0, Fog ? 1 : 0, Tilt, Heading, Zoom, Terrain, Props, Orbit ? 1 : 0,
                Auto ? 1 : 0, Sensitivity, InvertX ? 1 : 0, InvertY ? 1 : 0, PitchSensitivity, HoldAlt ? 1 : 0, Reticle ? 1 : 0, RawMouse ? 1 : 0, Shoulder, Aim, Style, ColorIndex);
            string next = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try {
                File.WriteAllText(next, data);
                if (File.Exists(path)) File.Replace(next, path, null);
                else File.Move(next, path);
            } finally { if (File.Exists(next)) File.Delete(next); }
        }
    }
}
