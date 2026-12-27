use super::*;
use std::{ffi::c_void, ptr::null_mut};
type Obj = *mut c_void;
type Env = *const *const *const c_void;
type Length = unsafe extern "system" fn(Env, Obj) -> i32;
type New = unsafe extern "system" fn(Env, i32) -> Obj;
type Get = unsafe extern "system" fn(Env, Obj, i32, i32, *mut u8);
type Set = unsafe extern "system" fn(Env, Obj, i32, i32, *const u8);
type Exception = unsafe extern "system" fn(Env) -> u8;
// Các chỉ số cố định của bảng JNI. JVM giữ env và tham chiếu cục bộ suốt lời gọi.
#[no_mangle]
unsafe extern "system" fn Java_com_vigil_engine_Core_call(
    env: Env,
    this: Obj,
    op: i32,
    json: Obj,
    fd: i32,
) -> Obj {
    if env.is_null() || this.is_null() || (*env).is_null() {
        return null_mut();
    }
    macro_rules! slot {
        ($i:expr,$t:ty) => {{
            let p = *(*env).add($i);
            if p.is_null() {
                return null_mut();
            }
            std::mem::transmute::<*const c_void, $t>(p)
        }};
    }
    let len = slot!(171, Length);
    let new = slot!(176, New);
    let get = slot!(200, Get);
    let set = slot!(208, Set);
    let pending = slot!(228, Exception);
    if pending(env) != 0 {
        return null_mut();
    }
    let n = if json.is_null() { -1 } else { len(env, json) };
    if pending(env) != 0 {
        return null_mut();
    }
    let result = if !(0..=MAX as i32).contains(&n) {
        call(0, &[], -1)
    } else {
        let mut bytes = vec![0; n as usize];
        if n > 0 {
            get(env, json, 0, n, bytes.as_mut_ptr());
            if pending(env) != 0 {
                return null_mut();
            }
        }
        call(op, &bytes, fd)
    };
    if result.len() > 524288 {
        return null_mut();
    }
    let size = result.len() as i32;
    let out = new(env, size);
    if out.is_null() || pending(env) != 0 {
        return null_mut();
    }
    set(env, out, 0, size, result.as_ptr());
    if pending(env) != 0 {
        null_mut()
    } else {
        out
    }
}
#[no_mangle]
unsafe extern "system" fn Java_com_vigil_engine_Core_cancel(env: Env, this: Obj, id: i32) {
    if !env.is_null() && !(*env).is_null() && !this.is_null() {
        cancel(id)
    }
}
