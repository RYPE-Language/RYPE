using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows.Forms;
using Microsoft.Win32;

internal sealed class Setup : Form
{
#if ARM64
    const string Architecture = "ARM64";
#else
    const string Architecture = "x86_64";
#endif
    static readonly Color Background = Color.FromArgb(17, 23, 34);
    static readonly Color PanelColor = Color.FromArgb(26, 35, 49);
    static readonly Color Divider = Color.FromArgb(50, 62, 80);
    static readonly Color Light = Color.FromArgb(244, 246, 250);
    static readonly Color Muted = Color.FromArgb(180, 193, 210);
    static readonly Color Gold = Color.FromArgb(255, 212, 71);
    static readonly Color Mint = Color.FromArgb(98, 218, 162);
    static readonly string Root = Path.Combine(Environment.GetFolderPath(
        Environment.SpecialFolder.LocalApplicationData), "Programs", "RYPE");

    readonly Installer package = new Installer(Root, Registry.CurrentUser, true);
    readonly Button primary, secondary;
    readonly Image logo;
    readonly bool remove, repair;
    readonly float scale;
    bool busy, done;
    string status = "";

    internal Setup(bool uninstall)
    {
        remove = uninstall;
        repair = package.Installed;
        Text = "RYPE Setup";
        AutoScaleMode = AutoScaleMode.None;
        using (var g = CreateGraphics()) scale = g.DpiX / 96f;
        ClientSize = new Size(Px(576), Px(470));
        FormBorderStyle = FormBorderStyle.FixedSingle;
        StartPosition = FormStartPosition.CenterScreen;
        MaximizeBox = false;
        DoubleBuffered = true;
        BackColor = Background;
        Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        using (var stream = typeof(Setup).Assembly.GetManifestResourceStream("RYPE.png"))
        using (var image = Image.FromStream(stream)) logo = new Bitmap(image);
        primary = MakeButton(383, 161, remove ? "Uninstall" : repair ? "Repair RYPE" : "Install RYPE", true);
        secondary = MakeButton(266, 104, "Cancel", false);
        secondary.Click += (s, e) => Close();
        primary.Click += (s, e) => Start();
        CancelButton = secondary;
        AcceptButton = primary;
        FormClosing += (s, e) => e.Cancel = busy;
        FormClosed += (s, e) => logo.Dispose();
        AccessibleName = Text;
        AccessibleDescription = (remove ? "Remove RYPE from " : "Install RYPE for this account at ") + Root;
    }

    int Px(float size) { return (int)Math.Round(size * scale); }

    Button MakeButton(int x, int width, string text, bool accent)
    {
        var button = new Button {
            Bounds = new Rectangle(Px(x), Px(405), Px(width), Px(40)),
            Text = text, FlatStyle = FlatStyle.Flat, Cursor = Cursors.Hand,
            BackColor = accent ? Gold : Background, ForeColor = accent ? Background : Light,
            Font = new Font("Segoe UI", 10f, accent ? FontStyle.Bold : FontStyle.Regular)
        };
        button.FlatAppearance.BorderSize = accent ? 0 : 1;
        button.FlatAppearance.BorderColor = Divider;
        button.FlatAppearance.MouseOverBackColor = accent ? Color.FromArgb(255, 227, 128) : PanelColor;
        Controls.Add(button);
        return button;
    }

    static void Write(Graphics g, string text, int x, int y, float size, Color color,
                      int width = 510, bool bold = false, string face = "Segoe UI", int height = 35)
    {
        using (var font = new Font(face, size, bold ? FontStyle.Bold : FontStyle.Regular, GraphicsUnit.Pixel))
        using (var brush = new SolidBrush(color))
        using (var format = new StringFormat { Trimming = StringTrimming.EllipsisPath })
            g.DrawString(text, font, brush, new RectangleF(x, y, width, height), format);
    }

    static void Feature(Graphics g, int y, string title, string detail)
    {
        using (var brush = new SolidBrush(Color.FromArgb(25, 60, 54))) g.FillEllipse(brush, 34, y + 3, 22, 22);
        using (var pen = new Pen(Mint, 2)) g.DrawLines(pen, new[] {
            new Point(40, y + 14), new Point(44, y + 18), new Point(51, y + 10) });
        Write(g, title, 67, y - 5, 15, Light, 476, true);
        Write(g, detail, 67, y + 16, 14, Muted, 476);
    }

