module;
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <stddef.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h>
#include <wincrypt.h>
#include <bcrypt.h>
#define SCHANNEL_USE_BLACKLISTS
#include <security.h>
#include <schannel.h>

module Osmium.Core.LanProtocol;

import std;
import Osmium.Core.LanIdentityStore;
import Osmium.Core.LanNetwork;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::size_t MaxPayload = 128;
        constexpr std::size_t FrameHeaderSize = 3;
        constexpr std::size_t MaxEncryptedBuffer = 64 * 1024;
        constexpr std::string_view AlpnName = "osmium-lan/1";
        constexpr wchar_t AlpnNameWide[] = L"osmium-lan/1";
        constexpr DWORD DisabledProtocols = SP_PROT_PCT1_CLIENT | SP_PROT_PCT1_SERVER |
            SP_PROT_SSL2_CLIENT | SP_PROT_SSL2_SERVER | SP_PROT_SSL3_CLIENT | SP_PROT_SSL3_SERVER |
            SP_PROT_TLS1_0_CLIENT | SP_PROT_TLS1_0_SERVER | SP_PROT_TLS1_1_CLIENT | SP_PROT_TLS1_1_SERVER |
            SP_PROT_UNI_CLIENT | SP_PROT_UNI_SERVER;

        [[noreturn]] void ThrowWin32(DWORD error, char const* operation)
        {
            throw std::system_error(static_cast<int>(error), std::system_category(), operation);
        }

        [[noreturn]] void ThrowSecurity(SECURITY_STATUS status, char const* operation)
        {
            throw std::system_error(static_cast<int>(status), std::system_category(), operation);
        }

        [[noreturn]] void ThrowCancelled()
        {
            throw std::system_error(std::make_error_code(std::errc::operation_canceled), "LAN channel cancelled");
        }

        LanIPv4Address AddressFromSockaddr(sockaddr_in const& address) noexcept
        {
            const auto number = ntohl(address.sin_addr.s_addr);
            return {
                static_cast<std::uint8_t>(number >> 24),
                static_cast<std::uint8_t>(number >> 16),
                static_cast<std::uint8_t>(number >> 8),
                static_cast<std::uint8_t>(number)
            };
        }

        sockaddr_in ToSockaddr(LanEndpoint endpoint)
        {
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(LanIPv4Number(endpoint.Address));
            address.sin_port = htons(endpoint.Port);
            return address;
        }

        void WaitSocket(SOCKET socket, short events, std::stop_token cancellation, LanDeadline deadline)
        {
            while (!cancellation.stop_requested())
            {
                int timeout = 50;
                if (deadline != LanDeadline::max())
                {
                    const auto now = std::chrono::steady_clock::now();
                    if (now >= deadline) throw LanRemoteException(L"Lan_ErrorTimeout");
                    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
                    timeout = static_cast<int>(std::clamp<std::int64_t>(remaining, 1, timeout));
                }
                WSAPOLLFD descriptor{ socket, events, 0 };
                const int result = WSAPoll(&descriptor, 1, timeout);
                if (result > 0)
                {
                    if (descriptor.revents & (events | POLLERR | POLLHUP | POLLNVAL)) return;
                    continue;
                }
                if (result == SOCKET_ERROR && WSAGetLastError() != WSAEINTR)
                    ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "WSAPoll(LAN TLS)");
            }
            ThrowCancelled();
        }

        std::vector<std::byte> MakeAlpnBuffer()
        {
            constexpr auto ProtocolLength = AlpnName.size();
            constexpr auto ProtocolListSize = offsetof(SEC_APPLICATION_PROTOCOL_LIST, ProtocolList) + 1 + ProtocolLength;
            constexpr auto BufferSize = offsetof(SEC_APPLICATION_PROTOCOLS, ProtocolLists) + ProtocolListSize;
            std::vector<std::byte> bytes(BufferSize);
            auto* protocols = reinterpret_cast<PSEC_APPLICATION_PROTOCOLS>(bytes.data());
            protocols->ProtocolListsSize = static_cast<ULONG>(ProtocolListSize);
            auto& list = protocols->ProtocolLists[0];
            list.ProtoNegoExt = SecApplicationProtocolNegotiationExt_ALPN;
            list.ProtocolListSize = static_cast<USHORT>(1 + ProtocolLength);
            list.ProtocolList[0] = static_cast<UCHAR>(ProtocolLength);
            std::ranges::copy(AlpnName, reinterpret_cast<char*>(list.ProtocolList + 1));
            return bytes;
        }

        struct WinsockSession final
        {
            WinsockSession()
            {
                WSADATA data{};
                const int error = WSAStartup(MAKEWORD(2, 2), &data);
                if (error != 0) ThrowWin32(static_cast<DWORD>(error), "WSAStartup(LAN TLS)");
            }
            ~WinsockSession()
            {
                WSACleanup();
            }
            WinsockSession(WinsockSession const&) = delete;
            WinsockSession& operator=(WinsockSession const&) = delete;
        };

        struct SocketOwner final
        {
            SOCKET Value{ INVALID_SOCKET };
            ~SocketOwner()
            {
                if (Value != INVALID_SOCKET) closesocket(Value);
            }
            SOCKET Release() noexcept
            {
                return std::exchange(Value, INVALID_SOCKET);
            }
        };

        struct CertificateOwner final
        {
            PCCERT_CONTEXT Value{};
            ~CertificateOwner()
            {
                if (Value) CertFreeCertificateContext(Value);
            }
        };

        struct CredentialsOwner final
        {
            CredHandle Value{};
            bool Valid{};
            ~CredentialsOwner()
            {
                if (Valid) FreeCredentialsHandle(&Value);
            }
        };

        struct ContextOwner final
        {
            CtxtHandle Value{};
            bool Valid{};
            ~ContextOwner()
            {
                if (Valid) DeleteSecurityContext(&Value);
            }
        };

        struct ContextBufferOwner final
        {
            void* Value{};
            ~ContextBufferOwner()
            {
                if (Value) FreeContextBuffer(Value);
            }
        };

        std::wstring CertificateFingerprint(PCCERT_CONTEXT certificate)
        {
            std::array<std::uint8_t, 32> hash{};
            DWORD hashSize = static_cast<DWORD>(hash.size());
            if (!CryptHashCertificate2(BCRYPT_SHA256_ALGORITHM, 0, nullptr,
                                       certificate->pbCertEncoded, certificate->cbCertEncoded, hash.data(), &hashSize))
                ThrowWin32(GetLastError(), "CryptHashCertificate2(LAN peer)");
            if (hashSize != hash.size()) throw std::runtime_error("LAN peer fingerprint length is invalid");
            constexpr wchar_t Hex[] = L"0123456789ABCDEF";
            std::wstring result;
            result.reserve(hash.size() * 2);
            for (const auto value : hash)
            {
                result.push_back(Hex[value >> 4]);
                result.push_back(Hex[value & 0x0F]);
            }
            return result;
        }

        bool IsValidPeerCertificate(PCCERT_CONTEXT certificate) noexcept
        {
            if (!certificate || certificate->cbCertEncoded > 2048 || !certificate->pCertInfo) return false;
            FILETIME now{};
            GetSystemTimeAsFileTime(&now);
            if (CompareFileTime(&now, &certificate->pCertInfo->NotBefore) < 0 ||
                CompareFileTime(&now, &certificate->pCertInfo->NotAfter) > 0) return false;
            auto publicKey = certificate->pCertInfo->SubjectPublicKeyInfo;
            if (!publicKey.Algorithm.pszObjId || std::string_view(publicKey.Algorithm.pszObjId) != szOID_ECC_PUBLIC_KEY)
                return false;
            return CertGetPublicKeyLength(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, &publicKey) == 256;
        }
    }

    struct LanChannel::Impl final
    {
        Impl() = default;

        ~Impl()
        {
            if (!plainInput.empty()) SecureZeroMemory(plainInput.data(), plainInput.size());
            if (socket.Value != INVALID_SOCKET)
            {
                shutdown(socket.Value, SD_BOTH);
                closesocket(socket.Release());
            }
        }

        void Bind(LanIPv4Address address)
        {
            auto endpoint = ToSockaddr({ address, 0 });
            if (::bind(socket.Value, reinterpret_cast<sockaddr const*>(&endpoint), sizeof(endpoint)) == SOCKET_ERROR)
                ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "bind(LAN TCP)");
        }

        void ConnectSocket(LanEndpoint target, std::stop_token cancellation, LanDeadline deadline)
        {
            const auto endpoint = ToSockaddr(target);
            if (::connect(socket.Value, reinterpret_cast<sockaddr const*>(&endpoint), sizeof(endpoint)) == 0) return;
            const int error = WSAGetLastError();
            if (error != WSAEWOULDBLOCK && error != WSAEINPROGRESS && error != WSAEALREADY)
                ThrowWin32(static_cast<DWORD>(error), "connect(LAN TCP)");
            WaitSocket(socket.Value, POLLWRNORM, cancellation, deadline);
            int socketError{};
            int length = sizeof(socketError);
            if (getsockopt(socket.Value, SOL_SOCKET, SO_ERROR,
                           reinterpret_cast<char*>(&socketError), &length) == SOCKET_ERROR)
                ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "getsockopt(SO_ERROR)");
            if (socketError != 0) ThrowWin32(static_cast<DWORD>(socketError), "connect(LAN TCP)");
        }

        void RefreshEndpoints()
        {
            sockaddr_in localAddress{}, remoteAddress{};
            int localSize = sizeof(localAddress), remoteSize = sizeof(remoteAddress);
            if (getsockname(socket.Value, reinterpret_cast<sockaddr*>(&localAddress), &localSize) == SOCKET_ERROR ||
                getpeername(socket.Value, reinterpret_cast<sockaddr*>(&remoteAddress), &remoteSize) == SOCKET_ERROR)
                ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "get LAN endpoints");
            local = { AddressFromSockaddr(localAddress), ntohs(localAddress.sin_port) };
            remote = { AddressFromSockaddr(remoteAddress), ntohs(remoteAddress.sin_port) };
        }

        void InitializeCredentials(LanIdentity const& identity, bool server)
        {
            const auto original = static_cast<PCCERT_CONTEXT>(identity.CertificateContext());
            if (!original) throw LanRemoteException(L"Lan_ErrorStorage");
            localCertificate.Value = CertDuplicateCertificateContext(original);
            if (!localCertificate.Value) ThrowWin32(GetLastError(), "CertDuplicateCertificateContext(LAN)");

            tlsParameters = {};
            tlsParameters.grbitDisabledProtocols = DisabledProtocols;
            if (server)
            {
                serverAlpn.Buffer = const_cast<PWSTR>(AlpnNameWide);
                serverAlpn.Length = static_cast<USHORT>((std::size(AlpnNameWide) - 1) * sizeof(wchar_t));
                serverAlpn.MaximumLength = static_cast<USHORT>(std::size(AlpnNameWide) * sizeof(wchar_t));
                tlsParameters.cAlpnIds = 1;
                tlsParameters.rgstrAlpnIds = &serverAlpn;
            }

            certificates[0] = localCertificate.Value;
            credentialData = {};
            credentialData.dwVersion = SCH_CREDENTIALS_VERSION;
            credentialData.cCreds = 1;
            credentialData.paCred = certificates.data();
            credentialData.dwFlags = SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS |
                SCH_CRED_DISABLE_RECONNECTS | (server ? SCH_CRED_NO_SYSTEM_MAPPER : 0);
            credentialData.cTlsParameters = 1;
            credentialData.pTlsParameters = &tlsParameters;

            TimeStamp expiry{};
            const auto package = const_cast<PWSTR>(UNISP_NAME_W);
            const SECURITY_STATUS status = AcquireCredentialsHandleW(nullptr, package,
                                                                     server ? SECPKG_CRED_INBOUND : SECPKG_CRED_OUTBOUND, nullptr, &credentialData,
                                                                     nullptr, nullptr, &credentials.Value, &expiry);
            if (status != SEC_E_OK) ThrowSecurity(status, "AcquireCredentialsHandleW(SChannel)");
            credentials.Valid = true;
        }

        void SendRaw(std::span<std::byte const> bytes, std::stop_token cancellation, LanDeadline deadline)
        {
            std::size_t sent{};
            while (sent < bytes.size())
            {
                WaitSocket(socket.Value, POLLWRNORM, cancellation, deadline);
                const int result = ::send(socket.Value, reinterpret_cast<char const*>(bytes.data() + sent),
                                          static_cast<int>(std::min<std::size_t>(bytes.size() - sent, INT_MAX)), 0);
                if (result == SOCKET_ERROR)
                {
                    const int error = WSAGetLastError();
                    if (error == WSAEWOULDBLOCK || error == WSAEINTR) continue;
                    ThrowWin32(static_cast<DWORD>(error), "send(LAN TLS)");
                }
                if (result == 0) throw LanRemoteException(L"Lan_ErrorUnavailable");
                sent += static_cast<std::size_t>(result);
            }
        }

        void ReceiveMore(std::vector<std::byte>& destination, std::stop_token cancellation, LanDeadline deadline)
        {
            std::array<std::byte, 16 * 1024> buffer{};
            for (;;)
            {
                WaitSocket(socket.Value, POLLRDNORM, cancellation, deadline);
                const int result = ::recv(socket.Value, reinterpret_cast<char*>(buffer.data()),
                                          static_cast<int>(buffer.size()), 0);
                if (result == SOCKET_ERROR)
                {
                    const int error = WSAGetLastError();
                    if (error == WSAEWOULDBLOCK || error == WSAEINTR) continue;
                    ThrowWin32(static_cast<DWORD>(error), "recv(LAN TLS)");
                }
                if (result == 0) throw LanRemoteException(L"Lan_ErrorUnavailable");
                if (destination.size() + static_cast<std::size_t>(result) > MaxEncryptedBuffer)
                    throw std::runtime_error("LAN TLS record buffer exceeds the limit");
                destination.insert(destination.end(), buffer.begin(), buffer.begin() + result);
                return;
            }
        }

        void PreserveExtra(std::vector<std::byte>& input, std::span<SecBuffer const> buffers)
        {
            for (auto const& buffer : buffers)
            {
                if (buffer.BufferType != SECBUFFER_EXTRA || buffer.cbBuffer == 0) continue;
                const auto* extra = static_cast<std::byte const*>(buffer.pvBuffer);
                input.assign(extra, extra + buffer.cbBuffer);
                return;
            }
            input.clear();
        }

        void Handshake(bool server, std::stop_token cancellation, LanDeadline deadline)
        {
            std::vector<std::byte> incoming;
            const auto alpnBytes = MakeAlpnBuffer();
            SecBuffer alpnBuffer{ static_cast<ULONG>(alpnBytes.size()), SECBUFFER_APPLICATION_PROTOCOLS,
                const_cast<std::byte*>(alpnBytes.data()) };
            bool firstClientCall = !server;
            if (server) ReceiveMore(incoming, cancellation, deadline);

            for (;;)
            {
                std::array<SecBuffer, 2> inputBuffers{};
                SecBufferDesc inputDescriptor{ SECBUFFER_VERSION, 0, nullptr };
                if (!server && firstClientCall)
                {
                    inputDescriptor = { SECBUFFER_VERSION, 1, &alpnBuffer };
                }
                else
                {
                    if (incoming.empty()) ReceiveMore(incoming, cancellation, deadline);
                    inputBuffers[0] = { static_cast<ULONG>(incoming.size()), SECBUFFER_TOKEN, incoming.data() };
                    inputBuffers[1] = { 0, SECBUFFER_EMPTY, nullptr };
                    inputDescriptor = { SECBUFFER_VERSION, static_cast<ULONG>(inputBuffers.size()), inputBuffers.data() };
                }

                SecBuffer outputBuffer{ 0, SECBUFFER_TOKEN, nullptr };
                SecBufferDesc outputDescriptor{ SECBUFFER_VERSION, 1, &outputBuffer };
                ULONG attributes{};
                TimeStamp expiry{};
                const ULONG request = server
                    ? ASC_REQ_CONNECTION | ASC_REQ_STREAM | ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT |
                    ASC_REQ_CONFIDENTIALITY | ASC_REQ_MUTUAL_AUTH | ASC_REQ_ALLOCATE_MEMORY
                    : ISC_REQ_CONNECTION | ISC_REQ_STREAM | ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
                    ISC_REQ_CONFIDENTIALITY | ISC_REQ_MUTUAL_AUTH | ISC_REQ_MANUAL_CRED_VALIDATION |
                    ISC_REQ_UNVERIFIED_TARGET_NAME | ISC_REQ_ALLOCATE_MEMORY;
                SECURITY_STATUS status;
                if (server)
                {
                    status = AcceptSecurityContext(&credentials.Value, context.Valid ? &context.Value : nullptr,
                                                   &inputDescriptor, request, SECURITY_NATIVE_DREP, &context.Value,
                                                   &outputDescriptor, &attributes, &expiry);
                }
                else
                {
                    wchar_t targetName[] = L"osmium-lan";
                    status = InitializeSecurityContextW(&credentials.Value, context.Valid ? &context.Value : nullptr,
                                                        targetName, request, 0, SECURITY_NATIVE_DREP, &inputDescriptor, 0,
                                                        &context.Value, &outputDescriptor, &attributes, &expiry);
                }
                if (SecIsValidHandle(&context.Value)) context.Valid = true;
                firstClientCall = false;

                if (status == SEC_I_COMPLETE_NEEDED || status == SEC_I_COMPLETE_AND_CONTINUE)
                {
                    const bool complete = status == SEC_I_COMPLETE_NEEDED;
                    const auto completed = CompleteAuthToken(&context.Value, &outputDescriptor);
                    if (completed != SEC_E_OK)
                    {
                        if (outputBuffer.pvBuffer) FreeContextBuffer(outputBuffer.pvBuffer);
                        ThrowSecurity(completed, "CompleteAuthToken(SChannel)");
                    }
                    status = complete ? SEC_E_OK : SEC_I_CONTINUE_NEEDED;
                }
                ContextBufferOwner outputToken{ outputBuffer.pvBuffer };
                if (outputBuffer.pvBuffer && outputBuffer.cbBuffer)
                {
                    const auto* token = static_cast<std::byte const*>(outputBuffer.pvBuffer);
                    SendRaw(std::span<std::byte const>(token, outputBuffer.cbBuffer), cancellation, deadline);
                }

                if (status == SEC_E_INCOMPLETE_MESSAGE)
                {
                    ReceiveMore(incoming, cancellation, deadline);
                    continue;
                }
                if (status == SEC_I_CONTINUE_NEEDED)
                {
                    PreserveExtra(incoming, std::span<SecBuffer const>(inputDescriptor.pBuffers, inputDescriptor.cBuffers));
                    continue;
                }
                if (status == SEC_E_OK)
                {
                    contextAttributes = attributes;
                    PreserveExtra(incoming, std::span<SecBuffer const>(inputDescriptor.pBuffers, inputDescriptor.cBuffers));
                    encryptedInput = std::move(incoming);
                    return;
                }
                ThrowSecurity(status, server ? "AcceptSecurityContext" : "InitializeSecurityContextW");
            }
        }

        void VerifyPeer(bool server, std::optional<std::wstring> const& expectedFingerprint)
        {
            const ULONG confidentiality = server ? ASC_RET_CONFIDENTIALITY : ISC_RET_CONFIDENTIALITY;
            const ULONG mutual = server ? ASC_RET_MUTUAL_AUTH : ISC_RET_MUTUAL_AUTH;
            if ((contextAttributes & confidentiality) == 0 || (contextAttributes & mutual) == 0)
                throw LanRemoteException(L"Lan_ErrorUnavailable");

            SecPkgContext_ApplicationProtocol applicationProtocol{};
            SECURITY_STATUS status = QueryContextAttributesW(&context.Value,
                                                             SECPKG_ATTR_APPLICATION_PROTOCOL, &applicationProtocol);
            const auto expectedAlpn = std::span<std::uint8_t const>(
                reinterpret_cast<std::uint8_t const*>(AlpnName.data()), AlpnName.size());
            if (status != SEC_E_OK || applicationProtocol.ProtoNegoStatus != SecApplicationProtocolNegotiationStatus_Success ||
                applicationProtocol.ProtoNegoExt != SecApplicationProtocolNegotiationExt_ALPN ||
                applicationProtocol.ProtocolIdSize != AlpnName.size() ||
                !std::ranges::equal(std::span<std::uint8_t const>(applicationProtocol.ProtocolId, applicationProtocol.ProtocolIdSize),
                                    expectedAlpn))
                throw LanRemoteException(L"Lan_ErrorUnavailable");

            PCCERT_CONTEXT remoteCertificate{};
            status = QueryContextAttributesW(&context.Value, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &remoteCertificate);
            if (status != SEC_E_OK) ThrowSecurity(status, "QueryContextAttributesW(remote certificate)");
            if (!remoteCertificate) throw LanRemoteException(L"Lan_ErrorUnavailable");
            CertificateOwner certificate{ remoteCertificate };
            if (!IsValidPeerCertificate(certificate.Value)) throw LanRemoteException(L"Lan_ErrorUnavailable");
            peerFingerprint = CertificateFingerprint(certificate.Value);
            if (expectedFingerprint && *expectedFingerprint != peerFingerprint)
                throw LanRemoteException(L"Lan_ErrorIdentityChanged");

            status = QueryContextAttributesW(&context.Value, SECPKG_ATTR_STREAM_SIZES, &streamSizes);
            if (status != SEC_E_OK) ThrowSecurity(status, "QueryContextAttributesW(stream sizes)");
            if (streamSizes.cbMaximumMessage < FrameHeaderSize || streamSizes.cbHeader == 0 || streamSizes.cbTrailer == 0)
                throw LanRemoteException(L"Lan_ErrorUnavailable");
        }

        void SendFrame(LanMessage type, std::span<std::byte const> payload, std::stop_token cancellation,
                       LanDeadline deadline)
        {
            if (payload.size() > MaxPayload) throw std::invalid_argument("LAN message exceeds the maximum payload");
            std::lock_guard sendLock(sendMutex);
            std::array<std::byte, FrameHeaderSize + MaxPayload> frame{};
            struct FrameWiper final
            {
                std::array<std::byte, FrameHeaderSize + MaxPayload>& Frame;
                ~FrameWiper()
                {
                    SecureZeroMemory(Frame.data(), Frame.size());
                }
            } frameWiper{ frame };
            const auto frameSize = FrameHeaderSize + payload.size();
            frame[0] = static_cast<std::byte>(type);
            frame[1] = static_cast<std::byte>(payload.size() >> 8);
            frame[2] = static_cast<std::byte>(payload.size() & 0xFF);
            std::ranges::copy(payload, frame.begin() + FrameHeaderSize);

            const auto recordSize = static_cast<std::size_t>(streamSizes.cbHeader) + frameSize + streamSizes.cbTrailer;
            std::vector<std::byte> record(recordSize);
            std::ranges::copy(std::span<std::byte const>(frame.data(), frameSize),
                              record.begin() + streamSizes.cbHeader);
            std::array<SecBuffer, 4> buffers{ {
                { streamSizes.cbHeader, SECBUFFER_STREAM_HEADER, record.data() },
                { static_cast<ULONG>(frameSize), SECBUFFER_DATA, record.data() + streamSizes.cbHeader },
                { streamSizes.cbTrailer, SECBUFFER_STREAM_TRAILER, record.data() + streamSizes.cbHeader + frameSize },
                { 0, SECBUFFER_EMPTY, nullptr }
            } };
            SecBufferDesc descriptor{ SECBUFFER_VERSION, static_cast<ULONG>(buffers.size()), buffers.data() };
            SECURITY_STATUS status;
            {
                std::lock_guard contextLock(contextMutex);
                status = EncryptMessage(&context.Value, 0, &descriptor, 0);
            }
            if (status != SEC_E_OK) ThrowSecurity(status, "EncryptMessage(LAN)");
            for (auto const& buffer : buffers)
            {
                if (buffer.cbBuffer == 0 || buffer.BufferType == SECBUFFER_EMPTY) continue;
                SendRaw(std::span<std::byte const>(static_cast<std::byte const*>(buffer.pvBuffer), buffer.cbBuffer),
                        cancellation, deadline);
            }
        }

        bool FillPlain(std::stop_token cancellation, LanDeadline deadline)
        {
            while (!peerClosed)
            {
                if (encryptedInput.empty()) ReceiveMore(encryptedInput, cancellation, deadline);
                std::array<SecBuffer, 4> buffers{ {
                    { static_cast<ULONG>(encryptedInput.size()), SECBUFFER_DATA, encryptedInput.data() },
                    { 0, SECBUFFER_EMPTY, nullptr },
                    { 0, SECBUFFER_EMPTY, nullptr },
                    { 0, SECBUFFER_EMPTY, nullptr }
                } };
                SecBufferDesc descriptor{ SECBUFFER_VERSION, static_cast<ULONG>(buffers.size()), buffers.data() };
                SECURITY_STATUS status;
                {
                    std::lock_guard contextLock(contextMutex);
                    status = DecryptMessage(&context.Value, &descriptor, 0, nullptr);
                }
                if (status == SEC_E_INCOMPLETE_MESSAGE)
                {
                    ReceiveMore(encryptedInput, cancellation, deadline);
                    continue;
                }
                if (status == SEC_I_CONTEXT_EXPIRED)
                {
                    peerClosed = true;
                    encryptedInput.clear();
                    plainInput.clear();
                    plainOffset = 0;
                    return false;
                }
                if (status != SEC_E_OK) ThrowSecurity(status, "DecryptMessage(LAN)");

                plainInput.clear();
                for (auto const& buffer : buffers)
                {
                    if (buffer.BufferType != SECBUFFER_DATA || buffer.cbBuffer == 0) continue;
                    const auto* data = static_cast<std::byte const*>(buffer.pvBuffer);
                    plainInput.assign(data, data + buffer.cbBuffer);
                    break;
                }
                plainOffset = 0;
                PreserveExtra(encryptedInput, buffers);
                if (!plainInput.empty()) return true;
            }
            return false;
        }

        bool ReadExact(std::span<std::byte> output, std::stop_token cancellation, LanDeadline deadline)
        {
            std::size_t offset{};
            while (offset < output.size())
            {
                if (plainOffset == plainInput.size() && !FillPlain(cancellation, deadline))
                {
                    if (offset == 0) return false;
                    throw std::runtime_error("LAN peer closed in the middle of a message");
                }
                const auto count = std::min(output.size() - offset, plainInput.size() - plainOffset);
                std::ranges::copy(std::span<std::byte const>(plainInput.data() + plainOffset, count), output.begin() + offset);
                plainOffset += count;
                offset += count;
            }
            return true;
        }

        void PerformHandshake(bool server, LanIdentity const& identity,
                              std::optional<std::wstring> const& expectedFingerprint, std::stop_token cancellation, LanDeadline deadline)
        {
            InitializeCredentials(identity, server);
            Handshake(server, cancellation, deadline);
            VerifyPeer(server, expectedFingerprint);
            RefreshEndpoints();
        }

        WinsockSession winsock;
        SocketOwner socket;
        CertificateOwner localCertificate;
        CredentialsOwner credentials;
        ContextOwner context;
        std::array<PCCERT_CONTEXT, 1> certificates{};
        UNICODE_STRING serverAlpn{};
        TLS_PARAMETERS tlsParameters{};
        SCH_CREDENTIALS credentialData{};
        SecPkgContext_StreamSizes streamSizes{};
        ULONG contextAttributes{};
        LanEndpoint local{};
        LanEndpoint remote{};
        std::wstring peerFingerprint;
        std::vector<std::byte> encryptedInput;
        std::vector<std::byte> plainInput;
        std::size_t plainOffset{};
        bool peerClosed{};
        std::mutex sendMutex;
        std::mutex receiveMutex;
        std::mutex contextMutex;
    };

    LanRemoteException::LanRemoteException(std::wstring resourceKey)
        : std::runtime_error("LAN remote operation failed"), resourceKey_(std::move(resourceKey))
    {
    }

    LanChannel::LanChannel(std::unique_ptr<Impl> implementation) noexcept : impl_(std::move(implementation))
    {
    }
    LanChannel::~LanChannel() = default;
    LanChannel::LanChannel(LanChannel&&) noexcept = default;
    LanChannel& LanChannel::operator=(LanChannel&&) noexcept = default;

    LanChannel LanChannel::Connect(LanEndpoint target, LanIdentity const& identity,
                                   std::optional<std::wstring> expectedFingerprint, std::stop_token cancellation, LanDeadline deadline)
    {
        if (target.Port == 0) throw LanRemoteException(L"Lan_ErrorAddress");
        const auto networks = GetLanNetworkInterfaces();
        LanNetworkInterface const* selected{};
        for (auto const& network : networks)
        {
            if (!network.Reaches(target.Address)) continue;
            if (!selected || network.Mask > selected->Mask) selected = &network;
        }
        if (!selected || std::ranges::any_of(networks, [&](auto const& network)
                                             {
                                                 return network.Address == target.Address;
                                             }))
            throw LanRemoteException(L"Lan_ErrorAddress");

        auto implementation = std::make_unique<Impl>();
        SocketOwner socket{ ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) };
        if (socket.Value == INVALID_SOCKET) ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "socket(LAN TCP)");
        implementation->socket.Value = socket.Release();
        u_long nonBlocking = 1;
        if (ioctlsocket(implementation->socket.Value, FIONBIO, &nonBlocking) == SOCKET_ERROR)
            ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "ioctlsocket(LAN TCP)");
        const BOOL noDelay = TRUE;
        if (setsockopt(implementation->socket.Value, IPPROTO_TCP, TCP_NODELAY,
                       reinterpret_cast<char const*>(&noDelay), sizeof(noDelay)) == SOCKET_ERROR)
            ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "setsockopt(TCP_NODELAY)");
        implementation->Bind(selected->Address);
        implementation->ConnectSocket(target, cancellation, deadline);
        implementation->PerformHandshake(false, identity, expectedFingerprint, cancellation, deadline);
        return LanChannel{ std::move(implementation) };
    }

    LanChannel LanChannel::Accept(std::uintptr_t socketHandle, LanIdentity const& identity,
                                  std::stop_token cancellation, LanDeadline deadline)
    {
        const auto acceptedSocket = static_cast<SOCKET>(socketHandle);
        if (acceptedSocket == INVALID_SOCKET) throw LanRemoteException(L"Lan_ErrorUnavailable");
        SocketOwner accepted{ acceptedSocket };
        auto implementation = std::make_unique<Impl>();
        implementation->socket.Value = accepted.Release();
        u_long nonBlocking = 1;
        if (ioctlsocket(implementation->socket.Value, FIONBIO, &nonBlocking) == SOCKET_ERROR)
            ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "ioctlsocket(accepted LAN socket)");
        const BOOL noDelay = TRUE;
        if (setsockopt(implementation->socket.Value, IPPROTO_TCP, TCP_NODELAY,
                       reinterpret_cast<char const*>(&noDelay), sizeof(noDelay)) == SOCKET_ERROR)
            ThrowWin32(static_cast<DWORD>(WSAGetLastError()), "setsockopt(TCP_NODELAY)");
        implementation->PerformHandshake(true, identity, std::nullopt, cancellation, deadline);
        return LanChannel{ std::move(implementation) };
    }

    LanEndpoint LanChannel::Local() const
    {
        if (!impl_) throw std::logic_error("LAN channel is closed");
        return impl_->local;
    }

    LanEndpoint LanChannel::Remote() const
    {
        if (!impl_) throw std::logic_error("LAN channel is closed");
        return impl_->remote;
    }

    std::wstring LanChannel::PeerFingerprint() const
    {
        if (!impl_) throw std::logic_error("LAN channel is closed");
        return impl_->peerFingerprint;
    }

    void LanChannel::Send(LanMessage type, std::span<std::byte const> payload, std::stop_token cancellation,
                          LanDeadline deadline)
    {
        if (!impl_) throw std::logic_error("LAN channel is closed");
        impl_->SendFrame(type, payload, cancellation, deadline);
    }

    void LanChannel::Send(LanMessage type, std::stop_token cancellation, LanDeadline deadline)
    {
        Send(type, {}, cancellation, deadline);
    }

    void LanChannel::Reject(LanRejection reason, std::stop_token cancellation, LanDeadline deadline)
    {
        const std::array payload{ static_cast<std::byte>(reason) };
        Send(LanMessage::Rejected, payload, cancellation, deadline);
    }

    std::pair<LanMessage, std::vector<std::byte>> LanChannel::Read(std::stop_token cancellation, LanDeadline deadline)
    {
        if (!impl_) throw std::logic_error("LAN channel is closed");
        std::lock_guard receiveLock(impl_->receiveMutex);
        std::array<std::byte, FrameHeaderSize> header{};
        if (!impl_->ReadExact(header, cancellation, deadline)) throw LanRemoteException(L"Lan_ErrorUnavailable");
        const auto type = static_cast<LanMessage>(std::to_integer<std::uint8_t>(header[0]));
        const auto length = (std::to_integer<std::uint8_t>(header[1]) << 8) |
            std::to_integer<std::uint8_t>(header[2]);
        if (length > MaxPayload) throw std::runtime_error("LAN message payload is too large");
        std::vector<std::byte> payload(length);
        if (!payload.empty() && !impl_->ReadExact(payload, cancellation, deadline))
            throw LanRemoteException(L"Lan_ErrorUnavailable");
        return { type, std::move(payload) };
    }

    std::vector<std::byte> LanChannel::Expect(LanMessage type, std::optional<std::size_t> length,
                                              std::stop_token cancellation, LanDeadline deadline)
    {
        auto [receivedType, payload] = Read(cancellation, deadline);
        if (receivedType == LanMessage::Rejected && payload.size() == 1)
        {
            switch (static_cast<LanRejection>(std::to_integer<std::uint8_t>(payload.front())))
            {
                case LanRejection::PairingClosed: throw LanRemoteException(L"Lan_ErrorPairingClosed");
                case LanRejection::Declined: throw LanRemoteException(L"Lan_ErrorPairDeclined");
                case LanRejection::NotPaired: throw LanRemoteException(L"Lan_ErrorNotPaired");
                case LanRejection::Busy: throw LanRemoteException(L"Lan_ErrorBusy");
                case LanRejection::TrustListFull: throw LanRemoteException(L"Lan_ErrorTrustFull");
                default: throw LanRemoteException(L"Lan_ErrorUnavailable");
            }
        }
        if (receivedType != type || (length && payload.size() != *length))
            throw std::runtime_error("Unexpected LAN message");
        return payload;
    }

    void LanChannel::WaitForClose(std::stop_token cancellation, LanDeadline deadline)
    {
        if (!impl_) throw std::logic_error("LAN channel is closed");
        std::lock_guard receiveLock(impl_->receiveMutex);
        std::array<std::byte, 1> byte{};
        if (impl_->ReadExact(byte, cancellation, deadline)) throw std::runtime_error("Expected LAN peer to close");
    }
}
