// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

using Microsoft.Win32;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Windows.Forms;

// Build with Windows' Framework compiler so setup can explain a missing Desktop Runtime.
[assembly: AssemblyVersion("0.8.0.0")]
internal static class Setup
{
    const string Version = "0.8.0";
    const string Marker = ".addiDisplay-install";
    const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";
    const string Registration = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\addiDisplay";
    static readonly string Destination = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Programs\addiDisplay");

    static void CheckPrerequisites()
    {
        int build;
        if (!Environment.Is64BitOperatingSystem || !int.TryParse((string)Registry.GetValue(
            @"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion", "CurrentBuildNumber", ""), out build) || build < 22000)
            throw new InvalidOperationException("This package requires Windows 11 x64.");
        var desktop = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
            @"dotnet\shared\Microsoft.WindowsDesktop.App");
        if (!Directory.Exists(desktop) || !Directory.GetDirectories(desktop, "8.*").Any())
            throw new InvalidOperationException("Install the Microsoft .NET 8 Desktop Runtime for Windows x64 and run setup again.");
    }

    static void Extract(string folder)
    {
        using (var resource = Assembly.GetExecutingAssembly().GetManifestResourceStream("portable.zip"))
        using (var zip = new ZipArchive(resource, ZipArchiveMode.Read))
        {
            foreach (var entry in zip.Entries)
            {
                string name = entry.FullName.Replace('/', '\\');
                if (!name.StartsWith(@"addiDisplay\", StringComparison.Ordinal) || name.Contains(":"))
                    throw new InvalidDataException("Unexpected portable archive root.");
                string path = Path.GetFullPath(Path.Combine(folder, name.Substring(@"addiDisplay\".Length)));
                if (!path.StartsWith(folder + "\\", StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Unexpected payload path.");
                if (entry.Name.Length == 0) continue;
                Directory.CreateDirectory(Path.GetDirectoryName(path));
                entry.ExtractToFile(path);
            }
        }
        foreach (var name in new[] { "addiDisplay.exe", "addi-host.exe", "addiDisplay.apk", "tools\\remove-app.ps1", "manifest.json", "LICENSE" })
            if (!File.Exists(Path.Combine(folder, name))) throw new InvalidDataException("Missing component " + name);
        File.WriteAllText(Path.Combine(folder, Marker), Version);
    }

    static void Verify(string folder)
    {
        var start = new ProcessStartInfo(Path.Combine(folder, "addiDisplay.exe"), "--self-test")
            { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = folder };
        using (var test = Process.Start(start))
            if (!test.WaitForExit(20000) || test.ExitCode != 0) throw new InvalidOperationException("Controller self-test failed.");
        File.Delete(Path.Combine(folder, "self-test.json"));
    }

    static void CheckTree(string folder)
    {
        if ((File.GetAttributes(folder) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Setup cannot replace linked folders.");
        foreach (var child in Directory.GetDirectories(folder)) CheckTree(child);
    }

    static void Replace(string target, Action<string> verify)
    {
        string stage = target + ".new-" + Guid.NewGuid().ToString("N");
        string backup = target + ".previous";
        if (Directory.Exists(backup))
        {
            if (Directory.Exists(target)) throw new IOException("A previous backup exists. Check " + backup);
            if (!File.Exists(Path.Combine(backup, Marker))) throw new IOException("Unknown backup folder.");
            Directory.Move(backup, target);
        }
        bool upgrade = Directory.Exists(target);
        if (upgrade)
        {
            CheckTree(target);
            if (!File.Exists(Path.Combine(target, Marker))) throw new IOException("Existing folder is not managed by setup. Move it before installing.");
        }
        Directory.CreateDirectory(stage);
        try
        {
            Extract(stage);
            if (upgrade) Directory.Move(target, backup);
            try
            {
                Directory.Move(stage, target);
                verify(target);
            }
            catch
            {
                if (Directory.Exists(target)) Directory.Move(target, stage);
                if (upgrade) Directory.Move(backup, target);
                throw;
            }
            if (upgrade) Directory.Delete(backup, true);
        }
        finally { if (Directory.Exists(stage)) Directory.Delete(stage, true); }
    }

    // Only undo the values written by setup. Run is shared with other apps.
    static void SetValue(Stack<Action> undo, RegistryKey key, string name, string value)
    {
        object old = key.GetValue(name, null, RegistryValueOptions.DoNotExpandEnvironmentNames);
        if (Equals(old, value)) return;
        var kind = old == null ? RegistryValueKind.None : key.GetValueKind(name);
        if (value == null) key.DeleteValue(name, false);
        else key.SetValue(name, value);
        undo.Push(() =>
        {
            if (old == null) key.DeleteValue(name, false);
            else key.SetValue(name, old, kind);
        });
    }

    static void CreateShortcut(string desktop, string folder)
    {
        if (String.IsNullOrEmpty(desktop)) throw new IOException("Desktop folder is unavailable.");
        string path = Path.Combine(desktop, "addiDisplay.lnk");
        string exe = Path.Combine(folder, "addiDisplay.exe");
        dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
        if (File.Exists(path))
        {
            if (String.Equals((string)shell.CreateShortcut(path).TargetPath, exe, StringComparison.OrdinalIgnoreCase)) return;
            throw new IOException("A different addiDisplay shortcut exists. Rename it or clear the shortcut option.");
        }
        string temp = Path.Combine(desktop, "addiDisplay-" + Guid.NewGuid().ToString("N") + ".lnk");
        try
        {
            dynamic link = shell.CreateShortcut(temp);
            link.TargetPath = exe;
            link.WorkingDirectory = folder;
            link.Save();
            File.Move(temp, path);
        }
        finally { if (File.Exists(temp)) File.Delete(temp); }
    }

    static void Register(RegistryKey user, string folder, string desktop, bool startup)
    {
        string exe = Path.Combine(folder, "addiDisplay.exe");
        string command = "\"" + exe + "\"";
        using (var run = user.CreateSubKey(RunKey))
        using (var key = user.CreateSubKey(Registration))
        {
            var undo = new Stack<Action>();
            try
            {
                SetValue(undo, key, "DisplayName", "addiDisplay");
                SetValue(undo, key, "DisplayVersion", Version);
                SetValue(undo, key, "DisplayIcon", exe);
                SetValue(undo, key, "InstallLocation", folder);
                string shell = Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe");
                SetValue(undo, key, "UninstallString", "\"" + shell + "\" -NoProfile -ExecutionPolicy Bypass -File \"" +
                    Path.Combine(folder, @"tools\remove-app.ps1") + "\"");
                if (startup) SetValue(undo, run, "addiDisplay", command);
                else if (String.Equals(run.GetValue("addiDisplay") as string, command, StringComparison.OrdinalIgnoreCase))
                    SetValue(undo, run, "addiDisplay", null);
                if (desktop != null) CreateShortcut(desktop, folder);
            }
            catch
            {
                while (undo.Count != 0) undo.Pop()();
                throw;
            }
        }
    }

    static void TestRegistration(string folder, string desktop)
    {
        // All keys, including the simulated Run key, are under a disposable root.
        string testRoot = @"Software\addiDisplaySetupTest-" + Guid.NewGuid().ToString("N");
        try
        {
            using (var user = Registry.CurrentUser.CreateSubKey(testRoot))
            using (var key = user.CreateSubKey(Registration))
            using (var run = user.CreateSubKey(RunKey))
            {
                string exe = Path.Combine(folder, "addiDisplay.exe");
                string link = Path.Combine(desktop, "addiDisplay.lnk");
                key.SetValue("DisplayVersion", "previous");
                run.SetValue("addiDisplay", "portable");
                try
                {
                    Replace(folder, path => Register(user, path, "", true));
                    throw new InvalidOperationException("Expected shortcut failure.");
                }
                catch (IOException error)
                {
                    if (error.Message != "Desktop folder is unavailable.") throw;
                }
                if (key.ValueCount != 1 || (string)key.GetValue("DisplayVersion") != "previous" ||
                    (string)run.GetValue("addiDisplay") != "portable" ||
                    File.ReadAllText(Path.Combine(folder, Marker)) != "previous")
                    throw new IOException("Registration rollback failed.");
                Replace(folder, path => { Verify(path); Register(user, path, desktop, false); });
                if ((string)run.GetValue("addiDisplay") != "portable" ||
                    (string)key.GetValue("DisplayVersion") != Version || (string)key.GetValue("InstallLocation") != folder ||
                    !((string)key.GetValue("UninstallString")).Contains(Path.Combine(folder, @"tools\remove-app.ps1")))
                    throw new IOException("Upgrade registration failed.");
                dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
                if (!File.Exists(link) || !String.Equals((string)shell.CreateShortcut(link).TargetPath, exe, StringComparison.OrdinalIgnoreCase))
                    throw new IOException("Desktop shortcut failed.");
                Register(user, folder, desktop, true);
                if ((string)run.GetValue("addiDisplay") != "\"" + exe + "\"") throw new IOException("Startup registration failed.");
                Register(user, folder, null, false);
                if (run.GetValue("addiDisplay") != null) throw new IOException("Startup removal failed.");
            }
        }
        finally { Registry.CurrentUser.DeleteSubKeyTree(testRoot, false); }
    }

    static void SelfTest(string preview)
    {
        string temp = Path.Combine(Path.GetTempPath(), "addiDisplay-test-" + Guid.NewGuid().ToString("N"));
        string target = Path.Combine(temp, "app");
        Directory.CreateDirectory(temp);
        try
        {
            Replace(target, Verify);
            if (preview != null)
            {
                // Preview 4 was portable. Seed a managed test installation with
                // the previous payload, without running the previous binaries.
                Directory.Delete(target, true);
                ZipFile.ExtractToDirectory(preview, temp);
                Directory.Move(Path.Combine(temp, "addiDisplay-0.8.0-preview.4"), target);
            }
            File.WriteAllText(Path.Combine(target, Marker), "previous");
            var oldController = File.ReadAllBytes(Path.Combine(target, "addiDisplay.dll"));
            try { Replace(target, path => { throw new InvalidDataException("Simulated launch failure"); }); }
            catch (InvalidDataException) { }
            if (File.ReadAllText(Path.Combine(target, Marker)) != "previous" ||
                !oldController.SequenceEqual(File.ReadAllBytes(Path.Combine(target, "addiDisplay.dll"))))
                throw new IOException("Rollback failed.");
            TestRegistration(target, temp);
            Replace(target, Verify);
            if (File.ReadAllText(Path.Combine(target, Marker)) != Version) throw new IOException("Upgrade failed.");
        }
        finally { Directory.Delete(temp, true); }
    }

    [STAThread]
    static int Main(string[] args)
    {
        bool testing = args.Length > 0 && args[0] == "--self-test";
        try
        {
            CheckPrerequisites();
            if (testing) { SelfTest(args.Length == 2 ? args[1] : null); return 0; }
            bool first;
            using (var setup = new Mutex(true, @"Local\addiDisplaySetup", out first))
            {
                if (!first) throw new InvalidOperationException("Setup is already running.");
                Application.EnableVisualStyles();
                bool upgrade = Directory.Exists(Destination);
                string action = upgrade ? "Repair or upgrade" : "Install";
                var form = new Form { Text = "addiDisplay " + Version + " Setup", StartPosition = FormStartPosition.CenterScreen,
                    AutoScaleMode = AutoScaleMode.Dpi, FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false,
                    ClientSize = new Size(536, 336), Font = SystemFonts.MessageBoxFont };
                var info = new Label { Left = 22, Top = 20, Width = 492, Height = 146, Text =
                    action + " for this user in " + Destination + "\n\nClose all copies of addiDisplay first. Setup replaces the application folder. Settings and logs are stored separately.\n\nA compatible HEVC encoder and development-signed drivers are required. Review driver status and approve each change separately in Settings. Removing the app leaves drivers, certificates and personal settings in place." };
                var desktop = new CheckBox { Text = "Create a desktop shortcut", Left = 22, Top = 166, Width = 470 };
                var startup = new CheckBox { Text = "Start when I sign in", Left = 22, Top = 194, Width = 470,
                    Checked = (string)Registry.GetValue(@"HKEY_CURRENT_USER\" + RunKey, "addiDisplay", null) == "\"" + Path.Combine(Destination, "addiDisplay.exe") + "\"" };
                var launch = new CheckBox { Text = "Open Settings to check compatibility and set up drivers", Left = 22, Top = 222, Width = 490, Checked = true };
                var accept = new Button { Text = action, Left = 216, Top = 276, Width = 172, Height = 36, DialogResult = DialogResult.OK };
                var cancel = new Button { Text = "Cancel", Left = 398, Top = 276, Width = 112, Height = 36, DialogResult = DialogResult.Cancel };
                form.Controls.AddRange(new Control[] { info, desktop, startup, launch, accept, cancel });
                form.CancelButton = cancel;
                if (form.ShowDialog() != DialogResult.OK) return 2;
                using (var app = new Mutex(true, @"Local\addiDisplayServerUI", out first))
                {
                    if (!first || Process.GetProcessesByName("addi-host").Length != 0)
                        throw new InvalidOperationException("Quit addiDisplay from the tray and stop the host before running setup.");
                    Replace(Destination, path =>
                    {
                        Verify(path);
                        Register(Registry.CurrentUser, path, desktop.Checked ?
                            Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory) : null, startup.Checked);
                    });
                }
                if (launch.Checked) Process.Start(Path.Combine(Destination, "addiDisplay.exe"), "--setup");
                else MessageBox.Show("Installed. Open Settings to check the drivers and Android app.", "addiDisplay");
                return 0;
            }
        }
        catch (Exception error)
        {
            if (testing) Console.Error.WriteLine(error);
            else MessageBox.Show(error.Message, "addiDisplay Setup", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
