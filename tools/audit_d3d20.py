"""Static registration audit. A vtable slot is not a conformance result."""
from pathlib import Path
import argparse
import json
import re

ENGINE = Path(__file__).resolve().parents[1] / "engine"
REVIEW = re.compile(r"^(?:f_(?:notimpl|nop|ok)|c_(?:Nop|BadCall)|n_(?:Zero|Event)|vd_(?:Bad|Zero|None\d+))$")


def sdk_names(root):
    """Match slots to public SDK headers. Deduplicate alternate ABI declarations."""
    names = {}
    for folder, pattern in (("um", "d3d11*.h"), ("um", "d3dcommon.h"),
                            ("um", "d3d12.h"), ("shared", "dxgi*.h")):
        for path in sorted((root / folder).glob(pattern)):
            text = path.read_text(errors="replace")
            for name, body in re.findall(r"typedef struct (\w+)Vtbl\s*\{(.*?)\}\s*\1Vtbl;", text, re.S):
                names[name] = list(dict.fromkeys(re.findall(r"STDMETHODCALLTYPE\s*\*\s*(\w+)", body)))
    if not names:
        raise ValueError("Pass the Windows Kits Include/<version> directory")
    return names


def scan(api, sdk):
    src = (ENGINE / f"nt_d3d{api}.c").read_text(encoding="utf-8")
    src = re.sub(r"/\*.*?\*/|//[^\n]*", "", src, flags=re.S).replace("\\\n", " ")
    exports = src.split(f"const Api api_d3d{api}[] =", 1)[1].split("};", 1)[0]
    if api == 11:
        functions = {"d3d11": re.findall(r'E\("d3d11",\s*(\w+)\)', exports)}
        binds = re.findall(r'R\(K_\w+,\s*"(\w+)",\s*(\w+)\)', src)
        binds += re.findall(r'TAB\("(\w+)",\s*(\w+)\)', src)
        binds = [(name, t) for name, t in binds if not name.startswith("ID3D10")]
        ctx = re.search(r"#define CTX_FNS\s+(.+)", src).group(1)
        macros = {"CTX_FNS": re.findall(r"X\((\w+)\)", ctx)}
    else:
        names = re.findall(r"E\((\w+)\)", exports)
        functions = {"d3d12": names, "d3d12core": names}
        binds = re.findall(r'T\(K_\w+,\s*"(\w+)",\s*(\w+)\)', src)
        macros = {}
        for name in ("OBJ", "CHILD"):
            sequence = re.search(r"#define " + name + r"\s+(.+)", src).group(1)
            macros[name] = [fn for token in sequence.split(",") for fn in macros.get(token.strip(), [token.strip()])]
    arrays = dict(re.findall(r"static\s+(?:const\s+)?ApiFn\s+(\w+)\[\]\s*=\s*\{([^}]*)\}", src))
    slots, seen, review = [], {}, []
    for name, table in binds:
        handlers = []
        for token in arrays[table].split(","):
            token = token.strip()
            if not token:
                continue
            if not re.fullmatch(r"\w+", token):
                raise ValueError(f"Unexpected expression in {table}: {token}")
            handlers.extend(macros.get(token, [token]))
        if name in seen:
            if seen[name] != handlers:
                raise ValueError(f"Conflicting bindings for {name}")
            continue  # locked wrappers share the same target slots
        seen[name] = handlers
        alias = {"ID3D11Shader":"ID3D11VertexShader", "ID3DBlob":"ID3D10Blob",
                 "ID3D11Predicate":"ID3D11Query1"}.get(name, name)
        matches = [k for k in sdk if re.fullmatch(alias + r"\d*", k) and len(sdk[k]) == len(handlers)]
        methods = sdk[matches[0]] if matches else []
        for index, handler in enumerate(handlers):
            row = dict(interface=name, slot=index, handler=handler)
            if methods:
                row.update(sdk_interface=matches[0], method=methods[index])
            if REVIEW.fullmatch(handler):
                row["status"] = "review_generic_handler"
                review.append(f"{name}[{index}]={handler}")
            else:
                row["status"] = "registered_only"
            slots.append(row)
    if not slots or not all(functions.values()):
        raise ValueError("No registrations found")
    summary = dict(exports=sum(map(len,functions.values())), interfaces=len(seen), slots=len(slots),
                   unique_handlers=len({row["handler"] for row in slots}), generic_slots=len(review))
    if sdk:
        summary["sdk_named_slots"] = sum("method" in s for s in slots)
    return dict(summary=summary, exports=functions, review=review, slots=slots)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--sdk", type=Path)
    args = parser.parse_args()
    sdk = sdk_names(args.sdk) if args.sdk else {}
    result = {f"d3d{n}": scan(n, sdk) for n in (11, 12)}
    if args.summary:
        result = {name: item["summary"] for name, item in result.items()}
    print(json.dumps(result, indent=2))
