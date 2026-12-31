package com.vigil.engine;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

public final class Core {
    public native byte[] call(int op, byte[] json, int fd);
    public native void cancel(int id);

    public static void main(String[] args) throws Exception {
        System.load(Path.of(args[0]).toAbsolutePath().toString());
        Core core = new Core();
        Path file = Files.createTempFile(Path.of("target"), "thử", ".bin");
        try {
            Files.writeString(file, "abc");
            String json = "{\"path\":\"" + file.toString().replace('\\', '/') + "\"}";
            String response = new String(core.call(7, json.getBytes(StandardCharsets.UTF_8), -1),
                                         StandardCharsets.UTF_8);
            if (!response.contains("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"))
                throw new AssertionError(response);
            for (byte[] bad : new byte[][] {null, {}, new byte[98305]}) {
                String err = new String(core.call(7, bad, -1), StandardCharsets.UTF_8);
                if (!err.startsWith("{\"error\"")) throw new AssertionError(err);
            }
            core.cancel(42);
            System.out.println("JNI OK");
        } finally {
            Files.delete(file);
        }
    }
}
