# R31 Windows ordinal lookup

The Windows reference is build 22621 with Windows SDK 10.0.26100.0. Each
probe checks that the public name and the SDK ordinal return the same
non-null address within one loaded DLL. Neither probe calls any resolved
function. This measures loader behavior only.

| DLL | Windows x86 equal | Windows x64 equal | Required in Vigil |
| --- | ---: | ---: | ---: |
| oleaut32 | 394 | 394 | 387 |
| shlwapi | 63 | 63 | 60 |
| shell32 | 111 | 111 | 100 |
| d2d1 | 13 | 13 | 11 |
| xaudio2_8 | 11 | 7 | 6 |
| xaudio2_9 | 10 | 10 | 7 |
| **Total** | **602** | **598** | **571** |

Both Windows builds of the probe exited with zero failures. Each DLL also
rejected ordinal 65535. The last column is a test requirement, separate
from measured Windows results. Optional pairs can be missing on Vigil
only when both lookups fail. A misdirected ordinal or a missing required
name fails the test.

## How the loader chooses ordinals

For each architecture, retain the public symbol in ordinal-mode COFF
imports, then verify the name against the corresponding system DLL export
directory and the independent Windows probe. The x64 supplement adds 319
OLE Automation, 56 SHLWAPI and 102 Shell32 pairs beyond the existing
shared table. Keep the full SysWOW64 supplement on x86. For example,
SHLWAPI ordinal 579 denotes AssocQueryStringA on x86 and AssocCreate on
x64. Shell32 ordinal 175 and SHLWAPI ordinals 632 through 634 have no
matching named export on this PC and stay unassigned.

Direct2D and the two XAudio2 versions share verified ordinal assignments
across architectures. XAudio2 2.8 also has four x86-only decorated names
at 8 through 11. These have no corresponding Vigil exports. The loader
leaves them empty. No alias maps them to undecorated functions.

A mapping can assign a slot only to an existing named entry. The PE
builder allocates remaining names above reserved ranges so gaps remain
zero. The reservations also prevent unrelated entries from occupying
WinINet ordinal-only imports, unsupported UXTheme imports, and newer
User32 slots just above the reference OS range. The broad
`tools/win_game_parity.py` probe counts non-null results, so removing
wrong matches can reduce that count.

## Reproduce

In an MSVC environment for each architecture, run from the repository
root with the corresponding output filename.

```bat
cl /nologo /W4 /WX /O2 /MT /utf-8 /Fe:parity_ordinal_x86.exe engine\guest\parity_ordinal.c
parity_ordinal_x86.exe
```

Repeat with the x64 compiler and `parity_ordinal_x64.exe`. For a device
comparison use the same executables, verify the process exit status and
compare the per-DLL equal, absent and failed counts. Any nonzero failure
count needs investigation even if an aggregate symbol count improves.
