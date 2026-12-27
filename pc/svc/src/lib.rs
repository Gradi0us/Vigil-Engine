//! Quyết định thuần. SCM giữ khóa, đồng hồ và tài nguyên hệ điều hành.
#![deny(unsafe_op_in_unsafe_fn)]

const MAX: usize = 256;

// Kích thước bản ghi registry trên đĩa. Chỉ truyền số qua FFI.
#[no_mangle]
pub extern "C" fn vsvc_reg_size(path: u32, name: u32, data: u32) -> u32 {
    28u32.checked_add(path)
        .and_then(|n| n.checked_add(name))
        .and_then(|n| n.checked_add(data))
        .filter(|&n| n <= 64 << 20)
        .unwrap_or(0)
}

#[test]
fn registry_lengths() {
    assert_eq!(vsvc_reg_size(0, 0, 0), 28);
    assert_eq!(vsvc_reg_size(4, 3, 1), 36);
    assert_eq!(vsvc_reg_size(0, 0, (64 << 20) - 28), 64 << 20);
    assert_eq!(vsvc_reg_size(1, 0, (64 << 20) - 28), 0);
    assert_eq!(vsvc_reg_size(u32::MAX, 1, 1), 0);
    assert_eq!(vsvc_reg_size(1, u32::MAX, 1), 0);
    assert_eq!(vsvc_reg_size(1, 1, u32::MAX), 0);
}

// Duyệt sâu không đệ quy. Mỗi hàng là tập chỉ số dịch vụ cần chạy trước.
fn plan(rows: &[[u64; 4]], out: &mut [u16]) -> u32 {
    let mut color = [0u8; MAX];
    let mut stack = [(0usize, 0usize); MAX];
    let mut written = 0;
    for root in 0..rows.len() {
        if color[root] != 0 {
            continue;
        }
        stack[0] = (root, 0);
        color[root] = 1;
        let mut depth = 1;
        while depth != 0 {
            let (v, next) = stack[depth - 1];
            let edge = (next..MAX).find(|&i| rows[v][i / 64] & (1u64 << (i % 64)) != 0);
            if let Some(i) = edge {
                if i >= rows.len() {
                    return 1075;
                }
                stack[depth - 1].1 = i + 1;
                match color[i] {
                    1 => return 1059,
                    0 => {
                        color[i] = 1;
                        stack[depth] = (i, 0);
                        depth += 1;
                    }
                    _ => {}
                }
            } else {
                out[written] = v as u16;
                written += 1;
                color[v] = 2;
                depth -= 1;
            }
        }
    }
    0
}

/// # Safety
/// C cấp hai vùng riêng còn sống, đủ n hàng và cap phần tử đầu ra.
#[no_mangle]
pub unsafe extern "C" fn vsvc_plan(rows: *const [u64; 4], n: u32, out: *mut u16, cap: u32) -> u32 {
    if n == 0
        || n > 256
        || cap < n
        || rows.is_null()
        || out.is_null()
        || !rows.is_aligned()
        || !out.is_aligned()
    {
        return 87;
    }
    let n = n as usize;
    let Some(end) = (rows as usize).checked_add(n * 32) else {
        return 87;
    };
    let Some(last) = (out as usize).checked_add(n * 2) else {
        return 87;
    };
    if (rows as usize) < last && (out as usize) < end {
        return 87;
    }
    // Đã kiểm cỡ, căn hàng và chồng lấn. Không giữ con trỏ sau cuộc gọi.
    unsafe {
        plan(
            std::slice::from_raw_parts(rows, n),
            std::slice::from_raw_parts_mut(out, n),
        )
    }
}

#[no_mangle]
pub extern "C" fn vsvc_transition(old: u32, new: u32) -> u32 {
    let allowed = [0u32, 0x06, 0x16, 0x0a, 0xda, 0xba, 0xda, 0xba];
    if !(1..=7).contains(&old) || !(1..=7).contains(&new) || allowed[old as usize] & (1 << new) == 0
    {
        13
    } else {
        0
    }
}

