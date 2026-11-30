package android.content.res;

import java.io.Closeable;
import java.io.IOException;

public class AssetFileDescriptor implements Closeable {
    public static int closed;

    private final String name;

    public AssetFileDescriptor(String name) {
        this.name = name;
    }

    public String getName() {
        return name;
    }

    @Override
    public void close() throws IOException {
        ++closed;
    }
}
