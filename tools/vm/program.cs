// A program with a window, a text box and a quiet sound of its own, to stand for what somebody has in front of them:
//
//   <name>.exe --text <file> [--hz 700] [--at x,y] [--title words]
//
// What is in the box is written to the file each time it changes, so that a check can tell which keys arrived. The sound is
// a sine 60 dB below full scale, and there is none without --hz. desk.ps1 compiles it under as many names as are wanted:
// Windows knows a program by its executable. C# 5.
using System;
using System.Drawing;
using System.IO;
using System.Media;
using System.Windows.Forms;

static class Program {
    static string Argument(string[] all, string name, string otherwise) {
        int i = Array.IndexOf(all, name);
        return i >= 0 && i + 1 < all.Length ? all[i + 1] : otherwise;
    }
    static void Tag(BinaryWriter w, string four) { foreach (char c in four) w.Write((byte)c); }
    static MemoryStream Sine(int hz) {
        const int rate = 48000;
        var s = new MemoryStream();
        var w = new BinaryWriter(s);
        Tag(w, "RIFF"); w.Write(36 + rate * 2); Tag(w, "WAVE"); Tag(w, "fmt ");
        w.Write(16); w.Write((short)1); w.Write((short)1); w.Write(rate); w.Write(rate * 2); w.Write((short)2); w.Write((short)16);
        Tag(w, "data"); w.Write(rate * 2);
        for (int i = 0; i < rate; i++) w.Write((short)Math.Round(32.767 * Math.Sin(2 * Math.PI * hz * i / rate)));  // whole periods
        s.Position = 0;
        return s;
    }
    [STAThread] static void Main(string[] all) {
        string text = Argument(all, "--text", null);
        int hz = int.Parse(Argument(all, "--hz", "0"));
        int[] at = Array.ConvertAll(Argument(all, "--at", "700,560").Split(','), int.Parse);
        var form = new Form { Text = Argument(all, "--title", "Typing here"), StartPosition = FormStartPosition.Manual, Location = new Point(at[0], at[1]), Size = new Size(520, 220) };
        var box = new TextBox { Multiline = true, Dock = DockStyle.Fill };
        form.Controls.Add(box);
        SoundPlayer player = null;
        form.Shown += delegate {
            form.Activate();
            box.Focus();
            if (text != null) File.WriteAllText(text, "");
            if (hz > 0) { player = new SoundPlayer(Sine(hz)); player.PlayLooping(); }
        };
        box.TextChanged += delegate { if (text != null) File.WriteAllText(text, box.Text); };
        Application.Run(form);
        GC.KeepAlive(player);
    }
}
