EXTERN g_realVersion:QWORD
.code
GetFileVersionInfoA_stub PROC
  jmp QWORD PTR [g_realVersion + 0]
GetFileVersionInfoA_stub ENDP
GetFileVersionInfoByHandle_stub PROC
  jmp QWORD PTR [g_realVersion + 8]
GetFileVersionInfoByHandle_stub ENDP
GetFileVersionInfoExA_stub PROC
  jmp QWORD PTR [g_realVersion + 16]
GetFileVersionInfoExA_stub ENDP
GetFileVersionInfoExW_stub PROC
  jmp QWORD PTR [g_realVersion + 24]
GetFileVersionInfoExW_stub ENDP
GetFileVersionInfoSizeA_stub PROC
  jmp QWORD PTR [g_realVersion + 32]
GetFileVersionInfoSizeA_stub ENDP
GetFileVersionInfoSizeExA_stub PROC
  jmp QWORD PTR [g_realVersion + 40]
GetFileVersionInfoSizeExA_stub ENDP
GetFileVersionInfoSizeExW_stub PROC
  jmp QWORD PTR [g_realVersion + 48]
GetFileVersionInfoSizeExW_stub ENDP
GetFileVersionInfoSizeW_stub PROC
  jmp QWORD PTR [g_realVersion + 56]
GetFileVersionInfoSizeW_stub ENDP
GetFileVersionInfoW_stub PROC
  jmp QWORD PTR [g_realVersion + 64]
GetFileVersionInfoW_stub ENDP
VerFindFileA_stub PROC
  jmp QWORD PTR [g_realVersion + 72]
VerFindFileA_stub ENDP
VerFindFileW_stub PROC
  jmp QWORD PTR [g_realVersion + 80]
VerFindFileW_stub ENDP
VerInstallFileA_stub PROC
  jmp QWORD PTR [g_realVersion + 88]
VerInstallFileA_stub ENDP
VerInstallFileW_stub PROC
  jmp QWORD PTR [g_realVersion + 96]
VerInstallFileW_stub ENDP
VerLanguageNameA_stub PROC
  jmp QWORD PTR [g_realVersion + 104]
VerLanguageNameA_stub ENDP
VerLanguageNameW_stub PROC
  jmp QWORD PTR [g_realVersion + 112]
VerLanguageNameW_stub ENDP
VerQueryValueA_stub PROC
  jmp QWORD PTR [g_realVersion + 120]
VerQueryValueA_stub ENDP
VerQueryValueW_stub PROC
  jmp QWORD PTR [g_realVersion + 128]
VerQueryValueW_stub ENDP
END
