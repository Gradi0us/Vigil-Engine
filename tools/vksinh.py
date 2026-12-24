#!/usr/bin/env python3
"""Sinh engine/nt_vk_gen.h từ vk.xml của Khronos.

    python3 tools/vksinh.py [--xml vk.xml] [--check kiem.c]

Đọc engine/nt_vk.c để biết hàm nào đã viết tay (dòng `VK(vkTen)`), kiểu và hằng nào nó dùng, rồi sinh:
  - kiểu, hằng, kiểu con trỏ hàm mà nt_vk.c nhắc tới;
  - một hàm C cho mỗi lệnh Vulkan còn lại: lấy tham số theo quy ước Win64, gọi thẳng xuống driver;
  - bảng tên lệnh, bảng phần mở rộng được phép báo cho chương trình, bảng cỡ struct theo sType.
Lệnh có dính cửa sổ (VkSurfaceKHR, VkSwapchainKHR) mà nt_vk.c chưa viết thì không sinh, và phần mở rộng
chứa nó bị giấu. Gặp kiểu tham số lạ thì dừng, không đoán.
--check: ghi một tệp C chỉ gồm _Static_assert để so cỡ struct tự tính với vulkan.h, dịch bằng cả ba trình biên dịch.
"""
import argparse, os, re, sys
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser()
ap.add_argument('--xml', default='/usr/share/vulkan/registry/vk.xml')
ap.add_argument('--src', default=os.path.join(ROOT, 'engine/nt_vk.c'))
ap.add_argument('--out', default=os.path.join(ROOT, 'engine/nt_vk_gen.h'))
ap.add_argument('--check')
opt = ap.parse_args()
reg = ET.parse(opt.xml).getroot()
src = open(opt.src, encoding='utf-8').read()

def ours(e, key='api'):
    a = e.get(key)
    return a is None or 'vulkan' in a.split(',')
def die(m): sys.exit('vksinh: ' + m)

# ---------------------------------------------------------------- bổ sung cho vk.xml cũ: tên lõi 1.4 là bí danh của tên cũ
ALIAS_14 = {
    'vkMapMemory2': 'vkMapMemory2KHR', 'vkUnmapMemory2': 'vkUnmapMemory2KHR', 'vkCmdBindIndexBuffer2': 'vkCmdBindIndexBuffer2KHR',
    'vkGetRenderingAreaGranularity': 'vkGetRenderingAreaGranularityKHR', 'vkGetDeviceImageSubresourceLayout': 'vkGetDeviceImageSubresourceLayoutKHR',
    'vkGetImageSubresourceLayout2': 'vkGetImageSubresourceLayout2KHR', 'vkCmdPushDescriptorSet': 'vkCmdPushDescriptorSetKHR',
    'vkCmdPushDescriptorSetWithTemplate': 'vkCmdPushDescriptorSetWithTemplateKHR', 'vkCmdBindDescriptorSets2': 'vkCmdBindDescriptorSets2KHR',
    'vkCmdPushConstants2': 'vkCmdPushConstants2KHR', 'vkCmdPushDescriptorSet2': 'vkCmdPushDescriptorSet2KHR',
    'vkCmdPushDescriptorSetWithTemplate2': 'vkCmdPushDescriptorSetWithTemplate2KHR', 'vkCopyMemoryToImage': 'vkCopyMemoryToImageEXT',
    'vkCopyImageToMemory': 'vkCopyImageToMemoryEXT', 'vkCopyImageToImage': 'vkCopyImageToImageEXT', 'vkTransitionImageLayout': 'vkTransitionImageLayoutEXT',
    'vkCmdSetLineStipple': 'vkCmdSetLineStippleEXT', 'vkCmdSetLineStippleKHR': 'vkCmdSetLineStippleEXT',
}
# Phần mở rộng ra sau vk.xml đang dùng. Chỉ ghi loại không thêm hàm, hoặc hàm đã có ở trên.
NEWER = ['VK_KHR_line_rasterization', 'VK_KHR_shader_subgroup_rotate', 'VK_KHR_shader_float_controls2', 'VK_KHR_shader_expect_assume', 'VK_KHR_load_store_op_none',
    'VK_KHR_index_type_uint8', 'VK_KHR_shader_maximal_reconvergence', 'VK_KHR_shader_quad_control', 'VK_KHR_compute_shader_derivatives', 'VK_KHR_maintenance7',
    'VK_KHR_maintenance8', 'VK_KHR_maintenance9', 'VK_KHR_shader_relaxed_extended_instruction', 'VK_EXT_legacy_vertex_attributes', 'VK_EXT_shader_replicated_composites',
    'VK_KHR_robustness2', 'VK_KHR_depth_clamp_zero_one', 'VK_KHR_unified_image_layouts', 'VK_EXT_shader_64bit_indexing', 'VK_KHR_shader_bfloat16', 'VK_EXT_shader_float8']
