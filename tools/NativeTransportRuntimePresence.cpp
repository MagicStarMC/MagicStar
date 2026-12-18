// Developer diagnostic for the exact BDS runtime metadata. Never installed with MagicStar.
// Queries known names via the loader; does not read or call the returned addresses.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <cstddef>

extern "C" __declspec(dllimport) void* pl_resolve_symbol_silent_n(const char*, size_t);

namespace {
bool runMode() {
    wchar_t mode[32]{};
    DWORD const n = GetEnvironmentVariableW(L"MAGICSTAR_F012_OBSERVE", mode, 32);
    constexpr wchar_t expected[] = L"standalone-offline-lab";
    if (n != (sizeof(expected) / sizeof(wchar_t)) - 1) return false;
    for (size_t i = 0; i < (sizeof(expected) / sizeof(wchar_t)); ++i) if (mode[i] != expected[i]) return false;
    DWORD isContainer = 0, size = 0;
    HANDLE token = GetCurrentProcessToken();
    alignas(TOKEN_GROUPS) unsigned char groups[128]{};
    return GetTokenInformation(token, TokenIsAppContainer, &isContainer, sizeof(isContainer), &size) &&
           isContainer == 1 &&
           GetTokenInformation(token, TokenCapabilities, groups, sizeof(groups), &size) &&
           reinterpret_cast<TOKEN_GROUPS const*>(groups)->GroupCount == 0;
}

template<size_t N>
void writeLiteral(HANDLE f, char const (&line)[N]) {
    DWORD written = 0;
    WriteFile(f, line, static_cast<DWORD>(N - 1), &written, nullptr);
}

template<size_t N, size_t M>
void record(HANDLE f, char const (&label)[N], char const (&symbol)[M]) {
    writeLiteral(f, "F012-resolver branch=");
    writeLiteral(f, label);
    if (pl_resolve_symbol_silent_n(symbol, M - 1)) writeLiteral(f, " present=1\n");
    else writeLiteral(f, " present=0\n");
}

}

extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH || !runMode()) return TRUE;
    HANDLE f = CreateFileW(L"f012-symbol-evidence.txt", GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                          CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    record(f, "control_network_ctor", "?$ctor@NetworkSystem@@QEAAPEAX$$QEAUDependencies@1@@Z");
    record(f, "control_rakpeer_direct_ctor", "??0RakPeer@RakNet@@QEAA@XZ");
    record(f, "control_nonexistent", "?F012NoSuchNamedProcedure@NoSuchClass@@YAXXZ");
    record(f, "rakpeer_startup_thunk", "?$Startup@RakPeer@RakNet@@QEAA?AW4StartupResult@2@IPEAUSocketDescriptor@2@IH@Z");
    record(f, "rakpeer_helper_start", "?peerStartup@RakPeerHelper@@QEAA?AW4StartupResult@RakNet@@PEAVRakPeerInterface@3@AEBUConnectionDefinition@@W4PeerPurpose@1@@Z");
    record(f, "rakpeer_helper_ctor", "??0RakPeerHelper@@QEAA@XZ");
    record(f, "rakpeer_helper_internal", "?_startupInternal@RakPeerHelper@@QEAA?AW4StartupResult@RakNet@@V?$not_null@PEAVRakPeerInterface@RakNet@@@gsl@@AEBUConnectionDefinition@@PEAUSocketDescriptor@3@AEAHH@Z");
    record(f, "remote_base_ctor", "??0RemoteConnector@@QEAA@AEAUConnectionCallbacks@Connector@@V?$copyable_function@$$A8@@EBA_NXZ@brstd@@@Z");
    record(f, "remote_base_dtor", "??1RemoteConnector@@UEAA@XZ");
    record(f, "remote_base_ctor_thunk", "?$ctor@RemoteConnector@@QEAAPEAXAEAUConnectionCallbacks@Connector@@V?$copyable_function@$$A8@@EBA_NXZ@brstd@@@Z");
    record(f, "remote_base_dtor_thunk", "?$dtor@RemoteConnector@@QEAAXXZ");
    record(f, "nether_server_ctor_thunk", "?$ctor@ServerNetherNetConnector@@QEAAPEAXAEBVNetherNetTransportFactory@@AEAUConnectionCallbacks@Connector@@V?$shared_ptr@X@std@@V?$copyable_function@$$A8@@EBA_NXZ@brstd@@V?$not_null@V?$shared_ptr@VClientIdentityAssertionVerifier@@@std@@@gsl@@V?$optional@UNetworkID@NetherNet@@@6@@Z");
    record(f, "session_owner_factory", "?createNetworkSession@NetworkSessionOwner@@QEAAXW4TransportLayer@@@Z");
    record(f, "nether_server_ctor_direct", "??0ServerNetherNetConnector@@QEAA@AEBVNetherNetTransportFactory@@AEAUConnectionCallbacks@Connector@@V?$shared_ptr@X@std@@V?$copyable_function@$$A8@@EBA_NXZ@brstd@@V?$not_null@V?$shared_ptr@VClientIdentityAssertionVerifier@@@std@@@gsl@@V?$optional@UNetworkID@NetherNet@@@5@@Z");
    record(f, "nether_transport_factory", "?$createTransport@NetherNetTransportFactory@@QEBA?AV?$unique_ptr@VINetherNetTransportInterface@NetherNet@@V?$function@$$A6AXPEAVINetherNetTransportInterface@NetherNet@@@Z@std@@@std@@AEBUNetworkID@NetherNet@@PEAVINetherNetTransportInterfaceCallbacks@5@@Z");
    record(f, "rak_connector_ctor_client_thunk", "?$ctor@RakNetConnector@@QEAAPEAXAEAUConnectionCallbacks@1@AEAVIPSupportInterface@RakPeerHelper@@V?$copyable_function@$$A8@@EBA_NXZ@brstd@@AEBURakPeerConfiguration@RakNet@@@Z");
    record(f, "rak_connector_ctor_client_direct", "??0RakNetConnector@@QEAA@AEAUConnectionCallbacks@0@AEAVIPSupportInterface@RakPeerHelper@@V?$copyable_function@$$A8@@EBA_NXZ@brstd@@AEBURakPeerConfiguration@RakNet@@@Z");
    record(f, "composite_ctor_client_thunk", "?$ctor@RemoteConnectorComposite@@QEAAPEAXAEAUConnectionCallbacks@RakNetConnector@@V?$copyable_function@$$A8@@EBA_NXZ@brstd@@V?$not_null@V?$NonOwnerPointer@VNetworkSessionOwner@@@Bedrock@@@gsl@@@Z");
    record(f, "composite_initialize_nether_client", "?initializeNetherNetConnector@RemoteConnectorComposite@@QEAAXAEBVNetherNetTransportFactory@@V?$shared_ptr@X@std@@@Z");
    record(f, "composite_initialize_rak_client", "?initializeRakNetConnector@RemoteConnectorComposite@@QEAAXAEAVIPSupportInterface@RakPeerHelper@@AEBURakPeerConfiguration@RakNet@@@Z");

    writeLiteral(f, "F012-resolver complete=1\n");
    CloseHandle(f);
    return TRUE;
}
