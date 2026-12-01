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
    /** Names that are not packaged, so one extension can be absent. */
    public final java.util.HashSet<String> missing = new java.util.HashSet<>();
    /** The last name openFd() was asked for and found. */
    public String lastOpened;

    /** -1 = never fail; otherwise deliver this many bytes, then throw. */
    public int failAfterBytes = -1;

    public AssetFileDescriptor openFd(String name) throws IOException {
        ++opens;
        if (fdFails || missing.contains(name)) throw new FileNotFoundException(name);
        lastOpened = name;
        return new AssetFileDescriptor(name);
    }

    public InputStream open(String name) throws IOException {
        // A name that is not packaged cannot be copied out either: the cue
        // player falls back to loadFromCopy() when openFd() fails, so open()
        // has to agree with it or an absent .ogg would look like a successful
        // copy and the next extension would never be tried.
        if (openFails || missing.contains(name)) throw new FileNotFoundException(name);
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