# Có thể chạy được nhưng không được báo: đồ của Linux, hoặc nằm quanh khung hình mà engine tự trình.
HIDE = {'VK_EXT_headless_surface', 'VK_LUNARG_direct_driver_loading', 'VK_KHR_incremental_present', 'VK_KHR_present_id', 'VK_KHR_present_wait', 'VK_EXT_surface_maintenance1', 'VK_KHR_surface_protected_capabilities',
    'VK_GOOGLE_surfaceless_query', 'VK_KHR_shared_presentable_image', 'VK_AMD_display_native_hdr', 'VK_KHR_external_memory_fd', 'VK_KHR_external_semaphore_fd',
    'VK_KHR_external_fence_fd', 'VK_EXT_external_memory_dma_buf', 'VK_EXT_image_drm_format_modifier', 'VK_EXT_physical_device_drm', 'VK_EXT_queue_family_foreign',
    'VK_EXT_device_memory_report', 'VK_KHR_portability_enumeration', 'VK_EXT_layer_settings', 'VK_EXT_swapchain_colorspace', 'VK_KHR_display_swapchain'}

# ---------------------------------------------------------------- kiểu
types = {}
for t in reg.findall('types/type'):
    n = t.get('name') or (t.find('name').text if t.find('name') is not None else None)
    if n and ours(t): types[n] = t
const = {}  # tên -> chuỗi giá trị
ext_const = {}
def enum_value(e, extnum=None):
    if e.get('alias'): return ('alias', e.get('alias'))
    if e.get('value') is not None: return e.get('value')
    if e.get('bitpos') is not None:
        b = int(e.get('bitpos')); return hex(1 << b) + ('ull' if b > 31 else '')
    if e.get('offset') is not None:
        v = 1000000000 + (int(e.get('extnumber') or extnum) - 1) * 1000 + int(e.get('offset'))
        return ('-' if e.get('dir') == '-' else '') + str(v)
    return None
enum64 = {g.get('name') for g in reg.findall('enums') if g.get('bitwidth') == '64'}
for g in reg.findall('enums'):
    for e in g.findall('enum'):
        if ours(e): const.setdefault(e.get('name'), enum_value(e))
features = [f for f in reg.findall('feature') if ours(f)]
exts = [x for x in reg.findall('extensions/extension') if 'vulkan' in x.get('supported', '').split(',')]
for x in features + exts:
    for e in x.iter('enum'):
        v = enum_value(e, x.get('number'))
        if v is not None and ours(e): const.setdefault(e.get('name'), v)
def cval(n, seen=0):
    v = const.get(n)
    if v is None: return None
    if isinstance(v, tuple): return cval(v[1])
    return v

BASIC = {'void': 1, 'char': 1, 'uint8_t': 1, 'int8_t': 1, 'uint16_t': 2, 'int16_t': 2, 'uint32_t': 4, 'int32_t': 4, 'int': 4, 'float': 4, 'double': 8, 'uint64_t': 8, 'int64_t': 8, 'size_t': 8}
# Kiểu của hệ thống khác, chỉ xuất hiện trong các phần không báo ra
OS = {'HANDLE': 8, 'HWND': 8, 'HINSTANCE': 8, 'HMONITOR': 8, 'LPCWSTR': 8, 'DWORD': 4}
def resolve(n):
    t = types.get(n)
    while t is not None and t.get('alias'): n = t.get('alias'); t = types.get(n)
    return n, t
