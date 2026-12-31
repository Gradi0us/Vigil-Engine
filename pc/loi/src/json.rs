use super::*;
use std::fmt::Write;
pub fn quote(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 2);
    out.push('"');
    for c in s.chars() {
        match c {
            '"' | '\\' => {
                out.push('\\');
                out.push(c)
            }
            '\0'..='\x1f' => {
                let _ = write!(out, "\\u{:04x}", c as u32);
            }
            _ => out.push(c),
        }
    }
    out.push('"');
    out
}
struct Parser<'a>(&'a str);
impl<'a> Parser<'a> {
    fn ws(&mut self) {
        self.0 = self.0.trim_start_matches([' ', '\r', '\n', '\t'])
    }
    fn take(&mut self, s: &str) -> bool {
        if let Some(t) = self.0.strip_prefix(s) {
            self.0 = t;
            true
        } else {
            false
        }
    }
    fn need(&mut self, s: &str) -> R<()> {
        ensure(self.take(s))
    }
    fn hex(&mut self) -> R<u32> {
        let h = self.0.get(..4).ok_or(BAD)?;
        ensure(h.bytes().all(|x| x.is_ascii_hexdigit()))?;
        self.0 = &self.0[4..];
        u32::from_str_radix(h, 16).map_err(|_| BAD)
    }
    fn string(&mut self) -> R<String> {
        self.need("\"")?;
        let mut s = String::new();
        loop {
            let c = self.0.chars().next().ok_or(BAD)?;
            self.0 = &self.0[c.len_utf8()..];
            match c {
                '"' => return Ok(s),
                '\\' => {
                    let b = *self.0.as_bytes().first().ok_or(BAD)?;
                    ensure(b.is_ascii())?;
                    self.0 = &self.0[1..];
                    s.push(match b {
                        b'"' | b'\\' | b'/' => b as char,
                        b'b' => '\x08',
                        b'f' => '\x0c',
                        b'n' => '\n',
                        b'r' => '\r',
                        b't' => '\t',
                        b'u' => {
                            let mut v = self.hex()?;
                            if (0xd800..=0xdbff).contains(&v) {
                                self.need("\\u")?;
                                let w = self.hex()?;
                                ensure((0xdc00..=0xdfff).contains(&w))?;
                                v = 65536 + (v - 0xd800) * 1024 + w - 0xdc00;
                            }
                            char::from_u32(v).ok_or(BAD)?
                        }
                        _ => return Err(BAD),
                    })
                }
                _ => {
                    ensure(c >= '\x20')?;
                    s.push(c)
                }
            }
        }
    }
    fn digits(&mut self) -> R<()> {
        let len = self.0.len();
        self.0 = self.0.trim_start_matches(|c: char| c.is_ascii_digit());
        ensure(len != self.0.len())
    }
    fn value(&mut self, d: u8) -> R<()> {
        ensure(d < 24)?;
        self.ws();
        let obj = self.take("{");
        if obj || self.take("[") {
            let end = if obj { "}" } else { "]" };
            self.ws();
            if self.take(end) {
                return Ok(());
            }
            loop {
                if obj {
                    self.string()?;
                    self.ws();
                    self.need(":")?
                }
                self.value(d + 1)?;
                self.ws();
                if self.take(end) {
                    return Ok(());
                }
                self.need(",")?;
                self.ws()
            }
        }
        if self.0.starts_with('"') {
            self.string()?;
        } else if !(self.take("true") || self.take("false") || self.take("null")) {
            self.take("-");
            if !self.take("0") {
                self.digits()?
            }
            if self.take(".") {
                self.digits()?
            }
            if self.take("e") || self.take("E") {
                if !self.take("+") {
                    self.take("-");
                }
                self.digits()?
            }
        }
        Ok(())
    }
}
pub fn valid(s: &str) -> R<()> {
    let mut p = Parser(s);
    p.value(0)?;
    p.ws();
    ensure(p.0.is_empty())
}
pub struct Args<'a>(Vec<(String, &'a str)>);
impl<'a> Args<'a> {
    pub fn parse(s: &'a str) -> R<Self> {
        let mut p = Parser(s);
        p.ws();
        p.need("{")?;
        p.ws();
        let mut a = Self(vec![]);
        if !p.take("}") {
            loop {
                let k = p.string()?;
                ensure(k.len() < 64 && a.0.len() < 32 && a.raw(&k).is_none())?;
                p.ws();
                p.need(":")?;
                p.ws();
                let start = p.0;
                p.value(0)?;
                a.0.push((k, &start[..start.len() - p.0.len()]));
                p.ws();
                if p.take("}") {
                    break;
                }
                p.need(",")?;
                p.ws()
            }
        }
        p.ws();
        ensure(p.0.is_empty())?;
        Ok(a)
    }
    pub fn raw(&self, k: &str) -> Option<&'a str> {
        self.0.iter().find(|x| x.0 == k).map(|x| x.1)
    }
    pub fn string(&self, k: &str) -> R<String> {
        let s = self.raw(k).ok_or(BAD)?;
        ensure(s.len() <= 4096)?;
        let t = Parser(s).string()?;
        ensure(!t.contains('\0') && !t.is_empty())?;
        Ok(t)
    }
    pub fn path(&self, k: &str) -> R<PathBuf> {
        let p = PathBuf::from(self.string(k)?);
        // Bỏ dấu / và /. cuối để O_NOFOLLOW luôn kiểm đúng mục cuối.
        Ok(p.components().collect())
    }
}
