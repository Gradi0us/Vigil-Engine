use super::*;
use pe::{long, word, Pe};
const PNG: &[u8] = b"\x89PNG\r\n\x1a\n";
fn crc(data: &[u8]) -> u32 {
    let mut x = !0u32;
    for &b in data {
        x ^= b as u32;
        for _ in 0..8 {
            x = (x >> 1) ^ if x & 1 != 0 { 0xedb88320 } else { 0 }
        }
    }
    !x
}
fn be(b: &[u8]) -> u32 {
    u32::from_be_bytes([b[0], b[1], b[2], b[3]])
}
fn check_png(v: &[u8], w: usize, h: usize) -> R<()> {
    let mut p = 8;
    let mut data = false;
    for _ in 0..1024 {
        let hdr = v.get(p..p + 8).ok_or(BAD)?;
        let n = be(hdr) as usize;
        let tag = &hdr[4..];
        let end = p + 8 + n;
        let sum = v.get(end..end + 4).ok_or(BAD)?;
        ensure(crc(&v[p + 4..end]) == be(sum))?;
        if p == 8 {
            ensure(
                tag == b"IHDR"
                    && n == 13
                    && be(&v[16..]) as usize == w
                    && be(&v[20..]) as usize == h,
            )?
        } else {
            ensure(tag != b"IHDR")?
        }
        if tag == b"IDAT" {
            data = true
        }
        if tag == b"IEND" {
            return ensure(data && n == 0 && end + 4 == v.len());
        }
        p = end + 4
    }
    Err(LIMIT)
}
fn chunk(v: &mut Vec<u8>, tag: &[u8], data: &[u8]) {
    v.extend((data.len() as u32).to_be_bytes());
    let i = v.len();
    v.extend(tag);
    v.extend(data);
    v.extend(crc(&v[i..]).to_be_bytes())
}
pub(super) fn convert(v: Vec<u8>, w: usize, h: usize) -> R<Vec<u8>> {
    ensure((1..=256).contains(&w) && (1..=256).contains(&h))?;
    if v.starts_with(PNG) {
        check_png(&v, w, h)?;
        return Ok(v);
    }
    let start = long(&v, 0)? as usize;
    let bpp = word(&v, 14)? as usize;
    ensure(
        matches!(start, 40 | 52 | 56 | 108 | 124)
            && long(&v, 4)? as usize == w
            && word(&v, 12)? == 1
            && matches!(bpp, 1 | 4 | 8 | 16 | 24 | 32)
            && long(&v, 16)? == 0,
    )?;
    let height = long(&v, 8)? as i32;
    ensure(height.unsigned_abs() as usize == h * 2)?;
    let mut colors = long(&v, 32)? as usize;
    if colors == 0 && bpp <= 8 {
        colors = 1 << bpp
    }
    ensure(colors <= 256)?;
    let offset = start + colors * 4;
    let stride = (w * bpp).div_ceil(32) * 4;
    let ms = w.div_ceil(32) * 4;
    let mask = offset + stride * h;
    ensure(v.len() >= mask + ms * h || (bpp == 32 && v.len() == mask))?;
    let alpha = bpp == 32 && v[offset..mask].as_chunks::<4>().0.iter().any(|p| p[3] != 0);
    let mut z = Vec::with_capacity(6 + (w * 4 + 6) * h);
    z.extend([120, 1]);
    let (mut a, mut b) = (1u32, 0u32);
    for y in 0..h {
        let row = if height > 0 { h - 1 - y } else { y };
        let line = &v[offset + stride * row..][..stride];
        let n = (w * 4 + 1) as u16;
        z.push((y + 1 == h) as u8);
        z.extend(n.to_le_bytes());
        z.extend((!n).to_le_bytes());
        z.push(0);
        for x in 0..w {
            let opacity = if alpha {
                line[4 * x + 3]
            } else if v.len() > mask && v[mask + ms * row + x / 8] & (128 >> (x % 8)) != 0 {
                0
            } else {
                255
            };
            if bpp == 16 {
                let c = word(line, x * 2)?;
                for shift in [10, 5, 0] {
                    z.push((((c >> shift) & 31u16) * 255 / 31) as u8)
                }
            } else {
                let px = if bpp <= 8 {
                    let idx =
                        (line[x * bpp / 8] as usize >> (8 - bpp - x * bpp % 8)) & ((1 << bpp) - 1);
                    ensure(idx < colors)?;
                    &v[start + 4 * idx..]
                } else {
                    &line[x * bpp / 8..]
                };
                z.extend([px[2], px[1], px[0]])
            }
            z.push(opacity)
        }
        for &x in &z[z.len() - n as usize..] {
            a = (a + x as u32) % 65521;
            b = (b + a) % 65521
        }
    }
    drop(v);
    z.extend(((b << 16) | a).to_be_bytes());
    let mut png = Vec::with_capacity(z.len() + 57);
    png.extend(PNG);
    let mut hdr = vec![];
    hdr.extend((w as u32).to_be_bytes());
    hdr.extend((h as u32).to_be_bytes());
    hdr.extend([8, 6, 0, 0, 0]);
    chunk(&mut png, b"IHDR", &hdr);
    chunk(&mut png, b"IDAT", &z);
    chunk(&mut png, b"IEND", &[]);
    Ok(png)
}
fn encode(v: &[u8]) -> String {
    let table = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut s = String::with_capacity(16 + v.len().div_ceil(3) * 4);
    s.push_str("{\"png\":\"");
    for c in v.chunks(3) {
        let mut x = 0u32;
        for &b in c {
            x = x * 256 + b as u32
        }
        x <<= (3 - c.len()) * 8;
        for i in 0..4 {
            s.push(if i > c.len() {
                '='
            } else {
                table[((x >> (18 - i * 6)) & 63) as usize] as char
            })
        }
    }
    s.push_str("\"}");
    s
}
pub fn extract(pe: &Pe) -> R<String> {
    let icons = pe.resources(3)?;
    let mut best = None;
    let mut count = 0;
    for (_, r, n) in pe.resources(14)? {
        if n > 6 + 14 * 1024 {
            return Err(LIMIT);
        }
        let group = pe.bytes(r, n)?;
        ensure(long(&group, 0)? == 65536)?;
        let k = word(&group, 4)? as usize;
        ensure(n >= 6 + 14 * k)?;
        count += k;
        if count > 4096 {
            return Err(LIMIT);
        }
        // Ghép các mục ICO bằng ID tài nguyên, chỉ đọc ảnh thắng để hạn chế RAM.
        for e in group[6..].as_chunks::<14>().0.iter().take(k) {
            let dim = |x: u8| if x == 0 { 256usize } else { x as usize };
            let (w, h) = (dim(e[0]), dim(e[1]));
            let id = word(e, 12)? as u32;
            let &(_, at, len) = icons.iter().find(|x| x.0 == id).ok_or(BAD)?;
            ensure(long(e, 8)? as usize == len)?;
            best = best.max(Some((w * h, word(e, 6)?, w, h, at, len)))
        }
    }
    let (_, _, w, h, r, n) = best.ok_or(Error(6, "No icon"))?;
    drop(icons);
    let png = convert(pe.bytes(r, n)?, w, h)?;
    pe.job.check()?;
    Ok(encode(&png))
}