layout_cache = {}
def layout(n):
    """(cỡ, căn) của một kiểu, None nếu không tính được"""
    n, t = resolve(n)
    if n in BASIC: return BASIC[n], BASIC[n]
    if n in OS: return OS[n], OS[n]
    if n in layout_cache: return layout_cache[n]
    if t is None: return None
    c = t.get('category')
    r = None
    if c in ('handle', 'funcpointer'): r = (8, 8)
    elif c == 'enum': r = (8, 8) if n in enum64 else (4, 4)
    elif c == 'bitmask': r = (8, 8) if t.find('type').text == 'VkFlags64' else (4, 4)
    elif c == 'basetype': r = layout(t.find('type').text) if t.find('type') is not None else None
    elif c in ('struct', 'union'):
        at = 0; al = 1; big = 0; bits = 0; ok = True
        for m in t.findall('member'):
            if not ours(m): continue
            txt = ''.join(x for x in member_text(m))
            ty = m.find('type').text
            ptr = '*' in txt
            l = (8, 8) if ptr else layout(ty)
            if not l: ok = False; break
            n_el = 1
            for d in re.findall(r'\[([^\]]+)\]', txt): n_el *= int(d) if d.isdigit() else int(cval(d).strip('()').rstrip('Uul'), 0)
            bf = re.search(r':\s*(\d+)', txt)
            if bf:
                w = int(bf.group(1))
                if bits and bits + w <= 32: bits += w; continue
                bits = w
            else: bits = 0
            at = (at + l[1] - 1) // l[1] * l[1]
            if c == 'struct': at += l[0] * n_el
            else: big = max(big, l[0] * n_el)
            al = max(al, l[1])
        if ok: s = at if c == 'struct' else big; r = ((s + al - 1) // al * al, al)
    layout_cache[n] = r
    return r
def member_text(m):
    if m.text: yield m.text
    for x in m:
        if x.tag != 'comment': yield ''.join(x.itertext())
        if x.tail: yield x.tail

def members(n):
    t = resolve(n)[1]
    return [m for m in t.findall('member') if ours(m)] if t is not None else []
wsi_cache = {}
def touches_window(n):
    """struct có chứa surface hay swapchain, kể cả qua con trỏ"""
    n = resolve(n)[0]
    if n in ('VkSurfaceKHR', 'VkSwapchainKHR'): return True
    if n in wsi_cache: return wsi_cache[n]
    wsi_cache[n] = False
    wsi_cache[n] = any(touches_window(m.find('type').text) for m in members(n))
    return wsi_cache[n]

# ---------------------------------------------------------------- lệnh
class Cmd: pass
cmds = {}
for e in reg.findall('commands/command'):
    if not ours(e): continue
    c = Cmd()
    if e.get('alias'): c.name = e.get('name'); c.alias = e.get('alias'); cmds[c.name] = c; continue
    c.name = e.find('proto/name').text; c.alias = None
    c.ret = e.find('proto/type').text
    c.par = []
    for p in e.findall('param'):
        if not ours(p): continue
        txt = ' '.join(''.join(member_text(p)).split())
        c.par.append((p.find('type').text, p.find('name').text, '*' in txt or '[' in txt, txt))
    cmds.setdefault(c.name, c)
for a, b in ALIAS_14.items():
    if a not in cmds and b in cmds: c = Cmd(); c.name = a; c.alias = b; cmds[a] = c
def real(c):
    while c.alias: c = cmds[c.alias]
    return c
PLATFORM_OK = {None, 'win32'}
wanted = {}  # tên lệnh -> phần sở hữu, đúng thứ tự
for f in features:
    for e in f.iter('command'):
        if ours(e): wanted.setdefault(e.get('name'), f.get('name'))
for x in exts:
    if x.get('platform') not in PLATFORM_OK or x.get('provisional') == 'true': continue
    for r in x.findall('require'):
        if ours(r):
            for e in r.findall('command'): wanted.setdefault(e.get('name'), x.get('name'))
for a in ALIAS_14: wanted.setdefault(a, 'VK_VERSION_1_4')

hand = set(re.findall(r'^(?:VK|SUBMIT)\((vk\w+)\)', src, re.M))
def level(c):
    t = real(c).par[0][0] if real(c).par else ''
    if real(c).name == 'vkGetInstanceProcAddr': return 0
    return 1 if t in ('VkInstance', 'VkPhysicalDevice') else 2 if t in ('VkDevice', 'VkQueue', 'VkCommandBuffer') else 0

def carg(i, p):
    ty, name, ptr, txt = p
    if ty == 'VkAllocationCallbacks': return 'const void *', '(const void *)NULL' # driver gọi từ luồng của nó, không được vào mã Windows
    if ptr: return 'u64', f'arg(c, {i})'
    n, t = resolve(ty)
    if n in ('float', 'double'): return n, f'arg{"f" if n == "float" else "d"}(c, {i})'
    l = layout(n)
    if not l or (t is not None and t.get('category') in ('struct', 'union', 'funcpointer')): die(f'kiểu tham số lạ: {txt}')
    if l[0] == 8: return 'u64', f'arg(c, {i})'
    k = {4: 'u32', 2: 'u16', 1: 'u8'}[l[0]]
    return k, f'({k})arg(c, {i})'
RET = {'void': None, 'VkResult': 'i32', 'VkBool32': 'u32', 'uint32_t': 'u32', 'uint64_t': 'u64', 'VkDeviceSize': 'u64', 'VkDeviceAddress': 'u64'}

offered, thunks, order = set(), [], []
for n in wanted:
    if n not in cmds: continue
    c = real(cmds[n])
    if n in hand: offered.add(n); order.append(n); continue
    if c.name in hand: die(f'{c.name} đã viết tay nhưng bí danh {n} thì chưa')
    if any(touches_window(p[0]) for p in c.par) or any(p[0] in OS for p in c.par): continue
    if any(m in ('VkDebugUtilsMessengerCreateInfoEXT', 'VkDebugReportCallbackCreateInfoEXT') for m in (p[0] for p in c.par)): die(f'{n} có callback, phải viết tay')
    if any(resolve(p[0])[1] is None and p[0] not in BASIC for p in c.par): continue
    a = [carg(i, p) for i, p in enumerate(c.par)]
    if c.ret not in RET: die(f'{n} trả về {c.ret}')
    r = RET[c.ret]
    call = f'(({r or "void"} (*)({", ".join(x[0] for x in a) or "void"}))FN({n}))({", ".join(x[1] for x in a)})'
    ret = 'u64 v = ' + ('(u32)' if r == 'i32' else '') + call if r else call
    thunks.append(f'static u64 t_{n}(Cpu *c) {{ {"(void)c; " if not a else ""}u64 fp = fp_enter(); {ret}; fp_leave(fp); return {"v" if r else "0"}; }}')
    offered.add(n); order.append(n)
missing_hand = hand - offered
if missing_hand: die('viết tay nhưng không có trong vk.xml: ' + ', '.join(sorted(missing_hand)))

ext_rows = []
for x in exts:
    n = x.get('name')
    need = [e.get('name') for r in x.findall('require') if ours(r) and not r.get('depends') for e in r.findall('command')]
    show = x.get('platform') is None and x.get('provisional') != 'true' and n not in HIDE and all(q in offered for q in need)
    if show: ext_rows.append((n, x.get('type')))
ext_rows += [(n, 'device') for n in NEWER if n not in {e[0] for e in ext_rows}]

# ---------------------------------------------------------------- phần mà nt_vk.c dùng tới
words = set(re.findall(r'\bVk\w+|\bVK_[A-Z0-9_]+[A-Za-z0-9_]*', src)) | {'VkResult'}
pfn = sorted(set(re.findall(r'\b(?:H|SUBMIT)\((vk\w+)\)', src)))
lines, done = [], set()
def emit(n):
    if n in done or n in BASIC: return
    done.add(n)
    if n in OS: lines.append(f'typedef u{8 * OS[n]} {n};'); return
    t = types.get(n)
    if t is None: die('kiểu lạ ' + n)
    if t.get('alias'): emit(t.get('alias')); lines.append(f'typedef {t.get("alias")} {n};'); return
    c = t.get('category')
    if c == 'handle' or c == 'funcpointer': lines.append(f'typedef u64 {n};')
    elif c in ('enum', 'bitmask', 'basetype'):
        l = layout(n); lines.append(f'typedef {"u64" if l[0] == 8 else "i32" if n == "VkResult" else "u32"} {n};')
    elif c in ('struct', 'union'):
        body = []
        for m in members(n):
            ty = m.find('type').text; txt = ' '.join(''.join(member_text(m)).split())
            if ty not in BASIC: 
                if '*' in txt and resolve(ty)[1] is not None and resolve(ty)[1].get('category') in ('struct', 'union') and resolve(ty)[0] not in needed:
                    txt = re.sub(r'\b(struct )?' + ty + r'\b', 'void', txt)  # con trỏ tới struct không ai đụng
                else: emit(ty)
            for d in re.findall(r'\[([A-Z]\w+)\]', txt): txt = txt.replace(d, cval(d).strip('()').rstrip('Uul'))
            body.append(txt + ';')
        lines.append(f'typedef {c} {n} {{ ' + ' '.join(body) + f' }} {n};')
        l = layout(n)
        if l: lines.append(f'_Static_assert(sizeof({n}) == {l[0]}, "{n}");')
needed = {resolve(w)[0] for w in words if w in types}
for q in pfn:
    if q not in cmds: die('không có lệnh ' + q)
    for p in real(cmds[q]).par:
        if p[0] in types: needed.add(resolve(p[0])[0])
for w in sorted(words):
    if w in types and types[w].get('category') != 'define': emit(w)
protos = []
for q in pfn:
    c = real(cmds[q]); a = []
    for ty, name, ptr, txt in c.par:
        if ty == 'VkAllocationCallbacks': a.append('const void *' + name); continue
        if ty not in BASIC: emit(ty)
        a.append(txt)
    if c.ret not in BASIC and c.ret != 'PFN_vkVoidFunction': emit(c.ret)
    protos.append(f'typedef {"void *" if c.ret == "PFN_vkVoidFunction" else c.ret} (*PFN_{q})({", ".join(a)});')
consts = []
for w in sorted(words):
    if w in types or w.startswith('VK_KHR_') or w in ('VK_ROWS',): continue
    v = cval(w)
    if v is None: continue
    consts.append(f'#define {w} {v}')

stypes = {}
listed = {t.get('name') for x in features + exts for r in x.findall('require') if ours(r) for t in r.findall('type')} # vk.xml còn chứa struct chỉ của Vulkan SC
for n, t in types.items():
    if t.get('category') != 'struct' or t.get('alias') or n not in listed: continue
    m = t.find("member[@values]")
    if m is None or m.find('name').text != 'sType': continue
    v, l = cval(m.get('values')), layout(n)
    if v and l: stypes[int(v)] = (l[0], n)

out = [f'// Tệp sinh ra bởi tools/vksinh.py từ vk.xml của Khronos (Apache-2.0 hoặc MIT), bản {re.search("VK_HEADER_VERSION</name> ([0-9]+)", open(opt.xml, encoding="utf-8").read()).group(1)}. Không sửa tay.',
       '#pragma once', '']
out += consts + [''] + lines + [''] + protos + ['']
out.append('enum { ' + ', '.join('C_' + n for n in order) + ', C_COUNT };')
out.append('// cấp: 0 không cần gì, 1 instance, 2 device')
out.append('static const struct { const char *name; u8 level; } vk_cmd[C_COUNT] = {')
out += [f'    {{ "{n}", {level(cmds[n])} }},' for n in order]
out.append('};')
out.append('static void *_Atomic vk_fn[C_COUNT];')
out.append('// phần mở rộng được phép báo cho chương trình')
out.append('static const struct { const char *name; bool device; } vk_ext[] = {')
out += [f'    {{ "{n}", {"true" if t == "device" else "false"} }},' for n, t in sorted(ext_rows)]
out.append('};')
out.append('// cỡ struct theo sType, xếp tăng dần')
out.append('static const struct { u32 type, size; } vk_struct[] = {')
row = [f'{{{k},{v[0]}}}' for k, v in sorted(stypes.items())]
out += ['    ' + ','.join(row[i:i + 8]) + ',' for i in range(0, len(row), 8)]
out.append('};')
out.append('#define FN(n) (atomic_load_explicit(&vk_fn[C_##n], memory_order_relaxed) ? atomic_load_explicit(&vk_fn[C_##n], memory_order_relaxed) : vk_need(C_##n))')
out.append('#define H(n) ((PFN_##n)FN(n))')
out.append('static void *vk_need(int k);')
out.append('static inline u64 fp_enter(void);')
out.append('static inline void fp_leave(u64 v);')
out += [f'static u64 h_{n}(Cpu *c);' for n in order if n in hand]
out += thunks
out.append('#define VK_ROWS \\')
out += [f'    {{ "vulkan-1", "{n}", {"h" if n in hand else "t"}_{n}, NULL }}, \\' for n in order]
out.append('')
open(opt.out, 'w', encoding='utf-8').write('\n'.join(out) + '\n')
skipped = [n for n in wanted if n in cmds and n not in offered]
print(f'{len(order)} lệnh ({len(hand)} viết tay), {len(ext_rows)} phần mở rộng, {len(stypes)} cỡ struct, bỏ {len(skipped)} lệnh dính cửa sổ hoặc của hệ khác')

if opt.check:
    g = ['#include <vulkan/vulkan.h>']
    for k, (s, n) in sorted(stypes.items()):
        x = [y for y in exts if any(t.get('name') == n for t in y.iter('type'))]
        if x and all(y.get('platform') or y.get('provisional') for y in x): continue
        g.append(f'_Static_assert(sizeof({n}) == {s}, "{n}");')
    open(opt.check, 'w').write('\n'.join(g) + '\n')
