// Chấm điểm tương thích: so đầu ra của Vigil với đáp án chạy trên Windows 11, từng dòng theo tên.
//   rustc -O --edition 2021 tests/compat/score.rs -o score
//   ./score <areas.tsv> <đáp án>/a <đáp án>/b <đầu ra Vigil> <báo cáo.md> <lệch.txt> [tiêu đề]
// Có tiêu đề: báo cáo riêng, con số đầu là tỉ lệ dòng đúng chứ không phải điểm có trọng số.
// Dòng nào hai lượt trên Windows đã khác nhau thì không tính (không ổn định).
use std::collections::{BTreeMap, HashMap, HashSet};
use std::fmt::Write as _;
use std::fs;
use std::path::{Path, PathBuf};

const X64_SHARE: f64 = 0.7;

/// (tên có đánh số lần lặp, dòng đã chuẩn hoá) theo thứ tự xuất hiện
fn parse(path: &Path) -> Vec<(String, String)> {
    let bytes = fs::read(path).unwrap_or_default();
    let text = String::from_utf8_lossy(&bytes);
    let mut seen: HashMap<String, u32> = HashMap::new();
    let mut out = Vec::new();
    for raw in text.lines() {
        let line = raw.trim_end();
        let (key, value) = if let Some(rest) = line.strip_prefix("#exit ") {
            let v = if rest == "00000000" { "0" } else if rest == "timeout" { "timeout" } else { "khác 0" };
            ("#exit".to_string(), v.to_string())
        } else if line.starts_with("#end ") {
            (line.to_string(), line.to_string())
        } else if line.starts_with('#') || line.is_empty() {
            continue;
        } else {
            let cut = [line.find(" = "), line.find(" :")].into_iter().flatten().min();
            match cut {
                Some(i) => (line[..i].to_string(), normalize(line)),
                None => continue,
            }
        };
        let n = seen.entry(key.clone()).or_insert(0);
        *n += 1;
        out.push((format!("{key}\u{1}{n}"), value));
    }
    out
}

/// Hàm xong việc mà có đặt lại mã lỗi 0 hay không thì chương trình không dựa vào.
fn normalize(line: &str) -> String {
    let mut s = line.to_string();
    if s.ends_with(" | 0") {
        s.truncate(s.len() - 1);
        s.push('-');
    }
    s.replace(" | 0 | ", " | - | ")
}

fn area_of(probe: &str, section: &str) -> String {
    let head = probe.split("__").next().unwrap_or(probe);
    if head == "dotnet" && probe != "dotnet__basic" {
        return "dotnet_lib".to_string(); // trọng số 0: báo riêng, không đổi cách tính điểm chung
    }
    if head != "that" {
        return head.to_string();
    }
    match section {
        "handles" | "sync" | "threads" | "memory" => "sync",
        "files" | "registry" => "files",
        "modules" => "loader",
        "window" | "gdi" => "input",
        "net" => "net",
        _ => "system",
    }
    .to_string()
}

