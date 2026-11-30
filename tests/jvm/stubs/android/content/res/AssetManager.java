package android.content.res;

import java.io.ByteArrayInputStream;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.io.InputStream;

/**
 * An asset directory the test controls. On a device openFd only works for
 * uncompressed assets, which is exactly the distinction the cue player makes,
 * so the stub can fail either call independently.
 */
public class AssetManager {
    public boolean fdFails;
    public boolean openFails;
    public int opens;

    public AssetFileDescriptor openFd(String name) throws IOException {
        ++opens;
        if (fdFails) throw new FileNotFoundException(name);
        return new AssetFileDescriptor(name);
    }

    public InputStream open(String name) throws IOException {
        if (openFails) throw new FileNotFoundException(name);
        return new ByteArrayInputStream(new byte[] {0});
    }
}
