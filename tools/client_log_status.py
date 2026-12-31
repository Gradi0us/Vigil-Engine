"""Local support diagnostics for the PC client. Never collect file contents,
filenames, paths, crash data or account IDs. Do not send anything to a server.
"""
from pathlib import PurePosixPath
import re
import shlex

_GAME = re.compile(r"/storage/[0-9a-f]{4}-[0-9a-f]{4}/[^\x00-\x1f]+/GenshinImpact\.exe", re.I)
_EXTERNAL = re.compile(rb"^VG_TEMP_DIR=/storage/([0-9A-Fa-f]{4}-[0-9A-Fa-f]{4})/"
                       rb"Android/data/com\.vigil\.engine/cache/vigil-win-temp\r?$", re.M)
_APPDATA = "files/c/Users/vigil/AppData/"
_KINDS = ("output_log", "mihoyocrash_local", "mihoyocrash_otg", "driver_log")


def _read(private, directory, mask, depth):
    # Only numeric metadata can leave the phone. find never follows links.
    # Missing and inaccessible directories are deliberately distinct.
    cmd = ("dir=" + shlex.quote(directory) + "\n"
           'while [ ! -e "$dir" ]; do\n'
           '  if [ -L "$dir" ]; then echo unavailable; exit; fi\n'
           '  parent=$(dirname "$dir") || exit 1\n'
           '  if [ "$parent" = "$dir" ]; then echo unavailable; exit; fi\n'
           '  if [ -d "$parent" ]; then\n'
           '    if [ -x "$parent" ] && [ -r "$parent" ]; then echo absent; else echo unavailable; fi\n'
           '    exit\n'
           '  fi\n'
           '  dir=$parent\n'
           'done\n'
           'if [ ! -d "$dir" ] || [ -L "$dir" ] || [ ! -x "$dir" ] || [ ! -r "$dir" ]; then echo unavailable; exit; fi\n'
           'find "$dir" -mindepth 1 -maxdepth ' + str(depth) +
           ' \\( -type f -o -type d \\) -iname ' + shlex.quote(mask) +
           " -exec stat -c '%s %Y %Z %i' {} \\; 2>/dev/null || echo unavailable")
    data = private("sh -c " + shlex.quote(cmd)).splitlines()
    if data == [b"absent"] or not data:
        return ()
    if len(data) > 128 or any(not re.fullmatch(rb"(?:[0-9]{1,20} ){3}[0-9]{1,20}", row)
                              for row in data):
        return None
    return tuple(sorted(data))


def snapshot(exe, private, shell):
    """The tuples are only for local comparison. Save delta(), not snapshot()."""
    path = PurePosixPath(exe)
    if not _GAME.fullmatch(exe) or ".." in path.parts or str(path) != exe:
        raise ValueError("expected a Genshin Impact executable on a removable volume")
    media = str(PurePosixPath(*path.parts[:3]))
    return {
        "output_log": _read(private, _APPDATA + "LocalLow/miHoYo/Genshin Impact", "output_log.txt", 1),
        "mihoyocrash_local": _read(private, _APPDATA + "Local/Temp", "mihoyocrash*", 2),
        "mihoyocrash_otg": _read(shell, media + "/Android/data/com.vigil.engine/cache/vigil-win-temp",
                                 "mihoyocrash*", 2),
        "driver_log": _read(shell, str(path.parent), "driverError.log", 1),
    }


def delta(before, after, env, exe):
    def compare(a, b):
        if a is None or b is None:
            return "unknown"
        if not a:
            return "created" if b else "absent"
        if not b:
            return "removed"
        return "unchanged" if a == b else "changed"

    result = {k: compare(before[k], after[k]) for k in _KINDS}
    # If more than one drive is present the configured temporary directory
    # need not be on the drive containing the game.
    paths = _EXTERNAL.findall(env)
    if b"VG_TEMP_DIR=" not in env:
        result["temp_configured"] = "local"
    elif len(paths) == 1 and PurePosixPath(exe).parts[2].lower() == paths[0].decode().lower():
        result["temp_configured"] = "otg"
    else:
        result["temp_configured"] = "other_or_unknown"
    return result
