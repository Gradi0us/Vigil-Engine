import com.vigil.engine.Core;
import com.vigil.engine.PrivatePath;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.*;
import java.util.Comparator;
import static java.nio.charset.StandardCharsets.UTF_8;

class CoreCheck {
    static String call(int op, String fields, String... expected) {
        byte[] input = ("{\"id\":17," + fields + "}").getBytes(UTF_8);
        String out = new String(Core.INSTANCE.call(op, input, -1), UTF_8);
        for (String part : expected)
            if (!out.contains(part)) throw new AssertionError(op + " " + out);
        return out;
    }

    static String field(String name, Path file) {
        return "\"" + name + "\":\"" + file.toString().replace('\\', '/') + "\"";
    }

    // PE64 thử với một tài nguyên icon DIB 1x1.
    static byte[] exe() {
        ByteBuffer b = ByteBuffer.allocate(20000).order(ByteOrder.LITTLE_ENDIAN);
        int[][] words = {{0,0x5a4d},{60,128},{128,0x4550},{132,0x18664},{148,240},
            {152,0x20b},{212,512},{260,3},{280,1024},{284,1024},{404,512},
            {408,19488},{412,512},{1400,40},{1404,1},{1408,2},{1412,0x200001},
            {1440,0xffff0000},{1500,65536},{1504,0x01010001},{1510,0x200001},
            {1514,48},{1518,1}};
        for (int[] pair : words) b.putInt(pair[0], pair[1]);
        b.putShort(1038, (short)2);
        for (int i = 0; i < 2; i++) {
            int sub = 64 + 32*i, lang = 160 + 32*i, leaf = 256 + 16*i;
            b.putInt(1040+8*i, i == 0 ? 3 : 14).putInt(1044+8*i, 0x80000000 | sub);
            for (int off : new int[]{sub, lang}) {
                b.putShort(1038+off, (short)1).putInt(1040+off, 1);
                b.putInt(1044+off, off == sub ? 0x80000000 | lang : leaf);
            }
            b.putInt(1024+leaf, i == 0 ? 1400 : 1500).putInt(1028+leaf, i == 0 ? 48 : 20);
        }
        return b.array();
    }

    public static void main(String[] args) throws Exception {
        Core.INSTANCE.requireLoaded();
        Path root = Files.createTempDirectory(Path.of("build"), "thử-");
        try {
            Path files = Files.createDirectory(root.resolve("files")).toRealPath();
            String name = "c/Users/vigil/Saved Games";
            Path missing = PrivatePath.INSTANCE.resolve(files.resolve("../files").toFile(), name).toPath();
            if (!missing.equals(files.resolve(name))) throw new AssertionError(missing);
            call(6, field("dest", missing) + ",\"recover\":true", "\"ok\":true");
            if (Files.exists(missing)) throw new AssertionError("unexpected save");
            try {
                PrivatePath.INSTANCE.resolve(files.toFile(), "c/../../other");
                throw new AssertionError("escaped filesDir");
            } catch (SecurityException expected) { }
            System.out.println("filesDir normalization and missing save OK");
            Path alias = root.resolve("alias");
            try {
                Files.createSymbolicLink(alias, files);
            } catch (FileSystemException ex) {
                if (!System.getProperty("os.name").startsWith("Windows")) throw ex;
                System.out.println("SKIP symlink: " + ex.getReason());
            }
            if (Files.isSymbolicLink(alias)) {
                Path dest = PrivatePath.INSTANCE.resolve(alias.toFile(), name).toPath();
                if (!dest.equals(files.resolve(name))) throw new AssertionError(dest);
                call(6, field("dest", dest) + ",\"recover\":true", "\"ok\":true");
                Files.createSymbolicLink(files.resolve("c"), root.toRealPath());
                try {
                    PrivatePath.INSTANCE.resolve(alias.toFile(), name);
                    throw new AssertionError("escaped filesDir");
                } catch (SecurityException expected) { }
                System.out.println("filesDir symlink OK");
            }
            Path game = Files.createDirectory(root.resolve("game"));
            String pe = field("path", Files.write(game.resolve("main.exe"), exe()));
            call(1, pe, "\"bits\":64", "\"name\":\"main.exe\"", "\"imports\":[]", "\"version\":");
            call(2, pe, "\"png\":\"iVBOR");
            call(3, field("path", root), "\"path\":\"game/main.exe\"", "\"score\":", "\"truncated\":false");
            Path demo = Files.createDirectory(root.resolve("VigilDemo"));
            String manual = field("path", demo) + ",\"manual\":true";
            call(3, manual, "\"games\":[]");
            Files.writeString(demo.resolve("d3d11cube.exe"), "MZ");
            call(3, manual, "\"path\":\"d3d11cube.exe\"", "\"truncated\":false");
            Files.writeString(demo.resolve("Setup.EXE"), "MZ");
            call(3, manual, "Setup.EXE", "d3d11cube.exe");
            Path cube = Path.of("src/main/assets/tu-kiem/d3d11cube.exe");
            if (Files.isRegularFile(cube)) {
                Files.copy(cube, demo.resolve("d3d11cube.exe"), StandardCopyOption.REPLACE_EXISTING);
                System.out.println("auto cube " + call(3, field("path", demo)));
                call(3, manual, "Setup.EXE", "d3d11cube.exe");
            }
            String book = field("path", root.resolve("library"));
            call(4, book, "\"data\":null");
            String data = "\"data\":{\"game\":{\"name\":\"Đua xe\"}}";
            call(4, book + "," + data, "\"ok\":true");
            call(4, book, data, "\"recovered\":false");
            Path save = Files.createDirectory(root.resolve("save")), archive = root.resolve("a.vsave");
            Path slot = Files.writeString(save.resolve("slot"), "abc");
            call(5, field("path", save) + "," + field("archive", archive), "\"ok\":true");
            Files.writeString(slot, "old");
            call(6, field("path", archive) + "," + field("dest", save), "\"ok\":true", "save.bak-");
            try (var backups = Files.newDirectoryStream(root, "save.bak-*")) {
                if (!Files.readString(backups.iterator().next().resolve("slot")).equals("old"))
                    throw new AssertionError("backup");
            }
            call(7, field("path", slot), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "\"match\":null");
            call(8, field("path", save), "\"bytes\":3", "\"files\":1");
            Core.INSTANCE.cancel(17);
            System.out.println("Kotlin Core JNI 1-8 OK");
        } finally {
            try (var paths = Files.walk(root)) {
                for (Path file : paths.sorted(Comparator.reverseOrder()).toList()) Files.delete(file);
            }
        }
    }
}