#[derive(Default, Clone)]
struct Tally {
    pass: u64,
    total: u64,
}
impl Tally {
    fn pct(&self) -> f64 {
        if self.total == 0 { 0.0 } else { 100.0 * self.pass as f64 / self.total as f64 }
    }
}

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    if a.len() != 6 && a.len() != 7 {
        eprintln!("score <areas.tsv> <oracle-a> <oracle-b> <vigil> <report.md> <diff.txt> [title]");
        std::process::exit(2);
    }
    let weights: Vec<(String, f64, String)> = fs::read_to_string(&a[0])
        .expect("areas.tsv")
        .lines()
        .filter(|l| !l.starts_with('#') && !l.trim().is_empty())
        .map(|l| {
            let mut p = l.split('\t');
            (p.next().unwrap().to_string(), p.next().unwrap().parse().unwrap(), p.next().unwrap_or("").to_string())
        })
        .collect();

    let mut areas: BTreeMap<(String, String), Tally> = BTreeMap::new(); // (arch, khu)
    let mut probes: BTreeMap<(String, String), Tally> = BTreeMap::new(); // (arch, bộ dò)
    let mut diff = String::new();
    let mut unstable = 0u64;
    for arch in ["x64", "x86"] {
        let dir: PathBuf = Path::new(&a[1]).join(arch);
        let mut files: Vec<String> = match fs::read_dir(&dir) {
            Ok(r) => r.filter_map(|e| e.ok()).map(|e| e.file_name().to_string_lossy().into_owned()).filter(|n| n.ends_with(".txt")).collect(),
            Err(_) => continue,
        };
        files.sort();
        for file in files {
            let stem = &file[..file.len() - 4];
            let Some((probe, section)) = stem.split_once('.') else { continue };
            let want = parse(&dir.join(&file));
            if want.iter().any(|(k, v)| k.starts_with("#exit") && v == "timeout") {
                continue;
            }
            let again: HashMap<String, String> = parse(&Path::new(&a[2]).join(arch).join(&file)).into_iter().collect();
            let got: HashMap<String, String> = parse(&Path::new(&a[3]).join(arch).join(&file)).into_iter().collect();
            let area = area_of(probe, section);
            let mut shown = 0;
            let mut bad: HashSet<&str> = HashSet::new();
            for (key, value) in &want {
                if again.get(key) != Some(value) {
                    unstable += 1;
                    bad.insert(key);
                    continue;
                }
                let ok = got.get(key) == Some(value);
                for t in [areas.entry((arch.into(), area.clone())).or_default(), probes.entry((arch.into(), probe.into())).or_default()] {
                    t.total += 1;
                    t.pass += ok as u64;
                }
                if !ok && shown < 40 {
                    shown += 1;
                    let name = key.split('\u{1}').next().unwrap();
                    let _ = writeln!(diff, "[{arch} {probe} {section}] {name}\n  Windows: {value}\n  Vigil  : {}", got.get(key).map(String::as_str).unwrap_or("(không có)"));
                }
            }
        }
    }

    let score = |arch: &str| -> f64 {
        let (mut s, mut w) = (0.0, 0.0);
        for (name, weight, _) in &weights {
            if let Some(t) = areas.get(&(arch.to_string(), name.clone())) {
                s += weight * t.pct();
                w += weight;
            }
        }
        if w == 0.0 { 0.0 } else { s / w }
    };
    let (s64, s32) = (score("x64"), score("x86"));
    let has32 = areas.keys().any(|k| k.0 == "x86");
    let total = if has32 { X64_SHARE * s64 + (1.0 - X64_SHARE) * s32 } else { s64 };

    let mut r = String::new();
    if let Some(title) = a.get(6) {
        let sum = |arch: &str| areas.iter().filter(|(k, _)| arch.is_empty() || k.0 == arch).fold(Tally::default(), |s, (_, t)| Tally { pass: s.pass + t.pass, total: s.total + t.total });
        let cell = |t: Tally| format!("{:.1}% ({}/{} dòng)", t.pct(), t.pass, t.total);
        let _ = writeln!(r, "## {title}: {} | x64 {} | x86 {}\n", cell(sum("")), cell(sum("x64")), cell(sum("x86")));
    } else {
        let _ = writeln!(r, "## Điểm tương thích: {total:.1}% (x64 {s64:.1}%, x86 {s32:.1}%)\n");
    }
    let _ = writeln!(r, "{unstable} dòng bị loại vì hai lượt chạy trên Windows đã khác nhau.\n");
    let _ = writeln!(r, "| Khu | Trọng số | x64 | x86 |\n|---|---|---|---|");
    for (name, weight, _) in &weights {
        let cell = |arch: &str| match areas.get(&(arch.to_string(), name.clone())) {
            Some(t) => format!("{:.1}% ({}/{})", t.pct(), t.pass, t.total),
            None => "chưa đo".to_string(),
        };
        let _ = writeln!(r, "| {name} | {weight} | {} | {} |", cell("x64"), cell("x86"));
    }
    let _ = writeln!(r, "\n| Bộ dò | Kiến trúc | Đúng | Tổng | % |\n|---|---|---|---|---|");
    let mut list: Vec<_> = probes.iter().collect();
    list.sort_by_key(|(_, t)| std::cmp::Reverse(t.total - t.pass));
    for ((arch, probe), t) in list {
        let _ = writeln!(r, "| {probe} | {arch} | {} | {} | {:.1} |", t.pass, t.total, t.pct());
    }
    fs::write(&a[4], &r).expect("report");
    fs::write(&a[5], diff).expect("diff");
    print!("{}", r.split("\n| Bộ dò").next().unwrap_or(&r));
}
