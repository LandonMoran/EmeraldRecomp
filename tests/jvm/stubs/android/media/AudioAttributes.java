package android.media;

public class AudioAttributes {
    public static final int USAGE_ASSISTANCE_ACCESSIBILITY = 11;
    public static final int USAGE_ASSISTANCE_SONIFICATION = 13;
    public static final int USAGE_GAME = 14;
    public static final int CONTENT_TYPE_SONIFICATION = 4;

    public int usage;
    public int contentType;

    public static class Builder {
        private final AudioAttributes attributes = new AudioAttributes();

        public Builder setUsage(int usage) {
            attributes.usage = usage;
            return this;
        }

        public Builder setContentType(int contentType) {
            attributes.contentType = contentType;
            return this;
        }

        public AudioAttributes build() {
            return attributes;
        }
    }
}
