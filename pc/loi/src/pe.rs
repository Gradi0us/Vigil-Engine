use super::*;
pub fn word(b: &[u8], i: usize) -> R<u16> {
    Ok(u16::from_le_bytes(
        b.get(i..i + 2).ok_or(BAD)?.try_into().map_err(|_| BAD)?,
    ))
}
pub fn long(b: &[u8], i: usize) -> R<u32> {
    Ok(u32::from_le_bytes(
        b.get(i..i + 4).ok_or(BAD)?.try_into().map_err(|_| BAD)?,
    ))
}
fn read(f: &File, mut at: u64, mut b: &mut [u8]) -> R<()> {
    while !b.is_empty() {
        #[cfg(unix)]
        let n = {
            use std::os::unix::fs::FileExt;
            f.read_at(b, at)?
        };
        #[cfg(windows)]
        let n = {
            use std::os::windows::fs::FileExt;
            f.seek_read(b, at)?
        };
        ensure(n > 0)?;
        b = &mut b[n..];
        at += n as u64;
    }
    Ok(())
}
// Import descriptors and DLL names are two independent streams. Keep their
// read-ahead buffers local to this pass so interleaving them never evicts
// the descriptor table, and never retain data across files or scans.
struct Window {
    bytes: [u8; 2048],
    start: u64,
    end: u64,
}
impl Window {
    fn new() -> Self {
        Self { bytes: [0; 2048], start: 0, end: 0 }
    }
    fn get(&mut self, pe: &Pe, off: u64, n: usize) -> R<&[u8]> {
        ensure(n <= self.bytes.len() && off <= pe.len && n as u64 <= pe.len - off)?;
        if off < self.start || off + n as u64 > self.end {
            let size = (pe.len - off).min(self.bytes.len() as u64) as usize;
            read(pe.f, off, &mut self.bytes[..size])?;
            self.start = off;
            self.end = off + size as u64;
        }
        let i = (off - self.start) as usize;
        Ok(&self.bytes[i..i + n])
    }
}
pub struct Pe<'a> {
    f: &'a File,
    pub job: &'a Job,
    len: u64,
    bits: u8,
    arm64: bool,
    clr: bool,
    headers: u32,
    sections: Vec<u8>,
    dirs: [(u32, u32); 14],
    image_base: u64,
    pub dll: bool,
}
impl<'a> Pe<'a> {
    pub fn new(f: &'a File, job: &'a Job) -> R<Self> {
        let len = f.metadata()?.len();
        let mut dos = [0; 64];
        read(f, 0, &mut dos)?;
        ensure(&dos[..2] == b"MZ")?;
        let at = long(&dos, 60)? as u64;
        ensure(at >= 64)?;
        let mut coff = [0; 24];
        read(f, at, &mut coff)?;
        ensure(&coff[..4] == b"PE\0\0")?;
        let count = word(&coff, 6)? as usize;
        let size = word(&coff, 20)? as usize;
        ensure((1..=96).contains(&count) && size <= 4096)?;
        let mut opt = vec![0; size];
        read(f, at + 24, &mut opt)?;
        let (bits, start) = match word(&opt, 0)? {
            0x10b => (32, 96),
            0x20b => (64, 112),
            _ => return Err(BAD),
        };
        let mut dirs = [(0, 0); 14];
        let num = long(&opt, start - 4)? as usize;
        ensure(num <= (size - start) / 8)?;
        for (i, d) in dirs.iter_mut().enumerate().take(num) {
            *d = (long(&opt, start + 8 * i)?, long(&opt, start + 8 * i + 4)?)
        }
        let headers = long(&opt, 60)?;
        let mut sections = vec![0; count * 40];
        read(f, at + 24 + size as u64, &mut sections)?;
        for s in sections.as_chunks::<40>().0 {
            ensure(long(s, 20)? as u64 + long(s, 16)? as u64 <= len)?
        }
        Ok(Self {
            f,
            job,
            len,
            bits,
            arm64: word(&coff, 4)? == 0xaa64,
            clr: num > 14 && long(&opt, start + 8 * 14)? != 0,
            headers,
            sections,
            dirs,
            image_base: if bits == 32 { long(&opt, 28)? as u64 } else {
                u64::from_le_bytes(opt[24..32].try_into().map_err(|_| BAD)?)
            },
            dll: word(&coff, 22)? & 0x2000 != 0,
        })
    }
    fn offset(&self, r: u32, n: usize) -> R<u64> {
        ensure(r as u64 + n as u64 <= 1 << 32)?;
        if (r as u64 + n as u64) <= self.headers as u64 && r as u64 + n as u64 <= self.len {
            return Ok(r as u64);
        }
        for s in self.sections.as_chunks::<40>().0 {
            if let Some(d) = r.checked_sub(long(s, 12)?) {
                if d as u64 + n as u64 <= long(s, 16)? as u64 {
                    return Ok(long(s, 20)? as u64 + d as u64);
                }
            }
        }
        Err(BAD)
    }
    pub fn bytes(&self, r: u32, n: usize) -> R<Vec<u8>> {
        self.job.check()?;
        if n > 300000 {
            return Err(LIMIT);
        }
        let off = self.offset(r, n)?;
        let mut v = vec![0; n];
        read(self.f, off, &mut v)?;
        Ok(v)
    }
    pub fn imports_graphics(&self) -> R<bool> {
        let mut graphics = false;
        // Even after a match, validate the remainder and the terminator.
        self.visit_imports(false, |name| {
            if !graphics {
                graphics = [
                    "d3d8.dll", "d3d9.dll", "d3d10.dll", "d3d11.dll", "d3d12.dll",
                    "dxgi.dll", "opengl32.dll", "vulkan-1.dll",
                ].iter().any(|dll| name.eq_ignore_ascii_case(dll));
            }
        })?;
        Ok(graphics)
    }
    fn import_names(&self, delayed: bool) -> R<Vec<String>> {
        let mut out = vec![];
        self.visit_imports(delayed, |name| out.push(name.to_owned()))?;
        Ok(out)
    }
    fn visit_imports(&self, delayed: bool, mut visit: impl FnMut(&str)) -> R<()> {
        let (base, len) = self.dirs[if delayed { 13 } else { 1 }];
        let stride = if delayed { 32 } else { 20 };
        if base == 0 {
            return Ok(());
        }
        let mut descriptors = Window::new();
        let mut names = Window::new();
        let mut total = 0;
        ensure(len >= stride)?;
        for i in 0..(len / stride).min(512) {
            self.job.check()?;
            let off = self.offset(base.checked_add(i * stride).ok_or(BAD)?, stride as usize)?;
            let b = descriptors.get(self, off, stride as usize)?;
            if b.iter().all(|&x| x == 0) {
                return Ok(());
            }
            let mut r = long(b, if delayed { 4 } else { 12 })?;
            if delayed {
                let attrs = long(b, 0)?;
                ensure(attrs <= 1)?;
                if attrs == 0 {
                    r = (r as u64).checked_sub(self.image_base).ok_or(BAD)?
                        .try_into().map_err(|_| BAD)?;
                }
            }
            ensure(r != 0)?;
            let off = self.offset(r, 1)?;
            let n = (self.len - off).min(256) as usize;
            let buf = names.get(self, off, n)?;
            let k = buf.iter().position(|&x| x == 0).ok_or(BAD)?;
            // The full name must map to the same bytes as its first character.
            ensure(self.offset(r, k + 1)? == off)?;
            ensure(k > 0 && buf[..k].iter().all(|x| x.is_ascii_graphic() || *x == 32))?;
            total += k;
            if total > 32768 {
                return Err(LIMIT);
            }
            visit(std::str::from_utf8(&buf[..k]).map_err(|_| BAD)?);
        }
        Err(LIMIT)
    }
    fn res(&self, d: u32, n: usize) -> R<Vec<u8>> {
        let (r, size) = self.dirs[2];
        ensure(r != 0 && d as u64 + n as u64 <= size as u64)?;
        self.bytes(r.checked_add(d).ok_or(BAD)?, n)
    }
    fn entries(&self, d: u32) -> R<Vec<(u32, u32)>> {
        let b = self.res(d, 16)?;
        let n = word(&b, 12)? as usize + word(&b, 14)? as usize;
        if n > 1024 {
            return Err(LIMIT);
        }
        let raw = self.res(d.checked_add(16).ok_or(BAD)?, 8 * n)?;
        raw.as_chunks::<8>()
            .0
            .iter()
            .map(|x| Ok((long(x, 0)?, long(x, 4)?)))
            .collect()
    }
    pub fn resources(&self, kind: u32) -> R<Vec<(u32, u32, usize)>> {
        let mut out = vec![];
        if self.dirs[2].0 == 0 {
            return Ok(out);
        }
        let Some((_, d)) = self.entries(0)?.into_iter().find(|x| x.0 == kind) else {
            return Ok(out);
        };
        ensure(d >> 31 == 1)?;
        for (id, sub) in self.entries(d & 0x7fffffff)? {
            ensure(sub >> 31 == 1)?;
            let langs = self.entries(sub & 0x7fffffff)?;
            let &(_, leaf) = langs.first().ok_or(BAD)?;
            ensure(leaf >> 31 == 0)?;
            let data = self.res(leaf, 16)?;
            out.push((id, long(&data, 0)?, long(&data, 4)? as usize));
            if kind == 16 {
                break;
            }
        }
        Ok(out)
    }
    fn version(&self) -> R<String> {
        let Some(&(_, r, n)) = self.resources(16)?.first() else {
            return Ok(String::new());
        };
        let v = self.bytes(r, n.min(92))?;
        ensure(word(&v, 0)? as usize <= n && word(&v, 2)? >= 52 && long(&v, 40)? == 0xfeef04bd)?;
        for (i, c) in "VS_VERSION_INFO\0".encode_utf16().enumerate() {
            ensure(word(&v, 6 + i * 2)? == c)?
        }
        Ok(format!(
            "{}.{}.{}.{}",
            word(&v, 50)?,
            word(&v, 48)?,
            word(&v, 54)?,
            word(&v, 52)?
        ))
    }
    pub fn info(&self, name: &str) -> R<String> {
        let imports = self
            .import_names(false)?
            .into_iter()
            .map(|x| quote(&x))
            .collect::<Vec<_>>()
            .join(",");
        let delayed = self.import_names(true);
        // Optional delay-import diagnostics must never hide job cancellation.
        self.job.check()?;
        let delayed = match delayed {
            Ok(v) if v.is_empty() => String::new(),
            Ok(v) => format!(r#","delayed":[{}]"#, v.iter().map(|x| quote(x)).collect::<Vec<_>>().join(",")),
            Err(_) => r#","invalidDelayImports":true"#.to_owned(),
        };
        Ok(format!(
            r#"{{"name":{},"version":{},"bits":{},"imports":[{}]{delayed}{}{}}}"#,
            quote(name),
            quote(&self.version()?),
            self.bits,
            imports,
            if self.arm64 { r#","arch":"arm64""# } else { "" },
            if self.clr { r#","clr":true"# } else { "" }
        ))
    }
}
