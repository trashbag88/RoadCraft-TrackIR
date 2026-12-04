; Jump stubs for every version.dll export: each jumps to the real function in
; System32's version.dll (g_real_procs, filled in by load_real_version in
; version_proxy.cpp). Order must match kForwarded[] there.

EXTERN g_real_procs:QWORD

STUB MACRO name, index
name&_stub PROC
    jmp QWORD PTR [g_real_procs + index * 8]
name&_stub ENDP
ENDM

.code
STUB GetFileVersionInfoA,         0
STUB GetFileVersionInfoByHandle,  1
STUB GetFileVersionInfoExA,       2
STUB GetFileVersionInfoExW,       3
STUB GetFileVersionInfoSizeA,     4
STUB GetFileVersionInfoSizeExA,   5
STUB GetFileVersionInfoSizeExW,   6
STUB GetFileVersionInfoSizeW,     7
STUB GetFileVersionInfoW,         8
STUB VerFindFileA,                9
STUB VerFindFileW,                10
STUB VerInstallFileA,             11
STUB VerInstallFileW,             12
STUB VerLanguageNameA,            13
STUB VerLanguageNameW,            14
STUB VerQueryValueA,              15
STUB VerQueryValueW,              16
END
