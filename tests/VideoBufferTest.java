import dev.addidisplay.VideoBuffer;
import java.io.*;

public final class VideoBufferTest {
    public static void main(String[] args) throws IOException {
        VideoBuffer pool = new VideoBuffer();
        byte[] wire = new byte[80004];
        wire[80000] = 42;
        DataInputStream input = new DataInputStream(new ByteArrayInputStream(wire));
        byte[] first = pool.read(input,80000);
        byte[] second = pool.read(input,2);
        if(first!=second || second[0]!=42 || input.available()!=2) throw new AssertionError("Reuse and framing");
        try {pool.read(input,3);throw new AssertionError("Truncated input");} catch(EOFException expected){}
        for(int n : new int[]{0,-1,16777217}){
            try {pool.read(input,n);throw new AssertionError("Size limit");} catch(IOException expected){}
        }
        System.out.println("Video buffer reuse, framing, EOF and bounds passed");
    }
}
