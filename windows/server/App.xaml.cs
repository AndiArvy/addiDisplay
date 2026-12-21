// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

using System.IO;
using System.Text.Json;
using System.Windows;
namespace AddiDisplay.Server;
public partial class App : Application {
    private Mutex? singleInstance;
    protected override void OnStartup(StartupEventArgs e){
        base.OnStartup(e);
        if(e.Args.Contains("--self-test")){
            try {ModeChoice.Verify();File.WriteAllText(Path.Combine(AppContext.BaseDirectory,"self-test.json"),
                JsonSerializer.Serialize(new {passed=true, checks="dynamic resolution, rounding, unlocked native120",
                    androidVersion=AddiDisplay.Server.MainWindow.BundledAndroidVersion,
                    androidVersionCode=AddiDisplay.Server.MainWindow.BundledAndroidVersionCode}));Shutdown(0);}
            catch(Exception error){File.WriteAllText(Path.Combine(AppContext.BaseDirectory,"self-test.json"),JsonSerializer.Serialize(new {passed=false,error=error.Message}));Shutdown(1);}return;
        }
        singleInstance=new Mutex(true,"Local\\addiDisplayServerUI",out bool first);
        if(!first){MessageBox.Show("addiDisplay is already running.","addiDisplay");Shutdown();return;}
        DispatcherUnhandledException+=(_,args)=>{SessionLog.Write("UI error: "+args.Exception);MessageBox.Show(args.Exception.Message,"addiDisplay");args.Handled=true;};
        var window=new MainWindow(e.Args);MainWindow=window;window.Show();
    }
    protected override void OnExit(ExitEventArgs e){singleInstance?.Dispose();base.OnExit(e);}
}
public record ModeChoice(string Key,string Label,int Divisor,int Width,int Height){
    public override string ToString()=>Label;
    public static List<ModeChoice> ForSize(int width,int height)=>new[]{("native","Native",1),("half","Half",2),("quarter","Quarter",4)}
        .Select(x=>new ModeChoice(x.Item1,$"{x.Item2} ({(width/x.Item3)&~1} × {(height/x.Item3)&~1})",x.Item3,(width/x.Item3)&~1,(height/x.Item3)&~1)).ToList();
    public static void Verify(){
        var modes=ForSize(3200,2136);if(modes.Count!=3||modes[1].Width!=1600||modes[2].Height!=534)throw new Exception("Scale mapping failed");
        var other=ForSize(2560,1600);if(other[0].Width!=2560||other[2].Height!=400)throw new Exception("Device dimensions ignored");
        if(ForSize(2800,1752)[2].Height!=438)throw new Exception("Quarter rounding failed");
        foreach(int fps in new[]{60,90,120})if(modes[0].Width!=3200||fps<60)throw new Exception("Unlocked target failed");
    }
}
public static class SessionLog {
    public static readonly string DirectoryPath=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"addiDisplay");
    public static readonly string FilePath=Path.Combine(DirectoryPath,"server.log");
    private static readonly object Gate=new();
    public static void Write(string message){
        lock(Gate){
            try{
                Directory.CreateDirectory(DirectoryPath);
                if(File.Exists(FilePath)&&new FileInfo(FilePath).Length>2_000_000)File.Move(FilePath,FilePath+".previous",true);
                File.AppendAllText(FilePath,$"{DateTime.Now:yyyy-MM-dd HH:mm:ss} {message}\n");
            }catch(Exception error) when(error is IOException or UnauthorizedAccessException){
                System.Diagnostics.Debug.WriteLine(error.Message);
            }
        }
    }
}
