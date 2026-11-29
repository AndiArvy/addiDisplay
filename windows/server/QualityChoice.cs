namespace AddiDisplay.Server;

public record QualityChoice(string Key,string Label,int Multiplier){
    public override string ToString()=>Label;
    public int BitrateMbps(int width)=>Key is "auto" or "wireless"?(width>2000?12:8):(width>2000?40:24)*Multiplier;
    public static readonly QualityChoice[] All={new("balanced","Balanced",1),new("high","High",2),new("maximum","Maximum",3),new("wireless","Wi-Fi fixed",0),new("auto","Wi-Fi Auto",0)};
    public static QualityChoice ForKey(string? key)=>All.FirstOrDefault(choice=>choice.Key==key)??All[0];
}
