use super::*;
struct Sandbox(PathBuf);
impl Sandbox {
    fn new() -> Self {
        let path = PathBuf::from("target").join(format!(
            "case-{}-{}",
            std::process::id(),
            SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        fs::create_dir_all("target").unwrap();
        fs::create_dir(&path).unwrap();
        Self(path)
    }
}
impl Drop for Sandbox {
    fn drop(&mut self) {
        fs::remove_dir_all(&self.0).unwrap()
    }
}
fn q(p: &Path) -> String {
    quote(p.to_str().unwrap())
}
fn request(op: i32, s: &str) -> String {
    let result = run(op, s.as_bytes(), -1).unwrap();
    json::valid(&result).unwrap();
    result
}
fn put(b: &mut [u8], i: usize, x: u32) {
    b[i..i + 4].copy_from_slice(&x.to_le_bytes())
}
fn fixture(bits: u8) -> Vec<u8> {
    let mut b = vec![0; 20000];
    b[..2].copy_from_slice(b"MZ");
    put(&mut b, 60, 128);
    put(&mut b, 128, 0x4550);
    put(&mut b, 132, 65536 + if bits == 32 { 0x14c } else { 0x8664 });
    put(&mut b, 148, 240);
    put(&mut b, 152, if bits == 32 { 0x10b } else { 0x20b });
    put(&mut b, 212, 512);
    let dir = 152 + if bits == 32 { 96 } else { 112 };
    for (i, x) in [
        (dir - 4, 3),
        (dir + 8, 600),
        (dir + 12, 40),
        (dir + 16, 1024),
        (dir + 20, 1024),
        (404, 512),
        (408, 19488),
        (412, 512),
        (612, 700),
    ] {
        put(&mut b, i, x)
    }
    b[700..709].copy_from_slice(b"d3d11.dll");
    b[1038] = 3;
    for (i, (kind, at, n)) in [(3, 1400, 48), (14, 1500, 20), (16, 1600, 92)]
        .into_iter()
        .enumerate()
    {
        let sub = 64 + i * 32;
        let lang = 160 + i * 32;
        let leaf = 256 + i * 16;
        put(&mut b, 1040 + 8 * i, kind);
        put(&mut b, 1044 + 8 * i, 0x80000000 + sub as u32);
        for (off, child) in [(sub, 0x80000000 + lang as u32), (lang, leaf as u32)] {
            b[1024 + off + 14] = 1;
            put(&mut b, 1024 + off + 16, 1);
            put(&mut b, 1024 + off + 20, child)
        }
        put(&mut b, 1024 + leaf, at);
        put(&mut b, 1028 + leaf, n)
    }
    for (i, x) in [
        (1400, 40),
        (1404, 1),
        (1408, 2),
        (1412, 0x200001),
        (1440, 0xffff0000),
        (1500, 65536),
        (1504, 0x01010001),
        (1510, 0x200001),
        (1514, 48),
        (1518, 1),
        (1600, 92 + 52 * 65536),
        (1640, 0xfeef04bd),
        (1648, 65538),
        (1652, 196612),
    ] {
        put(&mut b, i, x)
    }
    for (i, c) in "VS_VERSION_INFO".bytes().enumerate() {
        b[1606 + 2 * i] = c
    }
    b
}
#[test]
fn profile_isolation() {
    for (mode, cef, mask, expected) in [
        ("full", false, 0, 31), ("standard", true, 31, 0),
        ("custom", true, 5, 5), ("auto", true, 0, 24),
        ("auto", false, 31, 0),
    ] {
        let args = format!(r#"{{"mode":"{mode}","cef":{cef},"mask":{mask}}}"#);
        assert_eq!(request(9, &args), format!(r#"{{"flags":{expected}}}"#));
    }
    assert!(run(9, br#"{"mode":"custom","mask":32}"#, -1).is_err());
}
#[test]
fn manual_scan() {
    let d = Sandbox::new();
    let s = format!(r#"{{"path":{},"manual":true}}"#, q(&d.0));
    assert!(request(3, &s).contains(r#""games":[]"#));
    fs::write(d.0.join("d3d11cube.exe"), b"MZ").unwrap();
    assert!(request(3, &s).contains("d3d11cube.exe"));
    fs::create_dir(d.0.join("launcher")).unwrap();
    fs::write(d.0.join("launcher/Setup.EXE"), []).unwrap();
    let result = request(3, &s);
    assert!(result.contains("launcher/Setup.EXE") && result.contains("d3d11cube.exe"));
}
#[test]
fn root_launcher_scan() {
    let d = Sandbox::new();
    let s = format!(r#"{{"path":{}}}"#, q(&d.0));
    let pe = fixture(64);
    fs::write(d.0.join("Launcher.EXE"), &pe).unwrap();
    fs::write(d.0.join("uninstall.exe"), &pe).unwrap();
    fs::create_dir(d.0.join("auxiliary")).unwrap();
    fs::write(d.0.join("auxiliary/launcher.exe"), &pe).unwrap();
    let result = request(3, &s);
    assert!(result.contains("Launcher.EXE"));
    assert!(!result.contains("uninstall.exe") && !result.contains("auxiliary"));
    fs::write(d.0.join("Launcher.EXE"), vec![0u8; 20000]).unwrap();
    assert!(!request(3, &s).contains("Launcher.EXE"));
}
#[test]
fn scan_filters_assets_without_changing_inventory() {
    let d = Sandbox::new();
    for name in ["a", "a😀", "cache.exe.bin", "tools.Jar", "X.eXe"] {
        fs::write(d.0.join(name), b"MZ").unwrap();
    }
    fs::create_dir(d.0.join("assets.dat")).unwrap();
    fs::write(d.0.join("assets.dat/GaMe.ExE"), fixture(32)).unwrap();
    let p = q(&d.0);
    let auto = request(3, &format!(r#"{{"path":{p},"jars":true}}"#));
    assert!(auto.contains("assets.dat/GaMe.ExE") && auto.contains("tools.Jar"));
    assert!(!auto.contains("X.eXe") && !auto.contains("cache.exe.bin"));
    let manual = request(3, &format!(r#"{{"path":{p},"jars":true,"manual":true}}"#));
    assert!(manual.contains("X.eXe") && manual.contains("assets.dat/GaMe.ExE"));
    assert!(!manual.contains("tools.Jar") && !manual.contains("cache.exe.bin"));
    assert_eq!(request(8, &format!(r#"{{"path":{p}}}"#)), r#"{"bytes":20010,"files":6}"#);
}
#[test]
fn imports_across_windows_and_malformed_tail() {
    let d = Sandbox::new();
    let path = d.0.join("main.exe");
    let info = format!(r#"{{"path":{}}}"#, q(&path));
    let scan = format!(r#"{{"path":{}}}"#, q(&d.0));
    for bits in [32, 64] {
        let mut b = fixture(bits);
        let dir = 152 + if bits == 32 { 96 } else { 112 };
        put(&mut b, dir + 8, 3000);
        put(&mut b, dir + 12, 201 * 20);
        for i in 0..200 {
            let at = 9000 + i * 19;
            put(&mut b, 3012 + i * 20, at as u32);
            b[at..at + 9].copy_from_slice(b"plain.dll");
        }
        put(&mut b, 3012 + 199 * 20, 19990);
        b[19990..19999].copy_from_slice(b"D3D12.DlL");
        fs::write(&path, &b).unwrap();
        let result = request(1, &info);
        assert_eq!(result.matches("plain.dll").count(), 199);
        assert!(result.contains("D3D12.DlL"));
        assert!(request(3, &scan).contains(r#""score":64"#));
        // A valid graphics import followed by a bad descriptor still fails.
        put(&mut b, 3012 + 200 * 20, u32::MAX);
        fs::write(&path, &b).unwrap();
        assert!(run(1, info.as_bytes(), -1).is_err());
        assert!(!request(3, &scan).contains("main.exe"));
    }
}
#[test]
fn native_and_delay_import_refills() {
    let d = Sandbox::new();
    let path = d.0.join("refill.exe");
    let info = format!(r#"{{"path":{}}}"#, q(&path));
    for bits in [32, 64] {
        let mut b = fixture(bits);
        let dir = 152 + if bits == 32 { 96 } else { 112 };
        put(&mut b, dir - 4, 14);
        let image_base = if bits == 32 { 0x400000 } else { 0 };
        put(&mut b, 152 + 28, image_base);
        let mut expected = Vec::new();
        for (slot, table, stride, field) in [(1, 3000, 20, 12), (13, 6000, 32, 4)] {
            // Descriptor 102 straddles the native window. Delay descriptor 64
            // starts exactly at the next window. Both names cross byte 2048.
            let refill = 2048 / stride;
            put(&mut b, dir + slot * 8, table as u32);
            put(&mut b, dir + slot * 8 + 4, ((refill + 3) * stride) as u32);
            let mut names = Vec::new();
            for i in 0..=refill + 1 {
                let descriptor = table + i * stride;
                let at = if i == refill { 10000 + 2044 } else { 10000 };
                let name = if i == refill { "boundary.dll" } else { "base.dll" };
                b[at..at + name.len()].copy_from_slice(name.as_bytes());
                let mut addr = at as u32;
                if slot == 13 {
                    if bits == 32 {
                        addr += image_base;
                    } else {
                        put(&mut b, descriptor, 1);
                    }
                }
                put(&mut b, descriptor + field, addr);
                names.push(quote(name));
            }
            expected.push(names.join(","));
        }
        fs::write(&path, &b).unwrap();
        let lists = format!(r#""imports":[{}],"delayed":[{}]"#, expected[0], expected[1]);
        assert!(request(1, &info).contains(&lists));
        put(&mut b, 6000 + 2048, 2);
        fs::write(&path, &b).unwrap();
        assert!(request(1, &info).contains(r#""invalidDelayImports":true"#));
    }
}
#[test]
fn cancelled_delay_imports_propagate_without_resources() {
    let d = Sandbox::new();
    let path = d.0.join("delay.exe");
    let mut b = fixture(64);
    let dir = 152 + 112;
    put(&mut b, dir - 4, 14);
    put(&mut b, dir + 8, 0);
    put(&mut b, dir + 16, 0);
    put(&mut b, dir + 104, 3000);
    put(&mut b, dir + 108, 32);
    fs::write(&path, b).unwrap();
    let file = open(&path).unwrap();
    let job = Job::start(302).unwrap();
    let pe = pe::Pe::new(&file, &job).unwrap();
    cancel(302);
    assert!(matches!(pe.info("delay.exe"), Err(Error(4, _))));
}
#[test]
fn import_name_cannot_switch_mappings() {
    let d = Sandbox::new();
    let path = d.0.join("overlap.exe");
    let mut b = fixture(64);
    // Only the first four bytes map through the header. The overlapping
    // section maps the complete name RVA to a different file offset.
    put(&mut b, 212, 704);
    put(&mut b, 412, 1024);
    put(&mut b, 408, 18976);
    put(&mut b, 264 + 16, 0);
    fs::write(&path, b).unwrap();
    let info = format!(r#"{{"path":{}}}"#, q(&path));
    assert!(run(1, info.as_bytes(), -1).is_err());
}
#[test]
fn delayed_imports_are_not_required() {
    let d = Sandbox::new();
    let path = d.0.join("main.exe");
    let s = format!(r#"{{"path":{}}}"#, q(&path));
    for bits in [32,64] {
        let mut b = fixture(bits);
        let dir = 152 + if bits == 32 { 96 } else { 112 };
        put(&mut b, dir-4, 14);
        put(&mut b, dir+104, 3000);
        put(&mut b, dir+108, 64);
        put(&mut b, 3000, 1);
        put(&mut b, 3004, 3200);
        b[3200..3208].copy_from_slice(b"late.dll");
        fs::write(&path, &b).unwrap();
        assert!(request(1, &s).contains(r#""imports":["d3d11.dll"],"delayed":["late.dll"]"#));
        put(&mut b, 3004, u32::MAX);
        fs::write(&path, &b).unwrap();
        assert!(request(1, &s).contains(r#""invalidDelayImports":true"#));
    }
}
#[test]
fn metadata_and_scan() {
    let d = Sandbox::new();
    let path = d.0.join("main.exe");
    for bits in [32, 64] {
        fs::write(&path, fixture(bits)).unwrap();
        let s = format!(r#"{{"path":{}}}"#, q(&path));
        assert_eq!(
            request(1, &s),
            format!(
                r#"{{"name":"main.exe","version":"1.2.3.4","bits":{bits},"imports":["d3d11.dll"]}}"#
            )
        );
        assert!(request(2, &s).starts_with(r#"{"png":"iVBOR"#))
    }
    let mut arm = fixture(64);
    put(&mut arm, 132, 0x1aa64);
    put(&mut arm, 260, 15);
    put(&mut arm, 264 + 14 * 8, 512);
    let arm_path = d.0.join("arm.dll");
    fs::write(&arm_path, arm).unwrap();
    let info = request(1, &format!(r#"{{"path":{}}}"#, q(&arm_path)));
    assert!(info.contains(r#""arch":"arm64","clr":true"#));
    fs::remove_file(arm_path).unwrap();
    let jar = d.0.join("game.jar");
    fs::write(&jar, []).unwrap();
    assert!(request(3, &format!(r#"{{"path":{},"jars":true}}"#, q(&d.0))).contains("game.jar"));
    assert!(!request(3, &format!(r#"{{"path":{}}}"#, q(&d.0))).contains("game.jar"));
    fs::remove_file(jar).unwrap();
    fs::copy(&path, d.0.join("Setup.EXE")).unwrap();
    let mut other = fixture(64);
    other[700] = b'X';
    fs::write(d.0.join("other.exe"), other).unwrap();
    let s = format!(r#"{{"path":{}}}"#, q(&d.0));
    let games = request(3, &s);
    assert!(!games.contains("Setup"));
    assert!(games.find("main.exe").unwrap() < games.find("other.exe").unwrap());
    assert_eq!(request(8, &s), r#"{"bytes":60000,"files":3}"#);
}
#[test]
fn icons() {
    for bits in [1, 4, 8, 16, 24, 32] {
        let mut v = vec![0; 48 + if bits <= 8 { 4 << bits } else { 0 }];
        put(&mut v, 0, 40);
        put(&mut v, 4, 1);
        put(&mut v, 8, 2);
        put(&mut v, 12, 1 + (bits << 16));
        let mut png = icon::convert(v, 1, 1).unwrap();
        assert_eq!(icon::convert(png.clone(), 1, 1).unwrap(), png);
        png[20] ^= 1;
        assert!(icon::convert(png, 1, 1).is_err())
    }
    let mut large = vec![0; 40 + 256 * 256 * 4];
    for (i, x) in [(0, 40), (4, 256), (8, 512), (12, 0x200001)] {
        put(&mut large, i, x)
    }
    assert!(icon::convert(large, 256, 256).is_ok())
}
#[test]
fn sha_vectors() {
    let d = Sandbox::new();
    let p = d.0.join("a");
    for (v, sum) in [
        (
            vec![],
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        ),
        (
            b"abc".to_vec(),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        ),
        (
            vec![b'a'; 1000000],
            "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
        ),
    ] {
        fs::write(&p, v).unwrap();
        let s = format!(r#"{{"path":{},"sha256":"{sum}"}}"#, q(&p));
        assert!(request(7, &s).contains("\"match\":true"))
    }
}
#[test]
fn cancellation() {
    let j = Job::start(301).unwrap();
    assert!(Job::start(301).is_err());
    cancel(301);
    assert!(hash::transfer(&mut io::empty(), &mut io::sink(), 0, &j).is_err());
    drop(j);
    assert!(Job::start(301).unwrap().check().is_ok())
}
#[test]
fn json_validation() {
    assert_eq!(
        Args::parse(r#"{"name":"\ud83d\ude00"}"#)
            .unwrap()
            .string("name")
            .unwrap(),
        "😀"
    );
    for s in ["[1,]", "01", "1e+", "\"\\ud800\"", "\"\n\"", "[}", "{} x"] {
        assert!(json::valid(s).is_err())
    }
    assert!(Args::parse(r#"{"x":1,"x":2}"#).is_err());
    assert!(run(1, &vec![0; MAX + 1], -1).is_err());
    assert!(run(7, b"{}", -2).is_err())
}
#[test]
fn transaction() {
    let d = Sandbox::new();
    let book = d.0.join("library");
    let legacy = d.0.join("library.json");
    fs::write(&legacy, r#"{"game":null}"#).unwrap();
    let migrate = format!(r#"{{"path":{},"legacy":{}}}"#, q(&book), q(&legacy));
    assert!(request(4, &migrate).contains(r#""game":null"#));
    assert!(legacy.exists());
    for x in [1, 2] {
        request(4, &format!(r#"{{"path":{},"data":[{x}]}}"#, q(&book)));
    }
    let s = format!(r#"{{"path":{}}}"#, q(&book));
    assert!(request(4, &s).contains("[2]"));
    fs::write(&book, b"broken").unwrap();
    assert_eq!(request(4, &s), r#"{"data":[1],"recovered":true}"#);
    let root = d.0.join("src");
    let dest = d.0.join("save");
    let arch = d.0.join("a.vsave");
    fs::create_dir_all(root.join("sub")).unwrap();
    fs::create_dir(root.join("empty")).unwrap();
    fs::create_dir(&dest).unwrap();
    fs::write(dest.join("old"), b"old").unwrap();
    let file = "sub/cũ.dat";
    fs::write(root.join(file), vec![7; 65537]).unwrap();
    let pack = format!(r#"{{"path":{},"archive":{}}}"#, q(&root), q(&arch));
    request(5, &pack);
    let bytes = fs::read(&arch).unwrap();
    let restore = format!(r#"{{"path":{},"dest":{}}}"#, q(&arch), q(&dest));
    let mut broken = bytes.clone();
    broken[100] ^= 1;
    for bad in [
        broken,
        bytes[..bytes.len() - 1].to_vec(),
        [bytes.as_slice(), b"x"].concat(),
    ] {
        fs::write(&arch, bad).unwrap();
        assert!(run(6, restore.as_bytes(), -1).is_err());
        assert!(dest.join("old").exists())
    }
    fs::write(&arch, bytes).unwrap();
    let result = request(6, &restore);
    let backup = Args::parse(&result).unwrap().path("backup").unwrap();
    assert!(backup.join("old").exists());
    assert!(dest.join("empty").is_dir());
    assert_eq!(fs::read(dest.join(file)).unwrap(), vec![7; 65537]);
    assert_eq!(
        fs::metadata(root.join(file)).unwrap().modified().unwrap(),
        fs::metadata(dest.join(file)).unwrap().modified().unwrap()
    );
    #[cfg(unix)]
    {
        std::os::unix::fs::symlink(&dest, root.join("link")).unwrap();
        assert!(run(5, pack.as_bytes(), -1).is_err());
        assert_eq!(
            request(8, &format!(r#"{{"path":{}}}"#, q(&root))),
            r#"{"bytes":65537,"files":1}"#
        );
    }
}
#[test]
fn damaged_inputs() {
    let d = Sandbox::new();
    let path = d.0.join("bad");
    let mut seed = 0x56494749u32;
    let mut next = || {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        seed
    };
    let j = Job::start(0).unwrap();
    for i in 0..512 {
        let mut v = fixture(64);
        for _ in 0..8 {
            let p = next() as usize % 1700;
            v[p] = next() as u8
        }
        if i % 2 == 0 {
            v.truncate(next() as usize % 2048)
        }
        let _ = json::valid(&String::from_utf8_lossy(&v));
        let _ = icon::convert(v[..v.len().min(100)].to_vec(), 1, 1);
        fs::write(&path, v).unwrap();
        let f = File::open(&path).unwrap();
        if let Ok(pe) = pe::Pe::new(&f, &j) {
            let _ = pe.info("");
            let _ = icon::extract(&pe);
        }
    }
}

#[cfg(unix)]
#[test]
fn borrowed_fd() {
    use std::os::fd::AsRawFd;
    let d = Sandbox::new();
    let path = d.0.join("file");
    fs::write(&path, fixture(64)).unwrap();
    let mut f = File::open(&path).unwrap();
    let fd = f.as_raw_fd();
    assert!(run(1, b"{}", fd).is_ok());
    assert_eq!(f.stream_position().unwrap(), 0);
    assert!(run(7, b"{}", fd).is_ok());
    assert_eq!(f.metadata().unwrap().len(), 20000);
    assert!(run(7, b"{}", i32::MAX).is_err());
}

#[test]
fn interrupted_restore() {
    for after_second in [false, true] {
        let d = Sandbox::new();
        let dest = d.0.join("save");
        let bak = d.0.join("save.bak-123-0");
        let stage = d.0.join("save.tmp-123-0");
        let marker = d.0.join("save.restore");
        fs::create_dir(&dest).unwrap();
        fs::create_dir(&stage).unwrap();
        fs::write(dest.join("v"), "old").unwrap();
        fs::write(stage.join("v"), "new").unwrap();
        fs::write(&marker, "123-0").unwrap();
        fs::rename(&dest, &bak).unwrap();
        if after_second {
            fs::rename(&stage, &dest).unwrap();
        }
        let s = format!(r#"{{"dest":{},"recover":true}}"#, q(&dest));
        for _ in 0..2 {
            let job = Job::start(0).unwrap();
            store::restore(&Args::parse(&s).unwrap(), -1, &job).unwrap();
        }
        assert_eq!(fs::read(dest.join("v")).unwrap(), b"new");
        assert_eq!(fs::read(bak.join("v")).unwrap(), b"old");
        assert!(!marker.exists() && !stage.exists());
    }
}