    protected override void OnPaint(PaintEventArgs args)
    {
        base.OnPaint(args);
        if (logo == null) return;
        var g = args.Graphics;
        g.ScaleTransform(scale, scale);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.InterpolationMode = InterpolationMode.HighQualityBicubic;
        g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
        g.DrawImage(logo, 29, 18, 47, 47);
        Write(g, "RYPE", 80, 24, 24, Light, 130, true);
        Write(g, "WINDOWS   /   " + Architecture, 397, 32, 13, Muted, 165, true);
        using (var pen = new Pen(Divider)) {
            g.DrawLine(pen, 0, 82, 576, 82);
            g.DrawLine(pen, 0, 381, 576, 381);
        }
        string heading = remove ? "Uninstall RYPE" : repair ? "Repair RYPE" : "Install RYPE";
        if (done) heading = remove ? "RYPE removed" : "RYPE is ready";
        Write(g, heading, 29, 100, 29, Light, 515, true, "Segoe UI", 46);
        if (done)
        {
            Write(g, remove ? "Your projects are still in place." : "The compiler and SDL3 passed the setup check.",
                30, 151, 16, Muted);
            if (!remove)
            {
                using (var brush = new SolidBrush(PanelColor)) g.FillRectangle(brush, 32, 208, 512, 64);
                Write(g, ">", 49, 226, 19, Gold, 29, true, "Consolas");
                Write(g, "rype --version", 78, 226, 19, Light, 400, false, "Consolas");
                Write(g, "Open a new terminal to use RYPE. Restart any editor or terminal that was already running.",
                    30, 301, 15, Muted, 510, false, "Segoe UI", 64);
            }
        }
        else if (busy)
        {
            Write(g, status, 30, 201, 19, Light, 510, false, "Segoe UI", 80);
            Write(g, "Please keep this window open.", 30, 301, 15, Muted);
        }
        else if (remove)
        {
            Write(g, "This removes the compiler, bundled modules and the PATH entry added by setup. Your projects stay where they are.",
                  30, 159, 17, Muted, 510, false, "Segoe UI", 114);
        }
        else
        {
            Feature(g, 163, "Compiler and command line", "Adds rype to PATH for your Windows account.");
            Feature(g, 211, "Gamepad and OpenXR input", "Includes SDL3 for your controller apps.");
            Feature(g, 259, "Build check", "Requires Visual Studio C++ tools and a Windows SDK.");
        }
        if (!done && !busy)
        {
            using (var brush = new SolidBrush(PanelColor)) g.FillRectangle(brush, 32, 314, 512, 49);
            Write(g, "LOCATION", 43, 330, 12, Muted, 82, true);
            Write(g, Root, 130, 328, 14, Light, 402, false, "Segoe UI", 24);
        }
        Write(g, "Current user only", 31, 415, 14, Muted, 202);
    }

    async void Start()
    {
        if (busy) return;
        if (done)
        {
            if (!remove)
            {
                try
                {
                    var start = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "cmd.exe"),
                        "/d /k rype --version") {
                        UseShellExecute = false,
                        WorkingDirectory = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)
                    };
                    start.EnvironmentVariables["PATH"] = Path.Combine(Root, "bin") + ";" + Environment.GetEnvironmentVariable("PATH");
                    Process.Start(start);
                }
                catch (Exception error) { MessageBox.Show(this, error.Message, Text); return; }
            }
            Close();
            return;
        }
        busy = true;
        primary.Enabled = secondary.Enabled = false;
        Invalidate();
        try
        {
            var progress = new Progress<string>(s => { status = s; Invalidate(); });
            Action<string> report = ((IProgress<string>)progress).Report;
            await Task.Run(() => { if (remove) package.Remove(report); else package.Install(report); });
            done = true;
            primary.Text = remove ? "Close" : "Open terminal";
            secondary.Text = "Finish";
            secondary.Visible = !remove;
        }
        catch (Exception error)
        {
            MessageBox.Show(this, error.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            primary.Text = "Try again";
        }
        finally
        {
            busy = false;
            primary.Enabled = secondary.Enabled = true;
            Invalidate();
        }
    }

    [STAThread]
    static void Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        bool remove = args.Length == 1 && args[0] == "--uninstall";
        try
        {
            // Run removal outside the installation so Windows can release
            // the installed setup executable before its files are removed.
            if (String.Equals(Path.GetDirectoryName(Application.ExecutablePath), Root, StringComparison.OrdinalIgnoreCase))
            {
                string copy = Path.Combine(Path.GetTempPath(), "RYPE-Setup-" + Guid.NewGuid().ToString("N") + ".exe");
                File.Copy(Application.ExecutablePath, copy);
                Process.Start(new ProcessStartInfo(copy, remove ? "--uninstall" : "") { UseShellExecute = false });
                return;
            }
            using (var single = new System.Threading.Mutex(false, @"Local\RYPE-Desktop-Setup"))
            {
                if (!single.WaitOne(0)) { MessageBox.Show("RYPE Setup is already open."); return; }
                Application.Run(new Setup(remove));
            }
        }
        catch (Exception error) { MessageBox.Show(error.Message, "RYPE Setup", MessageBoxButtons.OK, MessageBoxIcon.Error); }
    }
}
