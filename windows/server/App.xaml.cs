// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE and NOTICE for the license and attribution terms.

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
                JsonSerializer.Serialize(new {passed=true, checks="resolution mapping and panel rates",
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
    // Order matches the receiver. Values above 4 are percentage or standard height IDs.
    private static readonly (string Key, string Label, int Id)[] Choices = [
        ("native","Native",1), ("scale85","85%",85), ("scale75","75%",75), ("scale67","67%",67),
        ("half","Half",2), ("quarter","Quarter",4), ("hd","720p HD",720), ("fhd","1080p Full HD",1080),
        ("qhd","1440p QHD",1440), ("uhd","4K UHD",2160)
    ];
    public static readonly int[] Rates = [0,30,40,45,60,72,90,120,144,165];
    public static bool ValidTarget(int id,int fps) => Choices.Any(c => c.Id == id) && Rates.Contains(fps);
    public static List<ModeChoice> ForSize(int width,int height) => Choices.Select(choice => {
        int id = choice.Id, percent = id <= 4 ? 100/id : id;
        int w = id >= 720 ? id*16/9 : (width*percent/100)&~1;
        int h = id >= 720 ? id : (height*percent/100)&~1;
        string label = w == 0 ? choice.Label : $"{choice.Label} ({w} × {h})";
        if (width > 0 && (w > width || h > height)) label += " · Above native";
        return new ModeChoice(choice.Key,label,id,w,h);
    }).ToList();
    public static int[] AvailableRates(int ceiling,int mask) => Rates.Where((fps,i) =>
        (ceiling == 0 || fps <= ceiling) && (mask == 0 || i < 2 || (mask & (1 << (i-2))) != 0)).ToArray();
    public static void Verify(){
        var modes = ForSize(3200,2136).ToDictionary(m => m.Key);
        if (modes.Count != 10 || modes["half"].Width != 1600 || modes["quarter"].Height != 534 ||
            modes["scale75"].Height != 1602 || modes["uhd"].Width != 3840 ||
            ForSize(2404,1080).Single(m => m.Key == "scale67").Width != 1610)
            throw new Exception("Scale mapping failed");
        if (!AvailableRates(60,4).SequenceEqual(new[]{0,30,60}) ||
            !AvailableRates(144,127).Contains(144) || AvailableRates(144,127).Contains(165))
            throw new Exception("Panel cadence filtering failed");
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
