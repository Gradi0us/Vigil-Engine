import com.vigil.engine.Core;
import com.vigil.engine.Saves;
import com.vigil.engine.Covers;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;

// Chạy bằng java trực tiếp với các lớp Kotlin đã biên dịch, không cần máy Android.
class SaveCheck {
    static final Core.Job job = new Core.Job();
    static void reject(byte[] bytes, Path base) throws Exception {
        try {
            Saves.INSTANCE.extract$main(new ByteArrayInputStream(bytes), Files.createTempDirectory(base,"bad").toFile(), job);
            throw new AssertionError("Accepted invalid input");
        } catch (IllegalArgumentException | IllegalStateException | IOException expected) { }
    }
    public static void main(String[] args) throws Exception {
        Path base = Files.createTempDirectory(Path.of("build/check"), "saves");
        Path source = Files.createDirectory(base.resolve("source"));
        Path dest = Files.createDirectory(base.resolve("dest"));
        Files.createDirectories(source.resolve("slot"));
        byte[] payload = new byte[260123];
        new Random(1).nextBytes(payload);
        Files.write(source.resolve("slot/test.bin"), payload);
        Files.createFile(source.resolve("empty"));
        var archive = new ByteArrayOutputStream();
        Saves.INSTANCE.pack$main(source.toFile(), archive, job);
        byte[] bytes = archive.toByteArray();
        Saves.INSTANCE.extract$main(new ByteArrayInputStream(bytes), dest.toFile(), job);
        if (!Arrays.equals(payload, Files.readAllBytes(dest.resolve("slot/test.bin"))) || !Files.exists(dest.resolve("empty"))) throw new AssertionError();
        reject(Arrays.copyOf(bytes, bytes.length / 2), base);
        bytes[10000] ^= 1;
        reject(bytes, base);
        for (String path : List.of("save/../escape","save//escape","save/C:/escape","save/a\\escape","save/missing-marker")) {
            archive.reset();
            try (var zip = new ZipOutputStream(archive)) {
                zip.putNextEntry(new ZipEntry(path));
                zip.write(42);
            }
            reject(archive.toByteArray(), base);
        }
        if (Files.exists(base.resolve("escape"))) throw new AssertionError();
        if (!Covers.INSTANCE.clean("Example_Win64-Shipping").equals("Example") ||
            !Covers.INSTANCE.clean("person@example.com").isEmpty() ||
            !Covers.INSTANCE.clean("/storage/private").isEmpty()) throw new AssertionError();
        System.out.println("PASS roundtrip, empty file, corruption, truncation, invalid paths, marker, cover query");
    }
}
