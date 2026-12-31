use super::*;
use std::sync::atomic::AtomicU64;
const OK: &str = r#"{"ok":true}"#;
fn real(path: &Path) -> R<Option<fs::Metadata>> {
    match fs::symlink_metadata(path) {
        Ok(m) => {
            ensure(!m.is_symlink())?;
            Ok(Some(m))
        }
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(e) => Err(e.into()),
    }
}
fn parent(p: &Path) -> R<&Path> {
    ensure(p.file_name().is_some())?;
    let dir = p.parent().ok_or(BAD)?;
    Ok(if dir.as_os_str().is_empty() {
        Path::new(".")
    } else {
        dir
    })
}
fn sync(p: &Path) -> R<()> {
    #[cfg(unix)]
    File::open(parent(p)?)?.sync_all()?;
    #[cfg(windows)]
    let _ = p;
    Ok(())
}
fn sibling(p: &Path, s: &str) -> R<PathBuf> {
    let mut name = p.file_name().ok_or(BAD)?.to_owned();
    name.push(s);
    Ok(parent(p)?.join(name))
}
fn unique_id() -> R<String> {
    static NEXT: AtomicU64 = AtomicU64::new(0);
    let stamp = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_err(|_| BAD)?
        .as_nanos();
    Ok(format!("{stamp}-{}", NEXT.fetch_add(1, Ordering::Relaxed)))
}
struct Temp(PathBuf, bool);
impl Drop for Temp {
    fn drop(&mut self) {
        if self.0.as_os_str().is_empty() {
            return;
        }
        if self.1 {
            let _ = fs::remove_dir_all(&self.0);
        } else {
            let _ = fs::remove_file(&self.0);
        }
    }
}
impl Temp {
    fn commit(mut self, p: &Path) -> R<()> {
        fs::rename(&self.0, p)?;
        self.0.clear();
        sync(p)
    }
}
fn create(p: &Path) -> R<File> {
    let mut opts = OpenOptions::new();
    opts.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        opts.mode(0o600);
    }
    Ok(opts.open(p)?)
}
fn temp(p: &Path) -> R<(Temp, File)> {
    let path = sibling(p, &format!(".tmp-{}", unique_id()?))?;
    let f = create(&path)?;
    Ok((Temp(path, false), f))
}
fn digest(mut b: &[u8], j: &Job) -> R<[u8; 32]> {
    let n = b.len() as u64;
    hash::transfer(&mut b, &mut io::sink(), n, j)
}
fn load(p: &Path, j: &Job) -> R<String> {
    let mut f = open(p)?;
    let m = f.metadata()?;
    ensure(m.is_file() && (33..=MAX as u64 + 32).contains(&m.len()))?;
    let mut sum = [0; 32];
    f.read_exact(&mut sum)?;
    let mut v = vec![0; m.len() as usize - 32];
    f.read_exact(&mut v)?;
    ensure(digest(&v, j)? == sum)?;
    let s = String::from_utf8(v).map_err(|_| BAD)?;
    json::valid(&s)?;
    Ok(s)
}
fn write_book(p: &Path, s: &str, j: &Job) -> R<()> {
    let (t, mut f) = temp(p)?;
    f.write_all(&digest(s.as_bytes(), j)?)?;
    f.write_all(s.as_bytes())?;
    f.sync_all()?;
    drop(f);
    j.check()?;
    t.commit(p)
}
pub fn ledger(a: &Args, j: &Job) -> R<String> {
    let path = a.path("path")?;
    let bak = sibling(&path, ".bak")?;
    let exists = real(&path)?.is_some();
    let backup = real(&bak)?.is_some();
    let old = load(&path, j);
    j.check()?;
    if let Some(data) = a.raw("data") {
        if let Ok(v) = old {
            write_book(&bak, &v, j)?
        }
        write_book(&path, data, j)?;
        return Ok(OK.into());
    }
    let (s, recovered) = match old {
        Ok(v) => (v, false),
        Err(_) if !exists && !backup && a.raw("legacy").is_some() => {
            // Nhập một lần từ sổ JSON thuần. Không dùng nó thay cho sổ có checksum bị hỏng.
            let legacy = a.path("legacy")?;
            if let Some(meta) = real(&legacy)? {
                ensure(meta.is_file())?;
                if meta.len() > MAX as u64 {
                    return Err(LIMIT);
                }
                let mut data = String::new();
                open(&legacy)?
                    .take(MAX as u64 + 1)
                    .read_to_string(&mut data)?;
                ensure(data.len() <= MAX && data.trim_start().starts_with('{'))?;
                json::valid(&data)?;
                write_book(&path, &data, j)?;
                (data, false)
            } else {
                ("null".into(), false)
            }
        }
        Err(_) if !exists && !backup => ("null".into(), false),
        Err(_) => (load(&bak, j)?, true),
    };
    Ok(format!(r#"{{"data":{s},"recovered":{recovered}}}"#))
}
const DEPTH: usize = 10;
struct Walk<'a> {
    j: &'a Job,
    start: Instant,
    scan: bool,
    jars: bool,
    manual: bool,
    packing: bool,
    skipped: bool,
    count: u32,
}
fn skip(s: &str) -> bool {
    [
        "setup",
        "unins",
        "install",
        "redist",
        "crash",
        "launcher",
        "updater",
        "prereq",
        "diagnostic",
        "patcher",
        "reporter",
        "bootstrap",
        "vcredist",
    ]
    .iter()
    .any(|t| s.contains(t))
}
impl Walk<'_> {
    fn check(&self) -> R<()> {
        self.j.check()?;
        if self.scan && self.start.elapsed() >= Duration::from_secs(10) {
            return Err(LIMIT);
        }
        Ok(())
    }
    fn visit(
        &mut self,
        p: &Path,
        prefix: &str,
        depth: usize,
        cb: &mut impl FnMut(&str, &Path, Option<u64>) -> R<()>,
    ) -> R<()> {
        self.check()?;
        #[cfg(unix)]
        let (_handle, base) = {
            use std::os::fd::AsRawFd;
            // Giữ thư mục đã mở để tên cha bị thay giữa chừng không đổi gốc.
            let dir = open(p)?;
            ensure(dir.metadata()?.is_dir())?;
            let path = PathBuf::from(format!("/proc/self/fd/{}", dir.as_raw_fd()));
            (dir, path)
        };
        #[cfg(windows)]
        let base = {
            ensure(real(p)?.ok_or(BAD)?.is_dir())?;
            p.to_owned()
        };
        for item in fs::read_dir(base)? {
            self.check()?;
            self.count += 1;
            if self.count > if self.scan { 20000 } else { 200000 } {
                return Err(LIMIT);
            }
            let item = item?;
            let kind = item.file_type()?;
            if !kind.is_file() && !kind.is_dir() {
                if self.packing {
                    return Err(BAD);
                }
                continue;
            }
            let name = item.file_name().into_string().map_err(|_| BAD)?;
            if prefix.len() + name.len() > 1024 {
                return Err(LIMIT);
            }
            // Asset files dominate large installs. Check the suffix before building
            // paths or requesting metadata (often a separate FUSE/OTG operation).
            // Keep the traversal count, deadline and path limit above this filter.
            if self.scan && kind.is_file() {
                let suffix = name.as_bytes();
                let suffix = &suffix[suffix.len().saturating_sub(4)..];
                if !suffix.eq_ignore_ascii_case(b".exe")
                    && !(self.jars && suffix.eq_ignore_ascii_case(b".jar"))
                {
                    continue;
                }
            }
            // A selected install root can contain a required launcher alongside
            // the game. It must still pass the normal PE and DLL checks.
            let entry = depth == 0 && kind.is_file() && name.eq_ignore_ascii_case("launcher.exe");
            if self.scan && !self.manual && !entry && skip(&name.to_ascii_lowercase()) {
                continue;
            }
            let rel = format!("{prefix}{name}");
            if kind.is_dir() {
                if depth >= DEPTH {
                    if self.scan {
                        self.skipped = true;
                        continue;
                    }
                    return Err(LIMIT);
                }
                if self.packing {
                    cb(&rel, &item.path(), None)?;
                }
                self.visit(&item.path(), &format!("{rel}/"), depth + 1, cb)?
            } else {
                let m = item.metadata()?;
                ensure(m.is_file())?;
                cb(&rel, &item.path(), Some(m.len()))?
            }
        }
        Ok(())
    }
}
pub fn survey(p: &Path, scan: bool, jars: bool, manual: bool, j: &Job) -> R<String> {
    let mut walk = Walk {
        j,
        start: Instant::now(),
        scan,
        jars: jars && !manual,
        manual,
        packing: false,
        skipped: false,
        count: 0,
    };
    let (mut files, mut total) = (0u64, 0u64);
    let mut top = Vec::with_capacity(33);
    let mut top_manual = Vec::new();
    let mut more = false;
    let mut rank = |score: i32, rel: &str| {
        top.push((score, rel.to_owned()));
        top.sort_unstable_by(|a, b| b.0.cmp(&a.0).then(a.1.cmp(&b.1)));
        more |= top.len() > 32;
        top.truncate(32);
    };
    let res = walk.visit(p, "", 0, &mut |rel, path, size| {
        let size = size.ok_or(BAD)?;
        if !scan {
            files += 1;
            total = total.checked_add(size).ok_or(LIMIT)?;
            return Ok(());
        }
        if manual {
            if top_manual.len() >= 256 {
                return Err(LIMIT);
            }
            top_manual.push((0, rel.to_owned()));
            return Ok(());
        }
        if jars && rel.as_bytes()[rel.len() - 4..].eq_ignore_ascii_case(b".jar") {
            rank(0, rel);
            return Ok(());
        }
        if size < 16384 {
            return Ok(());
        }
        let Ok(f) = open(path) else { return Ok(()) };
        let Ok(pe) = pe::Pe::new(&f, j) else {
            return Ok(());
        };
        if pe.dll {
            return Ok(());
        }
        let Ok(graphics) = pe.imports_graphics() else {
            return j.check();
        };
        let score = (size.ilog2() as i32).min(30) + if graphics { 50 } else { 0 }
            - rel.matches('/').count() as i32;
        rank(score, rel);
        Ok(())
    });
    j.check()?;
    if !scan {
        res?;
        return Ok(format!(r#"{{"bytes":{total},"files":{files}}}"#));
    }
    if manual {
        top_manual.sort_unstable();
        top = top_manual;
    }
    let truncated = match res {
        Ok(()) => more || walk.skipped,
        Err(Error(3, _)) => true,
        Err(e) => return Err(e),
    };
    let capacity = 64 + top.iter().map(|(_, s)| 32 + s.len() * 6).sum::<usize>();
    let mut out = String::with_capacity(capacity);
    out.push_str(&format!(r#"{{"truncated":{truncated},"games":["#));
    for (i, (score, name)) in top.into_iter().enumerate() {
        if i != 0 {
            out.push(',')
        }
        out.push_str(&format!(r#"{{"path":{},"score":{score}}}"#, quote(&name)))
    }
    out.push_str("]}");
    Ok(out)
}
#[derive(Default)]
struct Names {
    parts: Vec<(usize, String, String, bool)>,
    bytes: usize,
}
impl Names {
    fn add(&mut self, name: &str, dir: bool) -> R<()> {
        ensure((1..=1024).contains(&name.len()) && !name.contains(['\\', ':', '\0']))?;
        let mut parent = 0;
        let mut parts = name.split('/').peekable();
        let mut depth = 0;
        while let Some(s) = parts.next() {
            depth += 1;
            let last = parts.peek().is_none();
            ensure(
                depth <= DEPTH + 1
                    && s.len() <= 255
                    && !s.is_empty()
                    && !s.ends_with(['.', ' '])
                    && !s.chars().any(char::is_control),
            )?;
            let lower = s.to_uppercase().to_lowercase();
            if let Some((i, (_, _, original, is_dir))) = self
                .parts
                .iter()
                .enumerate()
                .find(|(_, x)| x.0 == parent && x.1 == lower)
            {
                ensure(!last && *is_dir && original == s)?;
                parent = i + 1;
            } else {
                // Thư mục cha phải có khối khai báo trước các con.
                ensure(last)?;
                self.bytes += s.len() + lower.len();
                if self.bytes > 65536 || self.parts.len() >= 2048 {
                    return Err(LIMIT);
                }
                self.parts.push((parent, lower, s.into(), !last || dir));
                parent = self.parts.len()
            }
        }
        Ok(())
    }
}
const MAGIC: &[u8; 8] = b"VSAVE\0\x01\0";
fn archive(root: &Path, out: &mut File, j: &Job) -> R<()> {
    let mut names = Names::default();
    out.write_all(MAGIC)?;
    let mut walk = Walk {
        j,
        start: Instant::now(),
        scan: false,
        jars: false,
        manual: false,
        packing: true,
        skipped: false,
        count: 0,
    };
    walk.visit(root, "", 0, &mut |name, path, size| {
        names.add(name, size.is_none())?;
        // Bit cao của độ dài đánh dấu thư mục, kể cả thư mục rỗng.
        let Some(size) = size else {
            out.write_all(&(0x8000 | name.len() as u16).to_le_bytes())?;
            out.write_all(name.as_bytes())?;
            return Ok(());
        };
        let mut f = open(path)?;
        let m = f.metadata()?;
        ensure(m.is_file() && m.len() == size)?;
        let time = m.modified()?.duration_since(UNIX_EPOCH).map_err(|_| BAD)?;
        out.write_all(&(name.len() as u16).to_le_bytes())?;
        out.write_all(name.as_bytes())?;
        out.write_all(&size.to_le_bytes())?;
        out.write_all(&time.as_secs().to_le_bytes())?;
        out.write_all(&time.subsec_nanos().to_le_bytes())?;
        let sum = hash::transfer(&mut f, out, size, j)?;
        ensure(f.metadata()?.len() == size && f.metadata()?.modified()? == m.modified()?)?;
        out.write_all(&sum)?;
        Ok(())
    })?;
    j.check()?;
    out.write_all(&[0, 0])?;
    out.sync_all()?;
    Ok(())
}
pub fn pack(a: &Args, fd: i32, j: &Job) -> R<String> {
    let root = a.path("path")?;
    ensure(real(&root)?.ok_or(BAD)?.is_dir())?;
    if fd == -1 {
        let dest = a.path("archive")?;
        ensure(
            !parent(&dest)?
                .canonicalize()?
                .starts_with(root.canonicalize()?)
                && real(&dest)?.is_none_or(|x| x.is_file()),
        )?;
        let (t, mut out) = temp(&dest)?;
        archive(&root, &mut out, j)?;
        drop(out);
        j.check()?;
        t.commit(&dest)?
    } else {
        let mut out = input(a, fd)?;
        ensure(out.metadata()?.len() == 0)?;
        out.rewind()?;
        if let Err(e) = archive(&root, &mut out, j) {
            let _ = out.set_len(0);
            return Err(e);
        }
    }
    Ok(OK.into())
}
fn take<const N: usize>(f: &mut File) -> R<[u8; N]> {
    let mut bytes = [0; N];
    f.read_exact(&mut bytes)?;
    Ok(bytes)
}
fn unpack(f: &mut File, root: &Path, j: &Job) -> R<()> {
    let len = f.metadata()?.len();
    ensure(&take::<8>(f)? == MAGIC)?;
    let mut names = Names::default();
    loop {
        j.check()?;
        let tag = u16::from_le_bytes(take(f)?);
        if tag == 0 {
            return ensure(f.stream_position()? == len && f.metadata()?.len() == len);
        }
        let n = (tag & 0x7fff) as usize;
        ensure(n <= 1024)?;
        let mut bytes = vec![0; n];
        f.read_exact(&mut bytes)?;
        let name = std::str::from_utf8(&bytes).map_err(|_| BAD)?;
        let directory = tag & 0x8000 != 0;
        names.add(name, directory)?;
        if directory {
            let path = root.join(name);
            fs::create_dir(&path)?;
            sync(&path)?;
            continue;
        }
        let size = u64::from_le_bytes(take(f)?);
        let secs = u64::from_le_bytes(take(f)?);
        let nano = u32::from_le_bytes(take(f)?);
        ensure(
            nano < 1_000_000_000
                && size <= len.saturating_sub(f.stream_position()?).saturating_sub(34),
        )?;
        let time = UNIX_EPOCH
            .checked_add(Duration::new(secs, nano))
            .ok_or(BAD)?;
        let path = root.join(name);
        let mut out = create(&path)?;
        let sum = hash::transfer(f, &mut out, size, j)?;
        ensure(take::<32>(f)? == sum)?;
        out.set_modified(time)?;
        out.sync_all()?;
        sync(&path)?
    }
}
// Nhật ký chỉ chứa hậu tố số. Không dùng đường dẫn lấy từ nội dung tệp.
fn recover(dest: &Path) -> R<()> {
    let marker = sibling(dest, ".restore")?;
    let Some(meta) = real(&marker)? else {
        return Ok(());
    };
    ensure(meta.is_file() && meta.len() <= 96)?;
    let mut id = String::new();
    open(&marker)?.take(97).read_to_string(&mut id)?;
    ensure(!id.is_empty() && id.bytes().all(|b| b.is_ascii_digit() || b == b'-'))?;
    let stage = sibling(dest, &format!(".tmp-{id}"))?;
    let bak = sibling(dest, &format!(".bak-{id}"))?;
    if let Some(m) = real(dest)? {
        ensure(m.is_dir())?;
    } else {
        let source = if real(&stage)?.is_some_and(|m| m.is_dir()) {
            stage
        } else {
            bak
        };
        ensure(real(&source)?.ok_or(BAD)?.is_dir())?;
        fs::rename(source, dest)?;
    }
    sync(dest)?;
    fs::remove_file(marker)?;
    sync(dest)
}

pub fn restore(a: &Args, fd: i32, j: &Job) -> R<String> {
    let dest = a.path("dest")?;
    recover(&dest)?;
    if a.raw("recover") == Some("true") {
        return Ok(OK.into());
    }
    let exists = real(&dest)?
        .map(|x| ensure(x.is_dir()))
        .transpose()?
        .is_some();
    let mut f = input(a, fd)?;
    f.rewind()?;
    let id = unique_id()?;
    let path = sibling(&dest, &format!(".tmp-{id}"))?;
    let b = fs::DirBuilder::new();
    #[cfg(unix)]
    let b = {
        use std::os::unix::fs::DirBuilderExt;
        let mut builder = b;
        builder.mode(0o700);
        builder
    };
    b.create(&path)?;
    let mut t = Temp(path, true);
    unpack(&mut f, &t.0, j)?;
    drop(f);
    j.check()?;
    let bak = sibling(&dest, &format!(".bak-{id}"))?;
    ensure(real(&bak)?.is_none())?;
    let marker = sibling(&dest, ".restore")?;
    let (journal, mut file) = temp(&marker)?;
    file.write_all(id.as_bytes())?;
    file.sync_all()?;
    drop(file);
    journal.commit(&marker)?;
    if exists {
        fs::rename(&dest, &bak)?;
        sync(&dest)?;
    }
    if let Err(e) = fs::rename(&t.0, &dest) {
        if exists {
            fs::rename(&bak, &dest)?;
        }
        fs::remove_file(marker)?;
        return Err(e.into());
    }
    t.0.clear();
    sync(&dest)?;
    fs::remove_file(marker)?;
    sync(&dest)?;
    let backup = if exists {
        quote(bak.to_str().ok_or(BAD)?)
    } else {
        "null".into()
    };
    Ok(format!(r#"{{"ok":true,"backup":{backup}}}"#))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn survey_breaks_ties_by_path_at_the_result_limit() {
        let root = std::env::temp_dir().join(format!("vigil-survey-{}", unique_id().unwrap()));
        fs::create_dir(&root).unwrap();
        let dir = Temp(root, true);
        let job = Job::start(0).unwrap();
        let scan = || survey(&dir.0, true, true, false, &job).unwrap();
        fs::create_dir(dir.0.join("00-dir.jar")).unwrap();
        for name in ["00.jar.bak", "00.jaré", "😀ar", "00.ExE"] {
            fs::write(dir.0.join(name), []).unwrap();
        }
        #[cfg(unix)]
        std::os::unix::fs::symlink("00.ExE", dir.0.join("00-link.jar")).unwrap();

        for i in (1..=32).rev() {
            fs::write(dir.0.join(format!("{i:02}.JaR")), []).unwrap();
        }
        let expected = |first: usize, truncated: bool| {
            let games = (first..first + 32)
                .map(|i| format!(r#"{{"path":"{i:02}.JaR","score":0}}"#))
                .collect::<Vec<_>>()
                .join(",");
            format!(r#"{{"truncated":{truncated},"games":[{games}]}}"#)
        };
        assert_eq!(scan(), expected(1, false));
        fs::write(dir.0.join("00.JaR"), []).unwrap();
        assert_eq!(scan(), expected(0, true));
    }

    #[test]
    fn unsafe_names() {
        for bad in [
            "",
            "..",
            "../outside",
            "d/..",
            "/abs",
            "C:/x",
            "a\\b",
            "d//x",
            "a/./b",
            "a\0b",
            "a. ",
        ] {
            assert!(Names::default().add(bad, false).is_err(), "{bad:?}");
        }
        let mut names = Names::default();
        names.add("Thư", true).unwrap();
        names.add("Thư/Save", false).unwrap();
        for bad in ["Thư/Save", "Thư/sAVE", "thư/S", "Thư/Save/child", "THƯ"] {
            assert!(names.add(bad, false).is_err());
        }
    }
}
