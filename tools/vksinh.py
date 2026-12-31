#!/usr/bin/env python3
"""Sinh engine/nt_vk_gen.h từ vk.xml của Khronos.

    python3 tools/vksinh.py [--xml vk.xml] [--check kiem.c]

Đọc engine/nt_vk.c để biết hàm nào đã viết tay (dòng `VK(vkTen)`), kiểu và hằng nào nó dùng, rồi sinh:
  - kiểu, hằng, kiểu con trỏ hàm mà nt_vk.c nhắc tới;
  - một hàm C cho mỗi lệnh Vulkan còn lại: lấy tham số theo quy ước Win64, gọi thẳng xuống driver;
  - bảng tên lệnh, bảng phần mở rộng được phép báo cho chương trình, bảng cỡ struct theo sType.
Hàm lõi và hàm cửa sổ đứng tên dll "vulkan-1" như bộ nạp của Khronos; hàm mở rộng đứng tên giả "vkext", chỉ lấy được qua vkGet*ProcAddr.
Sinh thêm engine/nt_vk32_gen.h: bố cục struct và tham số của chương trình 32 bit, cho nt_wow_vk.c.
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
ap.add_argument('--out32', default=os.path.join(ROOT, 'engine/nt_vk32_gen.h'))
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
LOADER = {'VK_KHR_surface', 'VK_KHR_swapchain', 'VK_KHR_display', 'VK_KHR_display_swapchain', 'VK_KHR_win32_surface', 'VK_KHR_get_surface_capabilities2', 'VK_KHR_get_display_properties2'} # phần mở rộng mà vulkan-1.dll của Windows xuất hàm
def dll(n): return 'vulkan-1' if wanted[n].startswith('VK_VERSION') or wanted[n] in LOADER else 'vkext'
out += [f'    {{ "{dll(n)}", "{n}", {"h" if n in hand else "t"}_{n}, NULL }}, \\' for n in order]
out.append('')
open(opt.out, 'w', encoding='utf-8').write('\n'.join(out) + '\n')
skipped = [n for n in wanted if n in cmds and n not in offered]
print(f'{len(order)} lệnh ({len(hand)} viết tay), {len(ext_rows)} phần mở rộng, {len(stypes)} cỡ struct, bỏ {len(skipped)} lệnh dính cửa sổ hoặc của hệ khác')

# ---------------------------------------------------------------- chương trình 32 bit
# Chỉ con trỏ, size_t và đối tượng điều phối (VkDevice, VkQueue...) là 4 byte. uint64_t, double và các handle còn lại vẫn 8 byte, căn 8.
def disp(n): t = resolve(n)[1]; return t is not None and t.get('category') == 'handle' and t.find('type').text == 'VK_DEFINE_HANDLE'
def cat(n): t = resolve(n)[1]; return t.get('category') if t is not None else None
SMALL = {'size_t', 'HANDLE', 'HWND', 'HINSTANCE', 'HMONITOR', 'LPCWSTR'}
def count_of(txt):
    k = 1
    for d in re.findall(r'\[([^\]]+)\]', txt): k *= int(d) if d.isdigit() else int(cval(d).strip('()').rstrip('Uul'), 0)
    return k
def fields(n, b32):
    """[(tên, kiểu, chữ, chỗ, cỡ một phần tử, số phần tử)], cỡ, căn"""
    o, at, al, bits = [], 0, 1, 0
    for m in members(n):
        txt = ''.join(member_text(m)); ty = m.find('type').text; l = lay(ty, '*' in txt, b32); k = count_of(txt); bf = re.search(r':\s*(\d+)', txt)
        if bf:
            w = int(bf.group(1))
            if bits and bits + w <= 32: bits += w; continue
            bits = w
        else: bits = 0
        at = (at + l[1] - 1) // l[1] * l[1]; o.append((m, ty, txt, at, l[0], k)); at += l[0] * k; al = max(al, l[1])
    return o, (at + al - 1) // al * al, al
def lay(ty, ptr, b32):
    if not b32 and not ptr: return layout(ty)
    if ptr or ty in SMALL or disp(ty) or cat(ty) == 'funcpointer': return (4, 4) if b32 else (8, 8)
    if cat(ty) == 'struct': f = fields(resolve(ty)[0], True); return f[1], f[2]
    if cat(ty) == 'union':
        z = [(lay(m.find('type').text, '*' in ''.join(member_text(m)), True), count_of(''.join(member_text(m)))) for m in members(resolve(ty)[0])]; a = max(x[0][1] for x in z); return (max(x[0][0] * x[1] for x in z) + a - 1) // a * a, a
    return layout(ty)
flat_cache = {}
def flat(ty):
    """cùng bố cục ở hai bên và không chứa con trỏ: đưa thẳng xuống được"""
    ty = resolve(ty)[0]
    if ty in SMALL or disp(ty) or cat(ty) == 'funcpointer': return False
    if cat(ty) == 'union': return lay(ty, False, True) == layout(ty)
    if cat(ty) != 'struct': return True
    if ty not in flat_cache: flat_cache[ty] = all('*' not in ''.join(member_text(m)) and flat(m.find('type').text) for m in members(ty))
    return flat_cache[ty]
s_ix, s_rows, f_rows, bad32 = {}, [], [], set()
def length(m, by_name):
    """(cách đếm, số). 0: đúng số phần tử, 1: ô u32 cùng struct (hay tham số), 2: con trỏ tới u32, 4: ô u32 trong struct của tham số"""
    l = (m.get('len') or '').split(',')[0]
    if not l or l == 'null-terminated' or l == '1': return (0, 1, 0)
    if l in by_name: i, ptr = by_name[l]; return (2 if ptr else 1, i, 0)
    return None
def struct32(ty):
    ty = resolve(ty)[0]
    if ty in s_ix: return s_ix[ty]
    i = s_ix[ty] = len(s_rows); s_rows.append(None); a, z32, _ = fields(ty, True); b, z64, _ = fields(ty, False); rows = []
    by = {x[0].find('name').text: (x[3], '*' in x[2]) for x in a}; st = 0
    for x, y in zip(a, b):
        m, t, txt, o32, _, k = x; o64 = y[3]; stars = txt.count('*'); name = m.find('name').text; out_ = 0 if 'const' in txt else 128
        if name == 'sType' and m.get('values'): st = int(cval(m.get('values')) or 0)
        if name == 'pNext': rows.append((o32, o64, 'NEXT', 0, 0, 0, 0)); continue
        if not stars:
            if t in SMALL or t == 'size_t': kind = 'SIZE'
            elif disp(t): kind = 'DISP'
            elif cat(t) == 'funcpointer': kind = 'FN'
            elif flat(t) or cat(t) == 'union': rows.append((o32, o64, 'COPY', 0, 0, y[4] * k, 0)); continue
            else: rows.append((o32, o64, 'STRUCT', 0, 0, k, struct32(t))); continue
            rows.append((o32, o64, kind, 0, 0, k, 0)); continue
        l = length(m, by)
        if stars == 1 and (flat(t) or t == 'void' or t in ('HANDLE', 'SECURITY_ATTRIBUTES') or resolve(t)[1] is None and t not in SMALL): rows.append((o32, o64, 'PTR', 0, 0, 1, 0)); continue
        if l is None: bad32.add(ty); rows.append((o32, o64, 'PTR', 0, 0, 1, 0)); continue
        if stars == 2: rows.append((o32, o64, 'PPTR' if flat(t) or t == 'void' else 'PPST', l[0], l[1], 1, 0 if flat(t) or t == 'void' else struct32(t))); continue
        if disp(t): kind, q = 'PDISP', 0
        elif t == 'size_t': kind, q = 'PSIZE', 0
        elif cat(t) == 'struct': kind, q = 'PST', struct32(t)
        else: bad32.add(ty); kind, q = 'PTR', 0
        rows.append((o32, o64, kind, l[0] | out_, l[1], 1, q))
    # gộp các đoạn chép liền nhau
    j = []
    for x in rows:
        if j and x[2] == 'COPY' and j[-1][2] == 'COPY' and x[0] - j[-1][0] == x[1] - j[-1][1]: q = j[-1]; j[-1] = (q[0], q[1], 'COPY', 0, 0, x[0] - q[0] + x[5], 0)
        else: j.append(x)
    s_rows[i] = (z32, z64, len(f_rows), len(j), st, ty); f_rows.extend(j); return i
def uses_bad(ty, seen):
    ty = resolve(ty)[0]
    if ty in seen: return False
    seen.add(ty); return ty in bad32 or any(uses_bad(m.find('type').text, seen) for m in members(ty))
p_rows, c_rows, no32 = [], {}, []
for n in order:
    c = real(cmds[n]); el = next(e for e in reg.findall('commands/command') if e.find('proto/name') is not None and e.find('proto/name').text == c.name and ours(e)); ps = [p for p in el.findall('param') if ours(p)]
    by = {p.find('name').text: (i, '*' in ''.join(member_text(p))) for i, p in enumerate(ps)}; rows, ok, byt = [], True, 0
    for p in ps:
        t = p.find('type').text; txt = ''.join(member_text(p)); stars = txt.count('*') + ('[' in txt and '*' not in txt); out_ = 0 if 'const' in txt else 128
        if not stars: kind = 'DISP' if disp(t) else 'SIZE' if t in SMALL else 'FLOAT' if t == 'float' else 'LONG' if layout(t)[0] == 8 else 'INT'; byt += 8 if kind == 'LONG' else 4; rows.append((kind, 0, 0, 0, 0)); continue
        byt += 4
        if t == 'VkAllocationCallbacks': rows.append(('NULL', 0, 0, 0, 0)); continue
        if stars == 2: rows.append(('PTR', 0, 0, 0, 0)); ok = n in ('vkMapMemory', 'vkMapMemory2KHR', 'vkMapMemory2'); continue
        if t == 'void' or flat(t): rows.append(('PTR', 0, 0, 0, 0)); continue
        le = (p.get('len') or '').split(',')[0]; m = re.match(r'(\w+)->(\w+)$', le)
        if m: a = next(q for q in ps if q.find('name').text == m.group(1)); off = next(x[3] for x in fields(resolve(a.find('type').text)[0], True)[0] if x[0].find('name').text == m.group(2)); l = (4, by[m.group(1)][0], off)
        else: l = length(p, by)
        if l is None: ok = False; break
        kind = 'PDISP' if disp(t) else 'PSIZE' if t == 'size_t' else 'PST' if cat(t) == 'struct' else None
        if not kind: ok = False; break
        rows.append((kind, l[0] | out_, l[1], l[2], struct32(t) if kind == 'PST' else 0))
    if ok and not any(uses_bad(p.find('type').text, set()) for p in ps): c_rows[n] = (byt, len(p_rows), len(rows)); p_rows += rows
    else: no32.append(n)
for v, n in stypes.values(): struct32(n)
hide32 = sorted({x[0] for x in ext_rows if x[0] == 'VK_EXT_descriptor_buffer' or any(e.get('name') in no32 for y in exts if y.get('name') == x[0] for e in y.iter('command'))})
o = [out[0], '#pragma once', '', 'enum { K_COPY, K_SIZE, K_DISP, K_FN, K_NEXT, K_STRUCT, K_PTR, K_PPTR, K_PPST, K_PDISP, K_PSIZE, K_PST, K_INT, K_LONG, K_FLOAT, K_NULL };',
     'typedef struct { u16 o32, o64; u8 kind, len; u16 at, n, t; } F32; // len: cách đếm (0 một, 1 ô u32 ở at, 2 con trỏ tới u32 ở at), bit 7: driver ghi vào. n: số byte hay số phần tử. t: số trong vk32_st',
     'typedef struct { u16 z32, z64, first, count; } S32;', 'typedef struct { u8 kind, len, at, off, pad; u16 t; } A32; // at: tham số giữ số đếm; len 4: ô u32 ở off trong struct mà tham số at trỏ tới', 'typedef struct { const char *name; u16 bytes, first, count; } C32;']
o.append('static const F32 vk32_f[] = {'); o += ['    ' + ', '.join('{ %d, %d, K_%s, %d, %d, %d, %d }' % x for x in f_rows[i:i + 8]) + ',' for i in range(0, len(f_rows), 8)]; o.append('};')
o.append('static const S32 vk32_st[] = {'); o += ['    ' + ', '.join('{ %d, %d, %d, %d }' % x[:4] for x in s_rows[i:i + 10]) + ',' for i in range(0, len(s_rows), 10)]; o.append('};')
by_type = sorted((k, s_ix[resolve(v[1])[0]]) for k, v in stypes.items()); o.append('static const struct { u32 type; u16 st; } vk32_type[] = { // theo sType, tăng dần'); o += ['    ' + ', '.join('{ %d, %d }' % x for x in by_type[i:i + 12]) + ',' for i in range(0, len(by_type), 12)]; o.append('};')
o.append('static const A32 vk32_a[] = {'); o += ['    ' + ', '.join('{ K_%s, %d, %d, %d, 0, %d }' % x for x in p_rows[i:i + 10]) + ',' for i in range(0, len(p_rows), 10)]; o.append('};')
o.append('static const C32 vk32_c[] = { // theo thứ tự chữ'); o += ['    { "%s", %d, %d, %d },' % ((n,) + c_rows[n]) for n in sorted(c_rows)]; o.append('};')
o.append('static const char *const vk32_hide[] = { // có lệnh mà lớp 32 bit chưa đổi được tham số'); o += [f'    "{n}",' for n in hide32]; o.append('};')
open(opt.out32, 'w', encoding='utf-8').write('\n'.join(o) + '\n')
print(f'32 bit: {len(c_rows)} lệnh, {len(s_rows)} struct, bỏ {len(no32)}: {" ".join(no32)}')

if opt.check:
    g = ['#include <vulkan/vulkan.h>']
    for k, (s, n) in sorted(stypes.items()):
        x = [y for y in exts if any(t.get('name') == n for t in y.iter('type'))]
        if x and all(y.get('platform') or y.get('provisional') for y in x): continue
        g.append(f'_Static_assert(sizeof({n}) == {s}, "{n}");')
    open(opt.check, 'w').write('\n'.join(g) + '\n')
