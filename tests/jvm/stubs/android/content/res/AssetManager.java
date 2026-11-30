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
    /** -1 = never fail; otherwise deliver this many bytes, then throw. */
    public int failAfterBytes = -1;

    public AssetFileDescriptor openFd(String name) throws IOException {
        ++opens;
        if (fdFails) throw new FileNotFoundException(name);
        return new AssetFileDescriptor(name);
    }

    public InputStream open(String name) throws IOException {
        if (openFails) throw new FileNotFoundException(name);
        if (failAfterBytes < 0) return new ByteArrayInputStream(new byte[] {0});
        return new InputStream() {
            private int delivered;

            @Override
            public int read() throws IOException {
                if (delivered >= failAfterBytes) throw new IOException("simulated read failure");
                ++delivered;
                return 0;
            }

            @Override
            public int read(byte[] b, int off, int len) throws IOException {
                if (delivered >= failAfterBytes) throw new IOException("simulated read failure");
                final int n = Math.min(len, failAfterBytes - delivered);
                for (int i = 0; i < n; ++i) b[off + i] = 0;
                delivered += n;
                return n;
            }
        };
    }
}
