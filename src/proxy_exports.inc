// X(index, exported name, bytes of arguments) for every function wmvcore.dll exports: Windows' 21, from the Windows
// SDK's import library (its names, and their argument bytes from its decorated names). Wine's and Proton's have 20 of
// them (no WMCreateLicenseRevocationAgentPrivate). All are __stdcall: a stub for one the real DLL lacks answers
// E_NOTIMPL and clears its arguments off the stack (proxy.cpp). re5dx9.exe imports WMCreateSyncReader alone (its
// movies). wmvcore.def names the same exports.
#define PROXY_EXPORTS(X)                                \
  X(0, "DllRegisterServer", 0)                          \
  X(1, "WMCheckURLExtension", 4)                        \
  X(2, "WMCheckURLScheme", 4)                           \
  X(3, "WMCreateBackupRestorer", 8)                     \
  X(4, "WMCreateBackupRestorerPrivate", 8)              \
  X(5, "WMCreateEditor", 4)                             \
  X(6, "WMCreateIndexer", 4)                            \
  X(7, "WMCreateLicenseRevocationAgentPrivate", 4)      \
  X(8, "WMCreateProfileManager", 4)                     \
  X(9, "WMCreateReader", 12)                            \
  X(10, "WMCreateReaderPriv", 4)                        \
  X(11, "WMCreateSyncReader", 12)                       \
  X(12, "WMCreateSyncReaderPriv", 4)                    \
  X(13, "WMCreateWriter", 8)                            \
  X(14, "WMCreateWriterFileSink", 4)                    \
  X(15, "WMCreateWriterNetworkSink", 4)                 \
  X(16, "WMCreateWriterPriv", 4)                        \
  X(17, "WMCreateWriterPushSink", 4)                    \
  X(18, "WMIsAvailableOffline", 12)                     \
  X(19, "WMIsContentProtected", 8)                      \
  X(20, "WMValidateData", 8)

#define PROXY_EXPORT_COUNT 21
