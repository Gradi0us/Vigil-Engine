fn main() {
    let mut a = std::env::args().skip(1);
    let op = a.next().and_then(|x| x.parse().ok()).unwrap_or(0);
    let json = a.next().unwrap_or_else(|| "{}".into());
    let fd = a.next().and_then(|x| x.parse().ok()).unwrap_or(-1);
    println!("{}", vigilpc::call(op, json.as_bytes(), fd));
}
