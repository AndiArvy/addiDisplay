import dev.addidisplay.WifiPairing;
import com.google.zxing.*;
import com.google.zxing.common.HybridBinarizer;
import javax.imageio.ImageIO;
import java.io.File;

/** Decode the Windows QR with the exact ZXing core used by Android. */
public final class WifiQrInteropTest {
    public static void main(String[] args) throws Exception {
        var image=ImageIO.read(new File(args[0]));
        int width=image.getWidth(),height=image.getHeight();
        int[] pixels=image.getRGB(0,0,width,height,null,0,width);
        var bitmap=new BinaryBitmap(new HybridBinarizer(new RGBLuminanceSource(width,height,pixels)));
        var result=new MultiFormatReader().decode(bitmap);
        if(result.getBarcodeFormat()!=BarcodeFormat.QR_CODE)throw new AssertionError("Expected QR code");
        var pairing=WifiPairing.parse(result.getText());
        if(!pairing.host.equals("127.0.0.1")||pairing.port!=27184)throw new AssertionError("Unexpected pairing endpoint");
        System.out.println("Windows QR -> Android ZXing -> pairing parser interoperability passed");
    }
}
