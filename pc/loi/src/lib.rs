use std::{
    fs::{self, File, OpenOptions},
    io::{self, Read, Seek, Write},
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        Mutex,
    },
    time::{Duration, Instant, SystemTime, UNIX_EPOCH},
};
mod hash;
mod icon;
mod jni;
mod json;
mod pe;
mod store;
use json::{quote, Args};
#[derive(Debug, Clone, Copy)]
struct Error(i32, &'static str);
type R<T> = Result<T, Error>;
const BAD: Error = Error(1, "Invalid input or corrupt file");
const LIMIT: Error = Error(3, "Limit exceeded");
const BUSY: Error = Error(5, "Busy or duplicate id");
const MAX: usize = 96 * 1024;
impl From<io::Error> for Error {
    fn from(_: io::Error) -> Self {
        Error(2, "I/O error")
    }
}
fn ensure(b: bool) -> R<()> {
    if b {
        Ok(())
    } else {
        Err(BAD)
    }
}
static IDS: Mutex<[i32; 32]> = Mutex::new([0; 32]);
static STOP: [AtomicBool; 32] = [const { AtomicBool::new(false) }; 32];
struct Job(usize);
impl Job {
    fn start(id: i32) -> R<Self> {
        ensure(id >= 0)?;
        let mut ids = IDS.lock().map_err(|_| BUSY)?;
        if id != 0 && ids.contains(&id) {
            return Err(BUSY);
        }
        let i = ids.iter().position(|&x| x == 0).ok_or(BUSY)?;
        STOP[i].store(false, Ordering::Release);
        ids[i] = if id == 0 { -1 } else { id };
        Ok(Self(i))
    }
    fn check(&self) -> R<()> {
        if STOP[self.0].load(Ordering::Acquire) {
            Err(Error(4, "Cancelled"))
        } else {
            Ok(())
        }
    }
}
impl Drop for Job {
    fn drop(&mut self) {
        if let Ok(mut ids) = IDS.lock() {
            ids[self.0] = 0
        }
    }
}
pub fn cancel(id: i32) {
    if id > 0 {
        if let Ok(ids) = IDS.lock() {
            if let Some(i) = ids.iter().position(|&x| x == id) {
                STOP[i].store(true, Ordering::Release)
            }
        }
    }
}
fn open(path: &Path) -> R<File> {
    let mut opts = OpenOptions::new();
    opts.read(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        // O_NOFOLLOW khác nhau trong asm/fcntl.h của arm64 và x86_64.
        let nofollow = if cfg!(target_arch = "aarch64") {
            0o100000
        } else {
            0o400000
        };
        opts.custom_flags(nofollow | 0o4000);
    }
    #[cfg(windows)]
    ensure(!fs::symlink_metadata(path)?.is_symlink())?;
    Ok(opts.open(path)?)
}
fn input(a: &Args, fd: i32) -> R<File> {
    let f = if fd == -1 {
        open(&a.path("path")?)?
    } else {
        #[cfg(unix)]
        {
            use std::os::fd::FromRawFd;
            extern "C" {
                fn fcntl(fd: i32, cmd: i32, ...) -> i32;
            }
            // F_DUPFD_CLOEXEC tạo bản riêng, không đóng fd của Java.
            let copy = unsafe { fcntl(fd, 1030, 0i32) };
            ensure(copy >= 0)?;
            unsafe { File::from_raw_fd(copy) }
        }
        #[cfg(not(unix))]
        return Err(BAD);
    };
    ensure(f.metadata()?.is_file())?;
    Ok(f)
}
static WRITE: Mutex<()> = Mutex::new(());
fn run(op: i32, data: &[u8], fd: i32) -> R<String> {
    if data.len() > MAX {
        return Err(LIMIT);
    }
    ensure(fd >= -1)?;
    let a = Args::parse(std::str::from_utf8(data).map_err(|_| BAD)?)?;
    let job = Job::start(a.raw("id").unwrap_or("0").parse().map_err(|_| BAD)?)?;
    match op {
        1 | 2 => {
            let f = input(&a, fd)?;
            let pe = pe::Pe::new(&f, &job)?;
            if op == 2 {
                return icon::extract(&pe);
            }
            let path = a.path("path").unwrap_or_default();
            let name = a.string("name").unwrap_or_else(|_| {
                path.file_name()
                    .and_then(|x| x.to_str())
                    .unwrap_or("")
                    .into()
            });
            pe.info(&name)
        }
        3 | 8 => {
            ensure(fd == -1)?;
            store::survey(
                &a.path("path")?,
                op == 3,
                a.raw("jars") == Some("true"),
                op == 3 && a.raw("manual") == Some("true"),
                &job,
            )
        }
        4..=6 => {
            let _guard = WRITE.try_lock().map_err(|_| BUSY)?;
            match op {
                4 => {
                    ensure(fd == -1)?;
                    store::ledger(&a, &job)
                }
                5 => store::pack(&a, fd, &job),
                _ => store::restore(&a, fd, &job),
            }
        }
        7 => {
            let mut f = input(&a, fd)?;
            f.rewind()?;
            let n = f.metadata()?.len();
            let h = hash::hex(&hash::transfer(&mut f, &mut io::sink(), n, &job)?);
            ensure(f.metadata()?.len() == n)?;
            let matched = if a.raw("sha256").is_some() {
                let want = a.string("sha256")?;
                ensure(want.len() == 64 && want.bytes().all(|x| x.is_ascii_hexdigit()))?;
                want.eq_ignore_ascii_case(&h).to_string()
            } else {
                "null".into()
            };
            Ok(format!(r#"{{"sha256":"{h}","match":{matched}}}"#))
        }
        9 => {
            ensure(fd == -1)?;
            let mode = a.string("mode")?;
            let custom = a.raw("mask").unwrap_or("0").parse::<u32>().map_err(|_| BAD)?;
            ensure(custom <= 31)?;
            let flags = match mode.as_str() {
                "standard" => 0,
                "full" => 31,
                "custom" => custom,
                "auto" => if a.raw("cef") == Some("true") { 24 } else { 0 },
                _ => return Err(BAD),
            };
            Ok(format!(r#"{{"flags":{flags}}}"#))
        }
        _ => Err(BAD),
    }
}
pub fn call(op: i32, data: &[u8], fd: i32) -> String {
    run(op, data, fd)
        .unwrap_or_else(|Error(code, t)| format!(r#"{{"error":{{"code":{code},"text":"{t}"}}}}"#))
}
#[cfg(test)]
mod tests;