#[no_mangle]
pub extern "C" fn vsvc_start(mode: u32, delayed: u32, phase: u32) -> u32 {
    match (mode, phase) {
        (_, 3..) | (5.., _) => 87,
        (4, _) => 1058,
        (_, 0) => 0,
        (2, p) if p == 1 + u32::from(delayed != 0) => 0,
        _ => 1062,
    }
}

#[no_mangle]
pub extern "C" fn vsvc_notify(state: u32, mask: u32, deleted: u32) -> u32 {
    let bit = if (1..=7).contains(&state) {
        1 << (state - 1)
    } else {
        0
    };
    mask & (bit | if deleted != 0 { 512 } else { 0 })
}

// Chỉ số hành động bắt đầu từ 1. Hết danh sách thì dùng lại mục cuối.
#[no_mangle]
pub extern "C" fn vsvc_failure(previous: u32, elapsed_ms: u64, reset_sec: u32, count: u32) -> u64 {
    if count == 0 || count > 1024 {
        return 0;
    }
    let times = if reset_sec != u32::MAX && elapsed_ms >= u64::from(reset_sec) * 1000 {
        1
    } else {
        previous.saturating_add(1)
    };
    (u64::from(times) << 32) | u64::from(times.min(count))
}

#[no_mangle]
pub extern "C" fn vsvc_trigger(
    kind: u32,
    action: u32,
    event: u32,
    filter: u64,
    value: u64,
    state: u32,
    mode: u32,
) -> u32 {
    if kind == 0 || kind != event || (filter != 0 && filter != value) {
        return 0;
    }
    match (action, state) {
        (1, 1) if vsvc_start(mode, 0, 0) == 0 => 1,
        (2, 4 | 7) => 2,
        _ => 0,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn graph() {
        let mut r = [[0; 4]; 4];
        let mut out = [0; 4];
        r[0][0] = 6;
        r[1][0] = 8;
        r[2][0] = 8;
        assert_eq!(plan(&r, &mut out), 0);
        assert_eq!(out, [3, 1, 2, 0]);
        r[3][0] = 1;
        assert_eq!(plan(&r, &mut out), 1059);
        r[3][0] = 16;
        assert_eq!(plan(&r, &mut out), 1075);
    }
    #[test]
    fn full() {
        let mut r = [[0; 4]; 256];
        let mut out = [0; 256];
        for i in 1..256 {
            r[i - 1][i / 64] = 1 << (i % 64);
        }
        assert_eq!(plan(&r, &mut out), 0);
        assert_eq!(out[0], 255);
        r[255][0] = 1;
        assert_eq!(plan(&r, &mut out), 1059);
    }
    #[test]
    fn lifecycle() {
        for (a, b) in [
            (1, 2),
            (2, 4),
            (4, 6),
            (6, 7),
            (7, 5),
            (5, 4),
            (4, 3),
            (3, 1),
        ] {
            assert_eq!(vsvc_transition(a, b), 0);
        }
        assert_eq!(vsvc_transition(1, 4), 13);
        assert_eq!(vsvc_transition(3, 4), 13);
        assert_eq!(vsvc_start(2, 1, 1), 1062);
        assert_eq!(vsvc_start(2, 1, 2), 0);
        assert_eq!(vsvc_notify(7, 64, 0), 64);
        assert_eq!(vsvc_notify(4, 512, 1), 512);
        assert_eq!(vsvc_trigger(2, 1, 2, 7, 7, 1, 4), 0);
        assert_eq!(vsvc_trigger(2, 1, 2, 7, 7, 1, 3), 1);
        assert_eq!(vsvc_failure(4, 999, 1, 3), (5 << 32) | 3);
        assert_eq!(vsvc_failure(4, 1000, 1, 3), (1 << 32) | 1);
    }
}
